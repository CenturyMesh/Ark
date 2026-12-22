#include "ark/native_body_cache_074b.hpp"
#include "ark/open_profile_084a.hpp"
#include "ark/native_result_identity_074b.hpp"
#include "ark/sha256_074b.hpp"
#include "ark/step_export.hpp"
#include "ark/native_backend.hpp"
#include "native_mesh_wire_088a.hpp"
#include "ark/resource_policy_071d.hpp"
#include "ark/document_resources_072a.hpp"
#include "ark/iteration_history.hpp"
#include "ark/model.hpp"
#include "ark/notch.hpp"
#include "native_admission_078b.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <cerrno>
#include <map>
#include <mutex>
#include <set>
#include <exception>
#include <system_error>
#include <thread>
#include <vector>
#include <cwctype>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>
#endif
namespace ark {
namespace fs=std::filesystem;using V=arkjson::Value;
struct NativeDocumentResultContext {
    std::mutex mutex;
    std::map<std::string,std::string> entries;
    std::map<std::string,std::string> requests;
    void discard(const std::string& key,const std::string& request){std::string ignoredKey,ignoredBytes;take(key,request,ignoredKey,ignoredBytes);}
    bool take(const std::string& key,const std::string& request,std::string& storedKey,std::string& bytes){
        if(key.empty())return false;
        std::lock_guard<std::mutex> lock(mutex);auto found=entries.find(key);
        if(found==entries.end()){const auto indexed=requests.find(request);if(indexed==requests.end())return false;found=entries.find(indexed->second);if(found==entries.end())return false;}
        storedKey=found->first;bytes=std::move(found->second);entries.erase(found);
        for(auto it=requests.begin();it!=requests.end();)if(it->second==storedKey)it=requests.erase(it);else ++it;
        return true;
    }
};
namespace {
thread_local VerifiedNativeResultIdentity074B verifiedNativeResult074;
void identifyNativeResult074(const std::string& key,const std::string& payload,const std::string& producer) noexcept {try{verifiedNativeResult074={key,payload,producer};}catch(...){verifiedNativeResult074={};}}
thread_local std::shared_ptr<NativeDocumentResultContext> activeNativeDocumentResults;
thread_local unsigned long long nativeRequests=0,nativeStarts=0;
std::atomic<unsigned long long> totalNativeRequests{0},totalNativeStarts{0};
std::atomic<unsigned long long> totalNativeCacheHits{0},totalNativeCacheMisses{0};
std::atomic<unsigned long long> totalNativeDocumentRestores{0},totalNativeDocumentRejections{0};
std::mutex nativeDocumentRejectionMutex;std::string nativeDocumentLastRejection;
std::map<std::string,unsigned long long> nativeDocumentRejectionReasons;
thread_local int nativeThreadOverride=0;
// 046B: background read-only jobs install a cancellation predicate and an
// explicit per-request limit for their own thread; others keep 30 s.
thread_local const std::function<bool()>* nativeCancel=nullptr;thread_local unsigned nativeLimitMs=30000;
thread_local bool nativeFailureAdvice092=false;
// Transport hints: added after the cache identity, which covers geometry only.
void addTransportHints092(V& request,int threads){request.set("native_threads",V::makeNum(threads));if(nativeFailureAdvice092)request.set("failure_advice",V::makeBool(true));}
thread_local bool nativeExecutionActive078=false;
struct NativeExecutionScope078 {bool previous=nativeExecutionActive078;explicit NativeExecutionScope078(bool active=true){nativeExecutionActive078=active;}~NativeExecutionScope078(){nativeExecutionActive078=previous;}};
bool nativeCancelled(){return nativeCancel&&*nativeCancel&&(*nativeCancel)();}
std::string nativeLimitText(){return "Native OCCT operation exceeded "+std::to_string(nativeLimitMs/1000)+"-second worker limit";}
constexpr const char* nativeCancelText="NATIVE_CANCELLED: native OCCT request cancelled; its isolated worker was stopped";
int effectiveNativeBudget(){if(nativeThreadOverride)return nativeThreadOverride;if(const char* value=std::getenv("ARK_NATIVE_THREADS")){int n=std::atoi(value);if(n>=1&&n<=64)return n;}return (int)std::min(8u,std::max(1u,std::thread::hardware_concurrency()));}
fs::path utf8path(const std::string& value){return fs::u8path(value);}
std::string utf8(const fs::path& path){auto s=path.u8string();return std::string(s.begin(),s.end());}
std::string read(const fs::path& path){std::ifstream f(path,std::ios::binary);if(!f)return {};f.seekg(0,std::ios::end);auto n=f.tellg();if(n<0||n>256*1024*1024)throw std::runtime_error("Native worker result exceeds 256 MiB");f.seekg(0);std::string bytes((size_t)n,'\0');if(n&&!f.read(bytes.data(),n))throw std::runtime_error("Cannot read complete native worker result");return bytes;}
fs::path executableDirectory(){
#ifdef _WIN32
    wchar_t path[32768]{};GetModuleFileNameW(nullptr,path,32768);return fs::path(path).parent_path();
#else
    char path[32768]{};auto n=readlink("/proc/self/exe",path,sizeof(path)-1);if(n>0)return fs::path(std::string(path,(size_t)n)).parent_path();return fs::current_path();
#endif
}
fs::path projectRoot(){auto p=executableDirectory();for(int i=0;i<6&&!p.empty();++i,p=p.parent_path())if(fs::exists(p/"CMakeLists.txt")&&fs::exists(p/"include/ark"))return p;return fs::path(ARK_SOURCE_DIR);}
fs::path workerPath(){
    fs::path path;
#ifdef _WIN32
    if(auto value=_wgetenv(L"ARK_OCCT_WORKER");value&&*value)path=value;
    const char* filename="ark-occt-worker.exe";
#else
    if(auto value=std::getenv("ARK_OCCT_WORKER");value&&*value)path=value;
    const char* filename="ark-occt-worker";
#endif
    if(path.empty()&&fs::exists(executableDirectory()/filename))path=executableDirectory()/filename;
    if(path.empty()){V settings;if(arkjson::parse(read(projectRoot()/".ark-local.json"),settings))if(auto p=settings.find("occt_worker");p&&p->t==V::Str)path=utf8path(p->str);}
    if(path.empty()||!fs::is_regular_file(path))throw std::runtime_error("Native OCCT 8 worker unavailable. Build ARK with scripts/build.ps1 or configure ARK_OCCT_WORKER.");return fs::absolute(path);
}
struct Temporary{
    fs::path directory;
    Temporary(){
        static std::atomic<unsigned long long> serial{0};
        for(int attempt=0;attempt<128;++attempt){
            const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
            auto p=fs::temp_directory_path()/("ark-native-"+std::to_string(stamp)+"-"+std::to_string(serial++));
            if(!fs::create_directory(p))continue;
            // Each workspace belongs to one worker. Older workers ignore the offer.
            std::ofstream offer(p/native_mesh_wire::negotiationFile,std::ios::binary);
            if(!offer){std::error_code ec;fs::remove(p,ec);throw std::runtime_error("Cannot negotiate native result transport");}
            directory=std::move(p);return;
        }
        throw std::runtime_error("Cannot create native worker workspace");
    }
    ~Temporary(){std::error_code ec;for(const char* name:{"request.json","result.json","worker.log",native_mesh_wire::negotiationFile})fs::remove(directory/name,ec);fs::remove(directory,ec);}
};
#ifdef _WIN32
struct Handle{HANDLE value=nullptr;~Handle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);}};
struct NativeStartup078B {
    STARTUPINFOEXW value{};std::vector<unsigned char> attributes;HANDLE inherited[2];
    NativeStartup078B(HANDLE input,HANDLE output):inherited{input,output}{
        value.StartupInfo.cb=sizeof value;value.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        value.StartupInfo.hStdInput=input;value.StartupInfo.hStdOutput=output;value.StartupInfo.hStdError=output;
        SIZE_T bytes=0;(void)InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
        if(!bytes||bytes>1024*1024)throw std::runtime_error("Cannot size native worker handle whitelist");attributes.resize(bytes);
        value.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if(!InitializeProcThreadAttributeList(value.lpAttributeList,1,0,&bytes)){value.lpAttributeList=nullptr;throw std::runtime_error("Cannot initialize native worker handle whitelist");}
        if(!UpdateProcThreadAttribute(value.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherited,sizeof inherited,nullptr,nullptr)){DeleteProcThreadAttributeList(value.lpAttributeList);value.lpAttributeList=nullptr;throw std::runtime_error("Cannot isolate native worker inherited handles");}
    }
    ~NativeStartup078B(){if(value.lpAttributeList)DeleteProcThreadAttributeList(value.lpAttributeList);}
    NativeStartup078B(const NativeStartup078B&)=delete;
};
// Windows can run windowless background processes under EcoQoS. Measured on
// a hybrid CPU, that made native evaluation about 1.8x slower. Opting out
// changes only CPU scheduling and power use, never results. Best effort.
void optOutOfPowerThrottling(HANDLE process){
    PROCESS_POWER_THROTTLING_STATE state{};state.Version=PROCESS_POWER_THROTTLING_CURRENT_VERSION;state.ControlMask=PROCESS_POWER_THROTTLING_EXECUTION_SPEED;state.StateMask=0;
    // The scheduling hint is optional on older Windows targets. Resolve the
    // entry point at runtime rather than importing a newer API or raising the
    // application's minimum target just to expose its declaration in MinGW.
    using SetInformation = BOOL (WINAPI *)(HANDLE,PROCESS_INFORMATION_CLASS,LPVOID,DWORD);
    static const auto setInformation=[]()->SetInformation {
        const auto kernel=GetModuleHandleW(L"kernel32.dll");
        return kernel?reinterpret_cast<SetInformation>(GetProcAddress(kernel,"SetProcessInformation")):nullptr;
    }();
    if(setInformation)setInformation(process,ProcessPowerThrottling,&state,sizeof state);
}
std::vector<wchar_t> workerEnvironment(){
    if(nativeThreadOverride<=0)return {};
    std::vector<std::wstring> entries;wchar_t* block=GetEnvironmentStringsW();if(!block)throw std::runtime_error("Cannot read worker environment");
    for(const wchar_t* p=block;*p;p+=wcslen(p)+1)if(_wcsnicmp(p,L"ARK_NATIVE_THREADS=",19)!=0)entries.emplace_back(p);FreeEnvironmentStringsW(block);
    entries.push_back(L"ARK_NATIVE_THREADS="+std::to_wstring(nativeThreadOverride));std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){return _wcsicmp(a.c_str(),b.c_str())<0;});
    std::vector<wchar_t> result;for(const auto& entry:entries){result.insert(result.end(),entry.begin(),entry.end());result.push_back(0);}result.push_back(0);return result;
}
// Slices of 50 ms only while a cancellation predicate is installed.
DWORD waitNative(DWORD count,const HANDLE* handles,bool& cancelled){
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(nativeLimitMs);cancelled=false;
    for(;;){if(nativeCancelled()){cancelled=true;return WAIT_TIMEOUT;}const auto left=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-std::chrono::steady_clock::now()).count();if(left<=0)return WAIT_TIMEOUT;
        const DWORD wait=WaitForMultipleObjects(count,handles,FALSE,(DWORD)(nativeCancel?std::min<long long>(left,50):left));if(wait!=WAIT_TIMEOUT)return wait;}
}
std::wstring quote(const std::wstring& value){std::wstring out=L"\"";size_t slash=0;for(auto c:value){if(c==L'\\'){++slash;continue;}out.append(c==L'\"'?slash*2+1:slash,L'\\');out+=c;slash=0;}out.append(slash*2,L'\\');return out+L"\"";}
unsigned execute(const fs::path& worker,const Temporary& temp){
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
    Handle output{CreateFileW((temp.directory/"worker.log").c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr)};
    Handle input{CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)},job{CreateJobObjectW(nullptr,nullptr)};
    if(output.value==INVALID_HANDLE_VALUE||input.value==INVALID_HANDLE_VALUE||!job.value)throw std::runtime_error("Cannot initialize native worker handles");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if(!SetInformationJobObject(job.value,JobObjectExtendedLimitInformation,&limits,sizeof limits))throw std::runtime_error("Cannot bound native worker lifetime");
    NativeStartup078B startup(input.value,output.value);
    std::wstring command=quote(worker.wstring())+L" "+quote((temp.directory/"request.json").wstring())+L" "+quote((temp.directory/"result.json").wstring());PROCESS_INFORMATION info{};
    auto environment=workerEnvironment();if(!CreateProcessW(worker.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED|CREATE_UNICODE_ENVIRONMENT|EXTENDED_STARTUPINFO_PRESENT,environment.empty()?nullptr:environment.data(),worker.parent_path().c_str(),&startup.value.StartupInfo,&info))throw std::runtime_error("Cannot launch native OCCT worker");
    Handle process{info.hProcess},thread{info.hThread};if(!AssignProcessToJobObject(job.value,process.value)){TerminateProcess(process.value,1);WaitForSingleObject(process.value,5000);throw std::runtime_error("Cannot assign native worker watchdog");}optOutOfPowerThrottling(process.value);if(ResumeThread(thread.value)==DWORD(-1)){TerminateJobObject(job.value,1);WaitForSingleObject(process.value,5000);throw std::runtime_error("Cannot resume native worker");}
    NativeExecutionScope078 execution;bool cancelled=false;if(waitNative(1,&process.value,cancelled)!=WAIT_OBJECT_0){TerminateJobObject(job.value,1);WaitForSingleObject(process.value,5000);throw std::runtime_error(cancelled?std::string(nativeCancelText):nativeLimitText());}
    DWORD code=1;GetExitCodeProcess(process.value,&code);return code;
}
struct WorkerExited092:std::runtime_error {using std::runtime_error::runtime_error;};
std::string workerExitText092(const V& request,DWORD code){
    std::string operation;if(const auto* name=request.find("operation");name&&name->t==V::Str)operation=name->str;
    if(const auto* model=request.find("request");model&&model->t==V::Obj)if(const auto* op=model->find("op");op&&op->t==V::Str)operation+=(operation.empty()?"":"/")+op->str;
    char text[32];std::snprintf(text,sizeof text,"0x%08lX",(unsigned long)code);
    return "Resident OCCT worker exited (code "+std::string(text)+") during "+(operation.empty()?std::string("a native request"):operation)+". The process is isolated: the document is unchanged and the next request starts a new one. Do not repeat the same operation unchanged";
}
// Each exclusively leased resident worker has isolated handles. Named events carry only
// completion; request/result files retain the existing bounded JSON protocol.
// Closing the job kills the worker, including on a timeout or host shutdown.
class ResidentWorker {
    Temporary temp;
    Handle output,input,job,process,requestEvent,doneEvent;
    fs::path executable;
    fs::file_time_type executableTime{};
    std::string threadSetting;
    std::string producerIdentity;
    unsigned requests=0;
public:
    bool alive()const{return process.value&&WaitForSingleObject(process.value,0)==WAIT_TIMEOUT;}
    bool matches(const fs::path& path,const std::string& identity)const{const char* value=std::getenv("ARK_NATIVE_THREADS");return requests<256&&producerIdentity==identity&&threadSetting==(value?value:"")&&executable==path&&executableTime==fs::last_write_time(path)&&alive();}
    explicit ResidentWorker(const fs::path& worker,const std::string& identity):executable(worker),executableTime(fs::last_write_time(worker)),producerIdentity(identity){
        const char* value=std::getenv("ARK_NATIVE_THREADS");threadSetting=value?value:"";
        const auto prefix=L"Local\\"+temp.directory.filename().wstring();
        requestEvent.value=CreateEventW(nullptr,FALSE,FALSE,(prefix+L"-request").c_str());doneEvent.value=CreateEventW(nullptr,FALSE,FALSE,(prefix+L"-done").c_str());
        SECURITY_ATTRIBUTES security{sizeof security,nullptr,TRUE};
        output.value=CreateFileW((temp.directory/"worker.log").c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        input.value=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);job.value=CreateJobObjectW(nullptr,nullptr);
        if(!requestEvent.value||!doneEvent.value||!job.value||output.value==INVALID_HANDLE_VALUE||input.value==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot initialize resident worker");
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;if(!SetInformationJobObject(job.value,JobObjectExtendedLimitInformation,&limits,sizeof limits))throw std::runtime_error("Cannot bound resident worker");
        NativeStartup078B startup(input.value,output.value);
        std::wstring command=quote(worker.wstring())+L" --server "+quote(temp.directory.wstring());PROCESS_INFORMATION info{};
        // The process keeps the host pool capacity. Each serialized request sets
        // its bounded allowance without replacing the isolated process.
        std::vector<wchar_t> environment;if(!CreateProcessW(worker.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED|CREATE_UNICODE_ENVIRONMENT|EXTENDED_STARTUPINFO_PRESENT,environment.empty()?nullptr:environment.data(),worker.parent_path().c_str(),&startup.value.StartupInfo,&info))throw std::runtime_error("Cannot launch resident worker");
        process.value=info.hProcess;Handle thread{info.hThread};if(!AssignProcessToJobObject(job.value,process.value)){TerminateProcess(process.value,1);WaitForSingleObject(process.value,5000);throw std::runtime_error("Cannot assign resident worker watchdog");}optOutOfPowerThrottling(process.value);if(ResumeThread(thread.value)==DWORD(-1)){TerminateJobObject(job.value,1);WaitForSingleObject(process.value,5000);throw std::runtime_error("Cannot resume resident worker");}
    }
    ~ResidentWorker(){if(job.value&&process.value){TerminateJobObject(job.value,0);WaitForSingleObject(process.value,5000);}}
    V call(const V& request,native_mesh_wire::Channels* channels){
        ++requests;
        // Truncate the diagnostic log while idle so resident operation is bounded.
        SetFilePointer(output.value,0,nullptr,FILE_BEGIN);SetEndOfFile(output.value);
        {V bounded=request;addTransportHints092(bounded,effectiveNativeBudget());std::ofstream file(temp.directory/"request.json",std::ios::binary|std::ios::trunc);file<<bounded.dump();if(!file)throw std::runtime_error("Cannot write resident request");}
        std::error_code ec;fs::remove(temp.directory/"result.json",ec);ResetEvent(doneEvent.value);if(!SetEvent(requestEvent.value))throw std::runtime_error("Cannot signal resident worker");
        NativeExecutionScope078 execution;HANDLE handles[]{doneEvent.value,process.value};bool cancelled=false;DWORD wait=waitNative(2,handles,cancelled);
        if(wait!=WAIT_OBJECT_0){DWORD code=0;const bool ended=!cancelled&&wait!=WAIT_TIMEOUT&&GetExitCodeProcess(process.value,&code);TerminateJobObject(job.value,1);WaitForSingleObject(process.value,5000);if(cancelled||wait==WAIT_TIMEOUT)throw std::runtime_error(cancelled?std::string(nativeCancelText):nativeLimitText());throw WorkerExited092(workerExitText092(request,ended?code:0));}
        V result;if(!native_mesh_wire::decode(read(temp.directory/"result.json"),result,channels))throw std::runtime_error("Invalid resident worker result");
        if(auto error=result.find("error"))throw std::runtime_error("OCCT: "+error->asStr());return result;
    }
};
#include "native_worker_pool_078b.inl"
#else
unsigned execute(const fs::path& worker,const Temporary& temp){
    auto request=(temp.directory/"request.json").string(),response=(temp.directory/"result.json").string(),binary=worker.string();auto log=temp.directory/"worker.log";
    pid_t pid=fork();if(pid<0)throw std::runtime_error("Cannot fork native worker");
    if(pid==0){setsid();int fd=open(log.c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600);if(fd>=0){dup2(fd,STDOUT_FILENO);dup2(fd,STDERR_FILENO);close(fd);}execl(binary.c_str(),binary.c_str(),request.c_str(),response.c_str(),(char*)nullptr);_exit(127);}
    NativeExecutionScope078 execution;auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(nativeLimitMs);int status=0;
    for(;;){
        const bool cancelled=nativeCancelled();if(cancelled||std::chrono::steady_clock::now()>end){kill(-pid,SIGKILL);kill(pid,SIGKILL);while(waitpid(pid,&status,0)<0&&errno==EINTR){}throw std::runtime_error(cancelled?std::string(nativeCancelText):nativeLimitText());}
        auto waited=waitpid(pid,&status,WNOHANG);if(waited==pid)break;
        if(waited<0&&errno!=EINTR){kill(-pid,SIGKILL);kill(pid,SIGKILL);throw std::runtime_error("Cannot collect native worker exit status");}
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }return WIFEXITED(status)?(unsigned)WEXITSTATUS(status):255;
}
#endif
std::string stepPath(const std::string& value){auto path=fs::absolute(utf8path(value));auto extension=path.extension().string();std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return(char)std::tolower(c);});if(extension!=".step"&&extension!=".stp")throw std::runtime_error("STEP output must use .step or .stp");return utf8(path);}
#include "native_result_cache.inl"
static const auto nativeAdmissionStorage078=std::make_shared<NativeAdmission078B>();
static std::shared_ptr<NativeAdmission078B> nativeAdmission078(){return nativeAdmissionStorage078;}
V executeNativeRequest(const V& bounded,const fs::path& worker,const std::string& producerIdentity,native_mesh_wire::Channels* channels=nullptr){
    const auto policy=currentResourcePolicy071D();const auto admission=nativeAdmission078();
    auto lease=admission->acquire(effectiveNativeBudget(),policy.cpuThreads,policy.featureWorkers,[]{return nativeCancelled();});
    const int previousBudget=setNativeThreadBudget(lease.threads());struct RestoreBudget {int previous;~RestoreBudget(){setNativeThreadBudget(previous);}} restoreBudget{previousBudget};
#ifdef _WIN32
    if(const auto mode=std::getenv("ARK_NATIVE_ONESHOT");!mode||std::string(mode)!="1"){
        const auto pool=residentPool078();
        try{return pool->call(worker,producerIdentity,bounded,policy,channels);}
        catch(const WorkerExited092&){
            // A search trial may have ended the worker after a plain rejection.
            // Ask once more without the search, so that rejection is reported.
            if(!nativeFailureAdvice092)throw;
            NativeFailureAdviceScope off(false);return pool->call(worker,producerIdentity,bounded,policy,channels);
        }
    }
#endif
    Temporary temp;{V admitted=bounded;addTransportHints092(admitted,lease.threads());std::ofstream file(temp.directory/"request.json",std::ios::binary);file<<admitted.dump();if(!file)throw std::runtime_error("Cannot write native request");}
    ++nativeStarts;++totalNativeStarts;unsigned code=execute(worker,temp);V response;bool parsed=native_mesh_wire::decode(read(temp.directory/"result.json"),response,channels);
    if(code||!parsed||response.find("error")){
        std::string error=parsed&&response.find("error")?response.find("error")->asStr():read(temp.directory/"worker.log");if(error.empty())error="Native worker failed (exit "+std::to_string(code)+")";if(error.size()>1200)error=error.substr(error.size()-1200);throw std::runtime_error("OCCT: "+error);
    }return response;
}
}
NativeDocumentResultScope::NativeDocumentResultScope(std::shared_ptr<NativeDocumentResultContext> context):previous(std::move(activeNativeDocumentResults)){activeNativeDocumentResults=std::move(context);}
NativeDocumentResultScope::~NativeDocumentResultScope(){activeNativeDocumentResults=std::move(previous);}
DocumentDerivedPayloads nativeDocumentResults(const Document& document,NativeDocumentResultsReport* report,size_t capacityBytes,size_t capacityEntries){
    DocumentDerivedPayloads records;std::set<std::string> keys;size_t total=0;
    NativeDocumentResultsReport measured;measured.capacityBytes=std::min(capacityBytes,maxDocumentDerivedBytes);measured.capacityEntries=std::min(capacityEntries,maxDocumentDerivedEntries);
    auto publish=[&]{measured.entries=records.size();measured.bytes=total;if(report)*report=measured;};
    const auto directory=NativeResultCache::cacheDirectory();if(directory.empty()){publish();return records;}
    for(const auto& body:document.evalBodies){
        const auto* identity=body.nativeData.find("native_cache_key");
        if(!identity||identity->t!=V::Str||identity->str.size()!=64||identity->str.find_first_not_of("0123456789abcdef")!=std::string::npos||!keys.insert(identity->str).second)continue;
        std::string bytes;V checked;
        try{const auto path=directory/(identity->str+".arknative");if(fs::is_regular_file(path)&&fs::file_size(path)<=NativeResultCache::maxEntry)bytes=read(path);}
        catch(const fs::filesystem_error&){}
        if(!NativeResultCache::decode(identity->str,bytes,checked)){
            // The document owns this evaluated body even after cache eviction.
            // Retained host diagnostics remain saved evidence; portable restore
            // regenerates current geometry and rejects unsupported evidence.
            V saved=body.nativeData.metadata();saved.obj.erase(std::remove_if(saved.obj.begin(),saved.obj.end(),[](const auto& field){return field.first=="native_cache_key"||field.first=="mesh";}),saved.obj.end());
            const auto payload=saved.dump();bytes="ARK-NATIVE-CACHE1\n"+identity->str+"\n"+nativeCacheDigest(payload)+"\n"+payload;
            if(!NativeResultCache::decode(identity->str,bytes,checked))continue;
        }
        // Portable restore regenerates display tessellation from the B-rep.
        // Do not duplicate that disposable mesh in the document payload.
        // An exact local cache hit may predate portable request receipts. The
        // evaluated body was identified against the actual current request, so
        // save that binding rather than perpetuating the old opaque payload.
        std::string savedRequest,savedProducer;
        if(NativeResultCache::portableIdentity(body.nativeData.metadata(),savedRequest,savedProducer))checked.set("native_cache_provenance",*body.nativeData.find("native_cache_provenance"));
        checked.obj.erase(std::remove_if(checked.obj.begin(),checked.obj.end(),[](const auto& field){return field.first=="native_cache_key"||field.first=="mesh";}),checked.obj.end());
        const auto portable=checked.dump();bytes="ARK-NATIVE-CACHE1\n"+identity->str+"\n"+nativeCacheDigest(portable)+"\n"+portable;
        // Saved geometry is an optional cache: an entry that does not fit is
        // omitted in document order, never a reason to fail the authoring save.
        if(bytes.size()>maxDocumentDerivedEntryBytes||bytes.size()>measured.capacityBytes-total||records.size()>=measured.capacityEntries){++measured.omittedEntries;measured.omittedBytes+=bytes.size();continue;}
        total+=bytes.size();records.push_back({identity->str,std::move(bytes)});
    }publish();return records;
}
namespace {
// 084A: run independent, side-effect-free checks on bounded threads (the
// caller included). Results are consumed afterwards in the original order.
template<class Body> void independentChecks084A(size_t count,Body body){
    unsigned cpu=1;try{cpu=std::max(1u,currentResourcePolicy071D().cpuThreads);}catch(...){}
    const unsigned threads=count<4?1u:(unsigned)std::min<size_t>(count,std::min(8u,cpu));
    // An exception reaches the caller as the one-thread loop would raise it:
    // the lowest failing index wins.
    std::atomic<size_t> next{0};std::mutex mutex;size_t failedIndex=count;std::exception_ptr failure;
    auto run=[&]{for(size_t i=next++;i<count;i=next++)try{body(i);}catch(...){std::lock_guard<std::mutex> lock(mutex);if(i<failedIndex){failedIndex=i;failure=std::current_exception();}}};
    std::vector<std::thread> helpers;try{for(unsigned i=1;i<threads;++i)helpers.emplace_back(run);}catch(const std::system_error&){}
    run();for(auto& helper:helpers)helper.join();if(failure)std::rethrow_exception(failure);
}
struct StagedEntry084A {bool decoded=false,provenance=false,portable=false;std::string request;};
}
V stageNativeDocumentResults(Document& document,DocumentDerivedPayloads records){
    std::map<std::string,std::string> staged,requests;std::set<std::string> ambiguous;size_t total=0,rejected=0,legacy=0;
    auto plausible=[](const DocumentDerivedPayload& record){return record.key.size()==64&&record.key.find_first_not_of("0123456789abcdef")==std::string::npos&&record.bytes.size()<=NativeResultCache::maxEntry;};
    // Each entry's digest check and parse is independent and has no side
    // effects; only the outcome needed below is retained, never the parse.
    std::vector<StagedEntry084A> entries(records.size());
    {OpenPhase084A phase("load.stage.sub_entry_hash_parse");independentChecks084A(records.size(),[&](size_t i){
        if(!plausible(records[i]))return;V checked;if(!NativeResultCache::decode(records[i].key,records[i].bytes,checked))return;
        auto& entry=entries[i];entry.decoded=true;std::string producer;entry.portable=NativeResultCache::portableIdentity(checked,entry.request,producer);entry.provenance=checked.find("native_cache_provenance")!=nullptr;});}
    for(size_t index=0;index<records.size();++index){auto& record=records[index];const auto& entry=entries[index];
        if(!plausible(record)||record.bytes.size()>maxDocumentDerivedBytes-total){++rejected;continue;}
        if(!entry.decoded){++rejected;continue;}
        const std::string& request=entry.request;const bool portable=entry.portable;
        if(entry.provenance&&!portable){++rejected;continue;}
        const auto bytes=record.bytes.size();
        if(!staged.emplace(record.key,std::move(record.bytes)).second){++rejected;continue;}total+=bytes;
        if(portable){if(!requests.emplace(request,record.key).second)ambiguous.insert(request);}else ++legacy;
    }
    for(const auto& request:ambiguous)requests.erase(request);
    V status=V::makeObj();status.set("status",V::makeStr(staged.empty()?(rejected?"discarded":"none"):"loaded_saved_geometry"));status.set("entries_staged",V::makeNum(staged.size()));status.set("entries_discarded",V::makeNum(rejected));status.set("validation",V::makeStr("on_matching_native_request"));status.set("derivation_replayed",V::makeBool(false));
    status.set("portable_request_entries",V::makeNum(requests.size()));status.set("legacy_exact_key_entries",V::makeNum(legacy));status.set("ambiguous_request_entries",V::makeNum(ambiguous.size()));
    auto context=std::make_shared<NativeDocumentResultContext>();context->entries=std::move(staged);context->requests=std::move(requests);document.pendingNativeGeometry=std::move(context);return status;
}
static V cachedNativeRequest(const V& request,native_mesh_wire::Channels* channels=nullptr){
    NativeExecutionScope078 pending(false);
    verifiedNativeResult074={};
    if(nativeCancelled())throw std::runtime_error(nativeCancelText);
    ++nativeRequests;++totalNativeRequests;
    V bounded=request;bounded.set("native_threads",V::makeNum(effectiveNativeBudget()));
    OpenPhase084A identityPhase("native.cache_identity");
    const auto worker=workerPath();NativeResultCache cache(bounded,worker);V hit;
    // The private viewport read never publishes an exact result or stores a model cache entry.
    if(channels){identityPhase.stop();return executeNativeRequest(bounded,worker,cache.producerIdentity,channels);}
    identityPhase.stop();OpenPhase084A lookupPhase("native.local_lookup");
    if(cache.lookup(hit)){if(activeNativeDocumentResults)activeNativeDocumentResults->discard(cache.key,cache.resolvedRequestIdentity);++totalNativeCacheHits;return cache.identified(std::move(hit));}
    lookupPhase.stop();
    if(!cache.entry.empty())++totalNativeCacheMisses;
    std::string portable,storedKey;OpenPhase084A takePhase("native.saved_take_decode");
    if(!cache.entry.empty()&&activeNativeDocumentResults&&activeNativeDocumentResults->take(cache.key,cache.resolvedRequestIdentity,storedKey,portable)&&NativeResultCache::decode(storedKey,portable,hit)){
        takePhase.stop();
        std::string savedRequest,savedProducer;const bool hasIdentity=NativeResultCache::portableIdentity(hit,savedRequest,savedProducer);
        // Old opaque keys remain usable only under the original exact-key rule.
        // A new receipt is independently matched to the current effective input.
        const bool mismatch=(hasIdentity&&savedRequest!=cache.resolvedRequestIdentity)||(!hasIdentity&&storedKey!=cache.key);
        V restore=V::makeObj();restore.set("operation",V::makeStr("restore_native_result"));restore.set("resolved_request",bounded);restore.set("saved_result",std::move(hit));restore.set("native_threads",V::makeNum(effectiveNativeBudget()));
        try{if(mismatch)throw std::runtime_error("Saved native request identity mismatch");OpenPhase084A restorePhase("native.saved_restore_worker");auto result=executeNativeRequest(restore,worker,cache.producerIdentity);restorePhase.stop();if(hasIdentity)result.set("native_snapshot_source_producer_sha256",V::makeStr(savedProducer));++totalNativeDocumentRestores;result=cache.identified(std::move(result));OpenPhase084A storePhase("native.local_store");cache.store(result);return result;}
        catch(const std::exception& error){++totalNativeDocumentRejections;std::lock_guard<std::mutex> lock(nativeDocumentRejectionMutex);nativeDocumentLastRejection=std::string(error.what()).substr(0,1200);const auto reason=nativeDocumentLastRejection.substr(0,240);if(nativeDocumentRejectionReasons.count(reason)||nativeDocumentRejectionReasons.size()<16)++nativeDocumentRejectionReasons[reason];else ++nativeDocumentRejectionReasons["other"];/* Reconstruct this request normally. */}
    }
    takePhase.stop();
    OpenPhase084A evaluatePhase("native.evaluate_worker");
    auto worked=executeNativeRequest(bounded,worker,cache.producerIdentity);evaluatePhase.stop();
    auto result=cache.identified(std::move(worked));OpenPhase084A storePhase("native.local_store");cache.store(result);return result;
}
const VerifiedNativeResultIdentity074B& lastVerifiedNativeResultIdentity074B() noexcept {return verifiedNativeResult074;}
V nativeWorkerRequest(const V& request){try{return cachedNativeRequest(request);}catch(...){verifiedNativeResult074={};throw;}}
NativePayload nativeDisplayTessellation(const V& request){
    verifiedNativeResult074={};
    const auto* operation=request.find("operation");
    if(!operation||operation->asStr()!="display_tessellate")throw std::runtime_error("Expected a display_tessellate request");
    native_mesh_wire::Channels channels;
    auto result=cachedNativeRequest(request,&channels);
    if(channels.positions.empty())return NativePayload(std::move(result));
    return NativePayload::fromTransport(std::move(result),std::move(channels.positions),std::move(channels.indices));
}
V nativeBooleanSequenceRequest(const V& request){
    verifiedNativeResult074={};
    if(!NativeResultCache::booleanSequence(request))throw std::runtime_error("Invalid resolved native boolean sequence");
    try{return cachedNativeRequest(request);}catch(...){verifiedNativeResult074={};throw;}
}
void disableProcessPowerThrottling(){
#ifdef _WIN32
    optOutOfPowerThrottling(GetCurrentProcess());
#endif
}
void prepareNativeProducerIdentity084A() noexcept{
#ifdef _WIN32
    // Same conditions as NativeResultCache: no identity when the cache is off.
    try{if(const char* enabled=std::getenv("ARK_NATIVE_RESULT_CACHE");enabled&&std::string(enabled)=="0")return;OpenPhase084A phase("native.producer_prepare");(void)NativeResultCache::producer(workerPath());}catch(...){}
#endif
}
NativeRequestControlScope::NativeRequestControlScope(std::function<bool()> cancelled,unsigned limitMs):previousCancel(nativeCancel),previousLimit(nativeLimitMs),cancel(std::move(cancelled)){
    if(limitMs<1000||limitMs>3600000)throw std::runtime_error("Native request limit must be 1..3600 seconds");nativeCancel=cancel?&cancel:nullptr;nativeLimitMs=limitMs;
}
NativeRequestControlScope::~NativeRequestControlScope(){nativeCancel=previousCancel;nativeLimitMs=previousLimit;}
NativeRequestControl captureNativeRequestControl(){return {nativeCancel?*nativeCancel:std::function<bool()>{},nativeLimitMs,nativeFailureAdvice092};}
NativeFailureAdviceScope::NativeFailureAdviceScope(bool enabled):previous(nativeFailureAdvice092){nativeFailureAdvice092=enabled;}
NativeFailureAdviceScope::~NativeFailureAdviceScope(){nativeFailureAdvice092=previous;}
unsigned nativeRequestLimitMs(){return nativeLimitMs;}
bool nativeRequestExecuting(){return nativeExecutionActive078;}
int setNativeThreadBudget(int threads){if(threads<0||threads>64)throw std::runtime_error("Native thread budget must be 0..64");int old=nativeThreadOverride;nativeThreadOverride=threads;return old;}
V nativeModelRequest(const V& model){verifiedNativeResult074={};V request=V::makeObj();request.set("operation",V::makeStr("model"));request.set("request",model);return nativeWorkerRequest(request);}
V nativeKernelInfo(){V request=V::makeObj();request.set("operation",V::makeStr("kernel_info"));V result=nativeWorkerRequest(request);result.set("worker_requests",V::makeNum((double)nativeRequests));result.set("worker_process_starts",V::makeNum((double)nativeStarts));result.set("total_worker_requests",V::makeNum((double)totalNativeRequests.load()));result.set("total_worker_process_starts",V::makeNum((double)totalNativeStarts.load()));result.set("native_result_cache_hits",V::makeNum((double)totalNativeCacheHits.load()));result.set("native_result_cache_misses",V::makeNum((double)totalNativeCacheMisses.load()));
{const auto counts=native_mesh_wire::counters();V transfer=V::makeObj();
transfer.set("binary_results",V::makeNum(static_cast<double>(counts.results)));
transfer.set("binary_array_bytes",V::makeNum(static_cast<double>(counts.arrayBytes)));
transfer.set("compact_results",V::makeNum(static_cast<double>(counts.compactResults)));
result.set("native_mesh_transport",std::move(transfer));}
{const auto memory=NativeDecodedCache070::info();result.set("native_memory_cache",memory);result.set("resource_policy",*memory.find("resource_policy"));
 // 090B: the host process' own commit/working set and optional soft budget, also inside resource_policy.
 if(const auto* process=memory.find("resource_policy")->find("process_memory"))result.set("process_memory",*process);}
result.set("native_body_cache",nativeBodyCacheInfo074B());
{const auto admission=nativeAdmission078()->stats();V shared=V::makeObj();shared.set("schema",V::makeStr("ark.native-admission.078b.v1"));shared.set("active_threads",V::makeNum(admission.activeThreads));shared.set("active_requests",V::makeNum(admission.activeWorkers));shared.set("peak_threads",V::makeNum(admission.peakThreads));shared.set("peak_requests",V::makeNum(admission.peakWorkers));shared.set("waiting_requests",V::makeNum(admission.waiting));shared.set("waited_requests",V::makeNum(admission.waited));shared.set("cancelled_while_queued",V::makeNum(admission.cancelled));shared.set("scope",V::makeStr("Process-wide FIFO native CPU/RAM admission across concurrent sessions; running jobs retain their admitted budgets"));result.set("native_admission",std::move(shared));}
#ifdef _WIN32
result.set("native_worker_pool",residentPool078()->info());
#endif
result.set("native_document_restores",V::makeNum((double)totalNativeDocumentRestores.load()));result.set("native_document_rejections",V::makeNum((double)totalNativeDocumentRejections.load()));
{std::lock_guard<std::mutex> lock(nativeDocumentRejectionMutex);if(!nativeDocumentLastRejection.empty())result.set("native_document_last_rejection",V::makeStr(nativeDocumentLastRejection));V reasons=V::makeArr();for(const auto& [reason,count]:nativeDocumentRejectionReasons){V item=V::makeObj();item.set("reason",V::makeStr(reason));item.set("count",V::makeNum((double)count));reasons.arr.push_back(std::move(item));}result.set("native_document_rejection_reasons",std::move(reasons));}
#ifdef _WIN32
const char* mode=std::getenv("ARK_NATIVE_ONESHOT");result.set("worker_transport",V::makeStr(mode&&std::string(mode)=="1"?"one_shot":"resident_events"));
#else
result.set("worker_transport",V::makeStr("one_shot"));
#endif
return result;}
size_t releaseNativeDecodedCache090B(size_t bytes) noexcept {return NativeDecodedCache070::release(bytes);}
V exportNativeBrep(const std::string& brep,const std::string& path){V request=V::makeObj();request.set("operation",V::makeStr("export_brep"));request.set("brep_base64",V::makeStr(brep));request.set("path",V::makeStr(stepPath(path)));return nativeWorkerRequest(request);}
V exportNotchStep(const V& request,const std::string& path){V work=V::makeObj();work.set("operation",V::makeStr("export_notch"));work.set("plan",planNotchedBlank(request));work.set("path",V::makeStr(stepPath(path)));return nativeWorkerRequest(work);}
V importSourceTubeStep(const std::string& path){
    auto source=fs::absolute(utf8path(path));if(!fs::exists(source))throw std::runtime_error("Source STEP does not exist");static std::atomic<unsigned long long> serial{0};auto cache=projectRoot()/"out/native-cache"/(std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(serial++));fs::create_directories(cache);
    V request=V::makeObj();request.set("operation",V::makeStr("import_tube"));request.set("source_path",V::makeStr(utf8(source)));request.set("cache_directory",V::makeStr(utf8(cache)));return nativeWorkerRequest(request);
}
V exportSourceTubeStep(const V& package,const std::string& path){V request=V::makeObj();request.set("operation",V::makeStr("export_tube"));request.set("package",package);request.set("path",V::makeStr(stepPath(path)));return nativeWorkerRequest(request);}
Mesh nativeResultMesh(const V& result){
    auto source=result.find("mesh");if(!source)throw std::runtime_error("Native result has no mesh");auto pos=source->find("pos"),idx=source->find("idx");if(!pos||!idx||pos->t!=V::Arr||idx->t!=V::Arr||pos->arr.empty()||idx->arr.empty()||pos->arr.size()%3||idx->arr.size()%3||pos->arr.size()>6000000||idx->arr.size()>6000000)throw std::runtime_error("Invalid native mesh buffers");
    Mesh mesh;for(auto& value:pos->arr){if(value.t!=V::Num||!std::isfinite(value.num)||std::abs(value.num)>1e8)throw std::runtime_error("Invalid native mesh coordinate");mesh.pos.push_back((f32)value.num);}for(auto& value:idx->arr){if(value.t!=V::Num||value.num<0||value.num!=std::floor(value.num)||value.num>=mesh.vertCount())throw std::runtime_error("Invalid native mesh index");mesh.idx.push_back((u32)value.num);}mesh.computeNormals();return mesh;
}
}
