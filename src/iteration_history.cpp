#include "ark/sha256_074b.hpp"
#include "ark/iteration_history.hpp"
#include "ark/document_resources_072a.hpp"
#include "ark/open_profile_084a.hpp"
#include "ark/resource_policy_071d.hpp"
#include "ark/serialize.hpp"
#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <deque>
#include <exception>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <limits>

namespace ark {
namespace {
using V=arkjson::Value;
const V& need(const V& v,const char* key){const V* p=v.find(key);if(!p)throw std::runtime_error(std::string("History missing ")+key);return *p;}
std::string text(const V& v,const char* key){const V& p=need(v,key);if(p.t!=V::Str)throw std::runtime_error(std::string("History text required: ")+key);return p.str;}
V& member(V& v,const char* key){for(auto& p:v.obj)if(p.first==key)return p.second;throw std::runtime_error(std::string("History missing ")+key);}
void erase(V& v,const std::string& key){v.obj.erase(std::remove_if(v.obj.begin(),v.obj.end(),[&](const auto& p){return p.first==key;}),v.obj.end());}
void canonical(V& value){if(value.t==V::Obj){for(auto& item:value.obj)canonical(item.second);std::sort(value.obj.begin(),value.obj.end(),[](const auto& a,const auto& b){return a.first<b.first;});}else if(value.t==V::Arr)for(auto& item:value.arr)canonical(item);}
bool digest(const std::string& s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
std::string utc(){auto now=std::time(nullptr);std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm,&now);
#else
    gmtime_r(&now,&tm);
#endif
    char buf[32];std::strftime(buf,sizeof buf,"%Y-%m-%dT%H:%M:%SZ",&tm);return buf;
}
void validateActor(const V& actor){
    if(actor.t!=V::Obj)throw std::runtime_error("actor must be an object");
    for(const auto& item:actor.obj){if(item.first!="kind"&&item.first!="id"&&item.first!="role"&&item.first!="model")throw std::runtime_error("actor accepts kind, id and optional role/model");if(item.second.t!=V::Str||item.second.str.empty()||item.second.str.size()>256)throw std::runtime_error("actor fields require 1..256 text bytes");}
    (void)text(actor,"kind");(void)text(actor,"id");
}
V pack(const V& value,V& blobs){
    if(value.t==V::Str&&value.str.size()>=1024){const std::string hash=iterationSha256(value.str);blobs.set(hash,value);V ref=V::makeObj();ref.set("$ark_history_blob",V::makeStr(hash));return ref;}
    V out=value;
    if(out.t==V::Obj){if(out.find("$ark_history_blob"))throw std::runtime_error("Reserved history blob marker in authoring data");for(auto& item:out.obj)item.second=pack(item.second,blobs);}
    if(out.t==V::Arr)for(auto& item:out.arr)item=pack(item,blobs);
    return out;
}
const V* historyBlob(const V& value,const V& blobs){
    if(value.t!=V::Obj||!value.find("$ark_history_blob"))return nullptr;
    if(value.obj.size()!=1)throw std::runtime_error("Invalid history blob marker");const std::string hash=text(value,"$ark_history_blob");const V* bytes=blobs.find(hash.c_str());if(!digest(hash)||!bytes||bytes->t!=V::Str)throw std::runtime_error("History blob reference missing");return bytes;
}
void preflightUnpack(const V& value,const V& blobs,DocumentReadBudget072& budget){
    budget.charge(sizeof(V));budget.charge(sizeof(V));budget.charge(sizeof(V));
    auto stringCharge=[&](const std::string& text){budget.charge(text.size());budget.charge(text.size());budget.charge(2);};
    if(const auto* bytes=historyBlob(value,blobs)){stringCharge(bytes->str);return;}
    if(value.t==V::Str)stringCharge(value.str);
    else if(value.t==V::Arr)for(const auto& child:value.arr)preflightUnpack(child,blobs,budget);
    else if(value.t==V::Obj)for(const auto& field:value.obj){stringCharge(field.first);preflightUnpack(field.second,blobs,budget);}
}
V unpackChecked(const V& value,const V& blobs){
    if(const auto* bytes=historyBlob(value,blobs))return *bytes;
    if(value.t==V::Obj){V out=V::makeObj();out.obj.reserve(value.obj.size());for(const auto& field:value.obj)out.obj.emplace_back(field.first,unpackChecked(field.second,blobs));return out;}
    if(value.t==V::Arr){V out=V::makeArr();out.arr.reserve(value.arr.size());for(const auto& child:value.arr)out.arr.push_back(unpackChecked(child,blobs));return out;}
    return value;
}
V unpack(const V& value,const V& blobs){
    // Validate the whole expansion before allocating any expanded blob copies.
    // Repeated references each consume real memory; sequential replay states
    // receive fresh allowance instead of an accumulated lifetime editing quota.
    DocumentReadBudget072 budget;preflightUnpack(value,blobs,budget);return unpackChecked(value,blobs);
}
// Compare the values that the JSON writer actually emits, preserving field and
// array order. A scalar edit can then skip unchanged geometry recipes directly.
bool sameSerializedValue(const V& a,const V& b){
    auto nullValue=[](const V& v){return v.t==V::Null||(v.t==V::Num&&!std::isfinite(v.num));};
    if(nullValue(a)||nullValue(b))return nullValue(a)&&nullValue(b);
    if(a.t!=b.t)return false;
    switch(a.t){
        case V::Bool:return a.b==b.b;
        case V::Num:return a.num==b.num;
        case V::Str:return a.str==b.str;
        case V::Arr:
            if(a.arr.size()!=b.arr.size())return false;
            for(size_t i=0;i<a.arr.size();++i)if(!sameSerializedValue(a.arr[i],b.arr[i]))return false;
            return true;
        case V::Obj:
            if(a.obj.size()!=b.obj.size())return false;
            for(size_t i=0;i<a.obj.size();++i)if(a.obj[i].first!=b.obj[i].first||!sameSerializedValue(a.obj[i].second,b.obj[i].second))return false;
            return true;
        default:return false;
    }
}
void diff(const V& before,const V& after,V path,V& delta,V& blobs){
    if(sameSerializedValue(before,after))return;
    if(before.t==V::Obj&&after.t==V::Obj){
        for(const auto& old:before.obj)if(!after.find(old.first.c_str())){V op=V::makeObj(),p=path;p.arr.push_back(V::makeStr(old.first));op.set("op",V::makeStr("erase"));op.set("path",p);delta.arr.push_back(op);}
        for(const auto& item:after.obj){V p=path;p.arr.push_back(V::makeStr(item.first));if(auto old=before.find(item.first.c_str()))diff(*old,item.second,p,delta,blobs);else{V op=V::makeObj();op.set("op",V::makeStr("set"));op.set("path",p);op.set("value",pack(item.second,blobs));delta.arr.push_back(op);}}return;
    }
    if(before.t==V::Arr&&after.t==V::Arr){
        for(size_t i=0;i<std::min(before.arr.size(),after.arr.size());++i){V p=path;p.arr.push_back(V::makeNum((double)i));diff(before.arr[i],after.arr[i],p,delta,blobs);}
        for(size_t i=before.arr.size();i>after.arr.size();--i){V op=V::makeObj(),p=path;p.arr.push_back(V::makeNum((double)(i-1)));op.set("op",V::makeStr("erase"));op.set("path",p);delta.arr.push_back(op);}
        for(size_t i=before.arr.size();i<after.arr.size();++i){V op=V::makeObj(),p=path;p.arr.push_back(V::makeNum((double)i));op.set("op",V::makeStr("set"));op.set("path",p);op.set("value",pack(after.arr[i],blobs));delta.arr.push_back(op);}return;
    }
    V op=V::makeObj();op.set("op",V::makeStr("set"));op.set("path",path);op.set("value",pack(after,blobs));delta.arr.push_back(op);
}
size_t index(const V& v,size_t n){if(v.t!=V::Num||v.num<0||v.num!=std::floor(v.num)||v.num>=(double)n)throw std::runtime_error("Invalid history array index");return (size_t)v.num;}
// stateBytes is the serialized size of state on entry. 084A: journal
// validation passes the size of the dump it already holds for this state.
void applySized(V& state,const V& delta,const V& blobs,size_t stateBytes){
    if(delta.t!=V::Arr)throw std::runtime_error("Invalid authoring delta");
    auto resize=[&](size_t removed,size_t added){if(removed>stateBytes||added>std::numeric_limits<size_t>::max()-(stateBytes-removed))throw std::runtime_error("History logical authoring size arithmetic overflow");stateBytes=stateBytes-removed+added;};
    for(const auto& operation:delta.arr){const V& path=need(operation,"path");const std::string op=text(operation,"op");if(path.t!=V::Arr||path.arr.size()>64||(op!="set"&&op!="erase"))throw std::runtime_error("Invalid history delta path/op");
        V* target=&state;
        for(size_t i=0;i+1<path.arr.size();++i){const auto& key=path.arr[i];if(target->t==V::Obj&&key.t==V::Str)target=&member(*target,key.str.c_str());else if(target->t==V::Arr)target=&target->arr[index(key,target->arr.size())];else throw std::runtime_error("History delta path not found");}
        if(path.arr.empty()){if(op!="set")throw std::runtime_error("Cannot erase history root");V next=unpack(need(operation,"value"),blobs);resize(stateBytes,next.dump().size());state=std::move(next);continue;}
        const V& key=path.arr.back();if(target->t==V::Obj&&key.t==V::Str){const V* old=target->find(key.str.c_str());if(op=="erase"){if(!old)throw std::runtime_error("History erase path not found");resize(old->dump().size()+key.dump().size()+1+(target->obj.size()>1?1:0),0);erase(*target,key.str);}else{V next=unpack(need(operation,"value"),blobs);resize(old?old->dump().size():0,next.dump().size()+(old?0:key.dump().size()+1+(target->obj.empty()?0:1)));target->set(key.str,std::move(next));}}
        else if(target->t==V::Arr){if(op=="set"&&key.t==V::Num&&key.num==(double)target->arr.size()){V next=unpack(need(operation,"value"),blobs);resize(0,next.dump().size()+(target->arr.empty()?0:1));target->arr.push_back(std::move(next));}else{size_t i=index(key,target->arr.size());if(op=="erase"){resize(target->arr[i].dump().size()+(target->arr.size()>1?1:0),0);target->arr.erase(target->arr.begin()+i);}else{V next=unpack(need(operation,"value"),blobs);resize(target->arr[i].dump().size(),next.dump().size());target->arr[i]=std::move(next);}}}else throw std::runtime_error("History delta target not found");
    }
    canonical(state);
}
void apply(V& state,const V& delta,const V& blobs){
    if(delta.t!=V::Arr)throw std::runtime_error("Invalid authoring delta");
    applySized(state,delta,blobs,state.dump().size());
}
const V* node(const V& h,const std::string& id){const auto& nodes=need(h,"nodes");if(nodes.t!=V::Arr)throw std::runtime_error("Invalid history node storage");for(auto n=nodes.arr.rbegin();n!=nodes.arr.rend();++n)if(text(*n,"id")==id)return &*n;return nullptr;}
std::string stateHash(const V& h,const std::string& id){if(id==text(h,"baseline_id"))return text(h,"baseline_sha256");auto n=node(h,id);if(!n)throw std::runtime_error("Iteration id not found");return text(*n,"after_sha256");}
using NodeIndex=std::unordered_map<std::string,const V*>;
NodeIndex indexedNodes(const V& h){
    const auto& nodes=need(h,"nodes");if(nodes.t!=V::Arr)throw std::runtime_error("Invalid history node storage");NodeIndex index;index.reserve(nodes.arr.size());
    for(const auto& n:nodes.arr)if(!index.emplace(text(n,"id"),&n).second)throw std::runtime_error("Duplicate history node identity");return index;
}
V replayIndexed(const V& h,const std::string& id,const NodeIndex& index){
    // Traversal is bounded by the actual retained graph. A visited-ID set
    // detects cycles without imposing a project-size or replay-operation quota.
    std::vector<const V*> chain;std::set<std::string> visited;std::string cursor=id;const std::string baseline=text(h,"baseline_id");
    while(cursor!=baseline){const auto found=index.find(cursor);if(found==index.end()||!visited.insert(cursor).second)throw std::runtime_error("Iteration id not found or cyclic history");chain.push_back(found->second);cursor=text(*found->second,"parent_id");}
    const V& blobs=need(h,"blobs");V state=unpack(need(h,"baseline"),blobs);for(auto it=chain.rbegin();it!=chain.rend();++it)apply(state,need(**it,"delta"),blobs);return state;
}
V replay(const V& h,const std::string& id){return replayIndexed(h,id,indexedNodes(h));}
std::string nodeId(V n){erase(n,"id");canonical(n);return "iteration-"+iterationSha256(n.dump());}
// 049A: schema 2 journals were rewritten without derived baked-frame payloads and must stay free of them.
bool payloadKey(const std::string& key){return key=="frames_f32le_base64"||key=="coordinates_f32le_base64";}
bool inlineBakeState(const V& state){const V* motions=state.find("motions");if(!motions||motions->t!=V::Arr)return false;for(const auto& row:motions->arr)if(const auto* bake=row.find("bake");bake&&bake->t==V::Obj)for(const auto& item:bake->obj)if(payloadKey(item.first))return true;return false;}
void validateMigrations(const V& h){
    const V& list=need(h,"migrations");if(list.t!=V::Arr||list.arr.empty()||list.arr.size()>16)throw std::runtime_error("Schema 2 history requires 1..16 migration records");
    for(const auto& m:list.arr){if(m.t!=V::Obj||m.dump().size()>8192||text(m,"kind")!="derived_bakes"||text(m,"utc").size()!=20||text(m,"provenance")!="caller_declared")throw std::runtime_error("Invalid history migration record");validateActor(need(m,"actor"));}
}
V fresh(const V& baseline){V h=V::makeObj(),blobs=V::makeObj();const std::string hash=iterationSha256(baseline.dump()),id="baseline-"+hash;h.set("schema",V::makeNum(1));h.set("baseline_id",V::makeStr(id));h.set("baseline_sha256",V::makeStr(hash));h.set("baseline",pack(baseline,blobs));h.set("head_id",V::makeStr(id));h.set("nodes",V::makeArr());h.set("blobs",blobs);h.set("undo_ids",V::makeArr());h.set("redo_ids",V::makeArr());return h;}
// Only canonical authoring validation is memoized. The complete journal chain,
// blob identities, deltas, current head and undo/redo stacks are checked on every
// call. These authoring checks consume retained data, not external source bytes;
// current external-file verification remains in the document execution path.
// Exact bytes (including source version) are the key, never a digest alone.
struct AuthoringMemo {
    std::unordered_map<std::string,uint64_t> entries;
    size_t bytes=0;uint64_t clock=0;
};
AuthoringMemo& authoringMemo(){static thread_local AuthoringMemo memo;return memo;}
bool authoringMemoHit(const std::string& bytes){auto& memo=authoringMemo();if(auto found=memo.entries.find(bytes);found!=memo.entries.end()){found->second=++memo.clock;return true;}return false;}
void authoringMemoRetain(const std::string& bytes){
    auto& memo=authoringMemo();if(authoringMemoHit(bytes))return;
    constexpr size_t byteLimit=16u*1024u*1024u,entryLimit=512;
    if(bytes.size()<=byteLimit){
        while(!memo.entries.empty()&&(memo.entries.size()>=entryLimit||memo.bytes>byteLimit-bytes.size())){
            auto oldest=std::min_element(memo.entries.begin(),memo.entries.end(),[](const auto& a,const auto& b){return a.second<b.second;});
            memo.bytes-=oldest->first.size();memo.entries.erase(oldest);
        }
        memo.entries.emplace(bytes,++memo.clock);memo.bytes+=bytes.size();
    }
}
// The complete authoring parser and its canonical serialization must
// reproduce these exact bytes. Reads no shared mutable state of its own.
bool authoringRoundTrip(const std::string& bytes,std::string& error){Document parsed;return documentFromJson(bytes,parsed,&error)&&iterationAuthoring(parsed).dump()==bytes;}
bool validAuthoringSnapshot(const V& state,const std::string& bytes,std::string& error){
    if(state.find("iteration_history")||state.find("usage"))return false;
    if(authoringMemoHit(bytes))return true;
    if(!authoringRoundTrip(bytes,error))return false;
    authoringMemoRetain(bytes);
    return true;
}
// 084A: the per-state checks of one journal validation (the state digest and
// the authoring round trip) depend only on that state's serialized bytes.
// Workers run them while the caller continues the strictly sequential replay.
// Every submitted check finishes before a result is reported, and the
// earliest failing state in journal order is reported exactly as the
// sequential loop would have reported it. Retained memo entries follow the
// same order on the calling thread.
class JournalStateChecks084A {
public:
    struct Job {std::string bytes,expectedHash,prefix;bool roundTrip=true,forbiddenKeys=false,done=false,ok=false;std::string error;std::exception_ptr failure;};
    explicit JournalStateChecks084A(unsigned threads):window_(std::max(4u,4*threads)){try{for(unsigned i=0;i<threads;++i)workers_.emplace_back([this]{run();});}catch(...){close();throw;}}
    ~JournalStateChecks084A(){close();}
    JournalStateChecks084A(const JournalStateChecks084A&)=delete;
    JournalStateChecks084A& operator=(const JournalStateChecks084A&)=delete;
    bool failed(){std::lock_guard<std::mutex> lock(mutex_);drainLocked();return failedIndex_!=npos;}
    void submit(Job job){
        std::unique_lock<std::mutex> lock(mutex_);
        for(;;){drainLocked();if(failedIndex_!=npos)return;if(jobs_.size()-drained_<window_)break;done_.wait(lock);}
        jobs_.push_back(std::move(job));work_.notify_one();
    }
    // Waits for every submitted check; the earliest failure or nullptr.
    const Job* finish(){
        std::unique_lock<std::mutex> lock(mutex_);done_.wait(lock,[&]{return completed_==jobs_.size();});drainLocked();
        return failedIndex_==npos?nullptr:&jobs_[failedIndex_];
    }
    [[noreturn]] static void report(const Job& job){if(job.failure)std::rethrow_exception(job.failure);throw std::runtime_error(job.error);}
private:
    static constexpr size_t npos=std::numeric_limits<size_t>::max();
    std::mutex mutex_;std::condition_variable work_,done_;std::deque<Job> jobs_;std::vector<std::thread> workers_;
    size_t next_=0,completed_=0,drained_=0,failedIndex_=npos,window_;bool closing_=false;
    void drainLocked(){while(failedIndex_==npos&&drained_<jobs_.size()&&jobs_[drained_].done){auto& job=jobs_[drained_];if(!job.ok){failedIndex_=drained_;break;}if(job.roundTrip)authoringMemoRetain(job.bytes);std::string().swap(job.bytes);++drained_;}}
    static void check(Job& job){
        try{
            if(!job.expectedHash.empty()&&iterationSha256(job.bytes)!=job.expectedHash){job.error="History authoring delta digest mismatch";return;}
            if(job.forbiddenKeys){job.error=job.prefix;return;}
            std::string error;if(job.roundTrip&&!authoringRoundTrip(job.bytes,error)){job.error=job.prefix+error;return;}
            job.ok=true;
        }catch(...){job.failure=std::current_exception();}
    }
    void run(){
        std::unique_lock<std::mutex> lock(mutex_);
        for(;;){work_.wait(lock,[&]{return closing_||next_<jobs_.size();});if(next_>=jobs_.size())return;
            Job& job=jobs_[next_++];lock.unlock();check(job);lock.lock();job.done=true;++completed_;done_.notify_all();}
    }
    void close(){{std::lock_guard<std::mutex> lock(mutex_);closing_=true;}work_.notify_all();for(auto& worker:workers_)if(worker.joinable())worker.join();workers_.clear();}
};
unsigned journalCheckThreads084A(size_t nodes){
    // Short journals keep the original single-thread path.
    // The configured CPU allowance (ARK_CPU_THREADS) bounds the workers; a
    // policy that cannot be read never changes the validation result.
    if(nodes<16)return 0;
    unsigned cpu=1;try{cpu=std::max(1u,currentResourcePolicy071D().cpuThreads);}catch(...){return 0;}
    return std::min(8u,cpu>1?cpu-1:0u);
}
}

std::string iterationSha256(const std::string& bytes){
    std::string accelerated;if(bytes.size()>=256&&platformSha256074B(bytes,accelerated))return accelerated;
    static constexpr uint32_t k[]={0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};auto rr=[](uint32_t x,int n){return (x>>n)|(x<<(32-n));};
    std::vector<unsigned char> data(bytes.begin(),bytes.end());uint64_t bits=(uint64_t)data.size()*8;data.push_back(0x80);while(data.size()%64!=56)data.push_back(0);for(int i=7;i>=0;--i)data.push_back((unsigned char)(bits>>(i*8)));
    for(size_t offset=0;offset<data.size();offset+=64){uint32_t w[64];for(int i=0;i<16;++i)w[i]=(uint32_t(data[offset+i*4])<<24)|(uint32_t(data[offset+i*4+1])<<16)|(uint32_t(data[offset+i*4+2])<<8)|data[offset+i*4+3];for(int i=16;i<64;++i){uint32_t a=w[i-15],b=w[i-2];w[i]=w[i-16]+(rr(a,7)^rr(a,18)^(a>>3))+w[i-7]+(rr(b,17)^rr(b,19)^(b>>10));}uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],q=h[7];for(int i=0;i<64;++i){uint32_t t1=q+(rr(e,6)^rr(e,11)^rr(e,25))+((e&f)^((~e)&g))+k[i]+w[i],t2=(rr(a,2)^rr(a,13)^rr(a,22))+((a&b)^(a&c)^(b&c));q=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;}h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=q;}
    const char* hex="0123456789abcdef";std::string out;for(auto word:h)for(int shift=28;shift>=0;shift-=4)out+=hex[(word>>shift)&15];return out;
}
// 076A: actor.run is a host-declared per-run identifier for activity-feedback
// provenance. It belongs to the activity ledger only; journal actors keep their
// four declared fields so saved histories stay readable by earlier builds.
V iterationActor(const V& args){if(auto actor=args.find("actor")){V declared=*actor;if(declared.t==V::Obj)declared.obj.erase(std::remove_if(declared.obj.begin(),declared.obj.end(),[](const auto& field){return field.first=="run";}),declared.obj.end());validateActor(declared);return declared;}V actor=V::makeObj();actor.set("kind",V::makeStr("client"));actor.set("id",V::makeStr("unspecified"));return actor;}
V iterationAuthoring(const Document& document){return documentValue(document,false,false);}
// 090B: runs `first` here and `second` on a pool worker, or here as well when no
// worker has taken it by the time `first` returns; a busy pool never delays the
// commit. Both are pure functions of their own inputs. The first failure in
// source order is rethrown, as in the serial code.
template<class First,class Second> static void bothSides090B(First&& first,Second&& second){
    struct Claim {std::atomic<bool> taken{false};std::mutex mutex;std::condition_variable finished;bool done=false;std::exception_ptr error;};
    auto claim=std::make_shared<Claim>();
    try{ThreadPool::get().submit([claim,&second]{
        if(claim->taken.exchange(true))return;
        try{second();}catch(...){claim->error=std::current_exception();}
        {std::lock_guard<std::mutex> lock(claim->mutex);claim->done=true;}claim->finished.notify_one();});}
    catch(...){} // could not queue: this thread runs both
    std::exception_ptr firstError;try{first();}catch(...){firstError=std::current_exception();}
    if(!claim->taken.exchange(true)){try{second();}catch(...){claim->error=std::current_exception();}}
    else{std::unique_lock<std::mutex> lock(claim->mutex);claim->finished.wait(lock,[&]{return claim->done;});}
    if(firstError)std::rethrow_exception(firstError);
    if(claim->error)std::rethrow_exception(claim->error);
}
static bool appendTransition(Document& after,const Document& before,const std::string& tool,const V& args,const std::string& restoredFrom,bool skipUnchanged){
    OpenPhase084A compare("session.transaction_authoring_compare");
    // 090B: the two authoring values, then their two digests, on two threads.
    V previous,next;
    bothSides090B([&]{previous=iterationAuthoring(before);},[&]{next=iterationAuthoring(after);});
    if(skipUnchanged&&restoredFrom.empty()&&sameSerializedValue(previous,next))return false;
    std::string previousHash,nextHash;
    bothSides090B([&]{previousHash=iterationSha256(previous.dump());},[&]{nextHash=iterationSha256(next.dump());});
    compare.stop();
    V h=before.iterationHistory.t==V::Obj?before.iterationHistory:fresh(previous);
    if(need(h,"nodes").t!=V::Arr)throw std::runtime_error("Invalid history node storage");
    const std::string oldHead=text(h,"head_id"),parent=restoredFrom.empty()?oldHead:restoredFrom;
    if(previousHash!=stateHash(h,oldHead))throw std::runtime_error("Active authoring does not match iteration history head");
    V delta=V::makeArr();diff(restoredFrom.empty()?previous:replay(h,parent),next,V::makeArr(),delta,member(h,"blobs"));
    V n=V::makeObj();n.set("parent_id",V::makeStr(parent));n.set("previous_head_id",V::makeStr(oldHead));n.set("actor",iterationActor(args));n.set("provenance",V::makeStr("caller_declared"));n.set("tool",V::makeStr(tool));
    std::string motivation;if(auto m=args.find("motivation")){if(m->t!=V::Str||m->str.size()>4096)throw std::runtime_error("motivation must be text of at most 4096 bytes");motivation=m->str;}
    n.set("motivation",V::makeStr(motivation));n.set("utc",V::makeStr(utc()));n.set("before_sha256",V::makeStr(previousHash));n.set("after_sha256",V::makeStr(nextHash));n.set("delta",delta);if(!restoredFrom.empty())n.set("restored_from_id",V::makeStr(restoredFrom));
    std::string summary=tool;if(auto commands=args.find("commands");commands&&commands->t==V::Arr&&!commands->arr.empty()){const V& first=commands->arr.front();if(auto op=first.find("op");op&&op->t==V::Str)summary=op->str;for(const char* key:{"name","id"})if(auto subject=first.find(key)){summary+=" "+(subject->t==V::Str?subject->str:subject->dump());break;}if(commands->arr.size()>1)summary+=" (+"+std::to_string(commands->arr.size()-1)+" commands)";}if(summary.size()>300)summary.resize(300);n.set("summary",V::makeStr(summary));
    // Ordinal disambiguates identical successful mutations within one UTC second.
    n.set("ordinal",V::makeNum(need(h,"nodes").arr.size()+1));const std::string id=nodeId(n);n.set("id",V::makeStr(id));member(h,"nodes").arr.push_back(n);h.set("head_id",V::makeStr(id));
    if((tool=="doc_undo"||tool=="doc_redo")&&before.iterationHistory.t==V::Obj){auto& source=member(h,tool=="doc_undo"?"undo_ids":"redo_ids");auto& destination=member(h,tool=="doc_undo"?"redo_ids":"undo_ids");if(source.arr.empty())throw std::runtime_error("No iteration history available");source.arr.pop_back();destination.arr.push_back(V::makeStr(oldHead));}
    else{member(h,"undo_ids").arr.push_back(V::makeStr(oldHead));member(h,"redo_ids").arr.clear();}
    after.iterationHistory=std::move(h);
    return true;
}
void iterationAppend(Document& after,const Document& before,const std::string& tool,const V& args,const std::string& restoredFrom){
    appendTransition(after,before,tool,args,restoredFrom,false);
}
bool iterationAppendIfChanged(Document& after,const Document& before,const std::string& tool,const V& args,const std::string& restoredFrom){
    return appendTransition(after,before,tool,args,restoredFrom,true);
}
V iterationInfo(const Document& document,size_t limit,const std::string& beforeId){
    if(limit<1||limit>64)throw std::runtime_error("History limit must be an integer from 1 to 64");
    V out=V::makeObj(),rows=V::makeArr(),heads=V::makeArr();const V& h=document.iterationHistory;
    out.set("head_id",V::makeStr(h.t==V::Obj?text(h,"head_id"):""));out.set("baseline_id",V::makeStr(h.t==V::Obj?text(h,"baseline_id"):""));
    if(h.t==V::Obj){const auto& nodes=need(h,"nodes").arr;std::set<std::string> parents;for(const auto& n:nodes)parents.insert(text(n,"parent_id"));for(const auto& n:nodes)if(!parents.count(text(n,"id")))heads.arr.push_back(need(n,"id"));if(nodes.empty())heads.arr.push_back(need(h,"baseline_id"));
        size_t end=nodes.size();if(!beforeId.empty()){if(beforeId==text(h,"baseline_id"))end=0;else{auto found=std::find_if(nodes.begin(),nodes.end(),[&](const V& n){return text(n,"id")==beforeId;});if(found==nodes.end())throw std::runtime_error("History before_id cursor not found");end=(size_t)(found-nodes.begin());}}
        for(size_t i=end;i>0&&rows.arr.size()<limit;--i){V meta=nodes[i-1];erase(meta,"delta");rows.arr.push_back(meta);}const bool more=end>rows.arr.size();out.set("has_more",V::makeBool(more));out.set("next_before_id",V::makeStr(more?text(rows.arr.back(),"id"):""));out.set("node_count",V::makeNum(nodes.size()));out.set("storage_bytes",V::makeNum(h.dump().size()));
    }else{if(!beforeId.empty())throw std::runtime_error("History before_id cursor not found");out.set("has_more",V::makeBool(false));out.set("next_before_id",V::makeStr(""));out.set("node_count",V::makeNum(0));out.set("storage_bytes",V::makeNum(0));}
    if(h.t==V::Obj){out.set("schema",*h.find("schema"));if(const auto* receipt=h.find("compaction"))out.set("compaction",*receipt);out.set("undo_count",V::makeNum(need(h,"undo_ids").arr.size()));out.set("redo_count",V::makeNum(need(h,"redo_ids").arr.size()));if(const auto* migrations=h.find("migrations"))out.set("migrations",*migrations);size_t references=0,bytes=0;iterationInlineBakePayloads(h,references,bytes);
        V payloads=V::makeObj();payloads.set("references",V::makeNum((double)references));payloads.set("bytes",V::makeNum((double)bytes));if(references)payloads.set("hint",V::makeStr("These 044B-048B baked frames are derived data. history_migrate_derived{path,expected_revision,confirm:true} removes them from the journal after writing a backup."));out.set("inline_bake_payloads",payloads);}
    out.set("nodes",rows);out.set("branch_heads",heads);out.set("max_nodes",V{});out.set("growth_policy",V::makeStr("resource_limited_no_automatic_pruning"));out.set("max_document_bytes",V{});out.set("document_bytes",V::makeNum(documentToJson(document).size()));out.set("actor_identity_verified",V::makeBool(false));return out;
}
void iterationRestore(const Document& source,const std::string& id,Document& target){if(source.iterationHistory.t!=V::Obj)throw std::runtime_error("No iteration history available");V state=replay(source.iterationHistory,id);std::string error;if(!documentFromJson(state.dump(),target,&error))throw std::runtime_error("Iteration authoring invalid: "+error);target.usage=source.usage;target.agentActivity=source.agentActivity;target.iterationHistory=source.iterationHistory;target.nextFeatureId_=std::max(target.nextFeatureId_,source.nextFeatureId_);target.nextAssemblyId_=std::max(target.nextAssemblyId_,source.nextAssemblyId_);target.nextMateId_=std::max(target.nextMateId_,source.nextMateId_);}
std::string iterationUndoTarget(const Document& document,bool redo){const V& h=document.iterationHistory;if(h.t!=V::Obj)throw std::runtime_error("No iteration history available");const V& ids=need(h,redo?"redo_ids":"undo_ids");if(ids.t!=V::Arr||ids.arr.empty())throw std::runtime_error("No iteration history available");return ids.arr.back().str;}
void iterationPersist(V& root,const Document& document){
    if(document.iterationHistory.t!=V::Obj)return;
    V blobs=need(document.iterationHistory,"blobs"),packed=root;
    // These ledgers are persisted with the document, but are deliberately absent
    // from iterationAuthoring and may grow between CAD commits. Keep their exact
    // values inline instead of requiring their strings in the CAD blob journal.
    // Authored geometry still has to use the existing, verified journal blobs.
    for(auto& item:packed.obj)if(item.first!="usage"&&item.first!="agent_activity")item.second=pack(item.second,blobs);
    if(blobs.dump()!=need(document.iterationHistory,"blobs").dump())throw std::runtime_error("Current document has unjournaled large authoring payload");
    root=std::move(packed);root.set("version",V::makeNum(std::max(document.iterationHistory.find("compaction")?50.:27.,root.find("version")?root.find("version")->asNum():27.)));root.set("iteration_history",document.iterationHistory);
}
void iterationInlineBakePayloads(const V& h,size_t& references,size_t& bytes){
    references=bytes=0;if(h.t!=V::Obj)return;const V* blobs=h.find("blobs");std::set<std::string> counted;
    auto charge=[&](const V& value){++references;if(value.t==V::Str)bytes+=value.str.size();else if(const auto* ref=value.find("$ark_history_blob");ref&&ref->t==V::Str&&blobs&&counted.insert(ref->str).second)if(const auto* blob=blobs->find(ref->str.c_str());blob&&blob->t==V::Str)bytes+=blob->str.size();};
    std::function<void(const V&)> walk=[&](const V& v){
        if(v.t==V::Obj){if(const auto* path=v.find("path");path&&path->t==V::Arr&&!path->arr.empty()&&path->arr.back().t==V::Str&&payloadKey(path->arr.back().str))if(const auto* value=v.find("value"))charge(*value);
            for(const auto& item:v.obj){if(payloadKey(item.first))charge(item.second);else walk(item.second);}}
        else if(v.t==V::Arr)for(const auto& item:v.arr)walk(item);};
    if(const auto* baseline=h.find("baseline"))walk(*baseline);if(const auto* nodes=h.find("nodes"))walk(*nodes);
}
V iterationRewrite(const V& h,const std::function<void(V&)>& transform,std::map<std::string,std::string>& ids){
    const V& blobs=need(h,"blobs");V newBlobs=V::makeObj(),nodes=V::makeArr();ids.clear();
    auto mapState=[&](V state){transform(state);canonical(state);return state;};
    V original=unpack(need(h,"baseline"),blobs),mapped=mapState(original);
    const std::string baseHash=iterationSha256(mapped.dump()),baseId="baseline-"+baseHash;ids[text(h,"baseline_id")]=baseId;std::map<std::string,std::string> hashes{{baseId,baseHash}};
    V out=V::makeObj();out.set("schema",V::makeNum(2));out.set("baseline_id",V::makeStr(baseId));out.set("baseline_sha256",V::makeStr(baseHash));out.set("baseline",pack(mapped,newBlobs));
    std::string current=text(h,"baseline_id");
    for(const auto& n:need(h,"nodes").arr){
        const std::string parent=text(n,"parent_id"),previous=text(n,"previous_head_id");if(parent!=current){original=replay(h,parent);mapped=mapState(original);}
        V next=original;apply(next,need(n,"delta"),blobs);V nextMapped=mapState(next),delta=V::makeArr();diff(mapped,nextMapped,V::makeArr(),delta,newBlobs);
        V m=n;erase(m,"id");m.set("parent_id",V::makeStr(ids.at(parent)));m.set("previous_head_id",V::makeStr(ids.at(previous)));if(n.find("restored_from_id"))m.set("restored_from_id",V::makeStr(ids.at(text(n,"restored_from_id"))));
        const std::string hash=iterationSha256(nextMapped.dump());m.set("before_sha256",V::makeStr(hashes.at(ids.at(previous))));m.set("after_sha256",V::makeStr(hash));m.set("delta",delta);
        const std::string id=nodeId(m);m.set("id",V::makeStr(id));ids[text(n,"id")]=id;hashes[id]=hash;nodes.arr.push_back(std::move(m));current=text(n,"id");original=std::move(next);mapped=std::move(nextMapped);
    }
    out.set("head_id",V::makeStr(ids.at(text(h,"head_id"))));out.set("nodes",nodes);out.set("blobs",newBlobs);
    for(const char* key:{"undo_ids","redo_ids"}){V list=V::makeArr();for(const auto& id:need(h,key).arr)list.arr.push_back(V::makeStr(ids.at(id.str)));out.set(key,list);}
    if(const auto* migrations=h.find("migrations"))out.set("migrations",*migrations);if(const auto* receipt=h.find("compaction")){out.set("compaction",*receipt);out.set("compacted",V::makeBool(true));}return out;
}
V iterationCompact(const Document& source,size_t keepRecent,const V& receipt,const V& retainIds){
    if(keepRecent>256)throw std::runtime_error("HISTORY_COMPACTION_INVALID: keep_recent must be 0..256");
    if(retainIds.t!=V::Arr||retainIds.arr.size()>256)throw std::runtime_error("HISTORY_COMPACTION_INVALID: retain_ids must be an array of at most 256 iteration ids");
    const V& h=source.iterationHistory;std::string error;
    if(!iterationValidate(source,h,error))throw std::runtime_error("HISTORY_COMPACTION_INVALID: "+error);
    std::vector<const V*> chain;std::string cursor=text(h,"head_id");
    while(cursor!=text(h,"baseline_id")&&chain.size()<keepRecent){const V* n=node(h,cursor);chain.push_back(n);cursor=text(*n,"parent_id");}
    V state=replay(h,cursor),out=fresh(state);const V baselineState=state;out.set("schema",need(h,"schema"));
    if(const auto* migrations=h.find("migrations"))out.set("migrations",*migrations);
    std::map<std::string,std::string> ids{{cursor,text(out,"baseline_id")}};
    V mapping=V::makeArr();auto mapped=[&](const std::string& old,const std::string& current){V item=V::makeObj();item.set("original_id",V::makeStr(old));item.set("id",V::makeStr(current));mapping.arr.push_back(item);};mapped(cursor,text(out,"baseline_id"));
    for(auto it=chain.rbegin();it!=chain.rend();++it){const V& n=**it;V next=state;apply(next,need(n,"delta"),need(h,"blobs"));V delta=V::makeArr();diff(state,next,V::makeArr(),delta,member(out,"blobs"));
        V m=n;erase(m,"id");erase(m,"restored_from_id");m.set("original_id",need(n,"id"));m.set("original_parent_id",need(n,"parent_id"));m.set("original_previous_head_id",need(n,"previous_head_id"));
        m.set("parent_id",need(out,"head_id"));m.set("previous_head_id",need(out,"head_id"));m.set("before_sha256",V::makeStr(iterationSha256(state.dump())));m.set("delta",delta);m.set("ordinal",V::makeNum(need(out,"nodes").arr.size()+1));
        const std::string id=nodeId(m);m.set("id",V::makeStr(id));member(out,"nodes").arr.push_back(m);out.set("head_id",V::makeStr(id));ids[text(n,"id")]=id;mapped(text(n,"id"),id);state=std::move(next);
    }
    // Explicit selected states can be preserved even when they are on another
    // branch or older than the ancestor suffix. They do not change the head.
    for(const auto& selected:retainIds.arr){
        if(selected.t!=V::Str||selected.str.empty())throw std::runtime_error("HISTORY_COMPACTION_INVALID: retain_ids requires iteration ids");
        if(ids.count(selected.str))continue;
        if(need(out,"nodes").arr.size()>=256)throw std::runtime_error("HISTORY_COMPACTION_INVALID: combined retained nodes exceed 256");
        const V selectedState=replay(h,selected.str);V delta=V::makeArr();diff(baselineState,selectedState,V::makeArr(),delta,member(out,"blobs"));
        const V* original=node(h,selected.str);V m=original?*original:V::makeObj();erase(m,"id");erase(m,"restored_from_id");
        if(!original){m.set("actor",need(receipt,"actor"));m.set("provenance",V::makeStr("caller_declared"));m.set("tool",V::makeStr("history_compact"));m.set("motivation",V::makeStr("Explicitly retained archived baseline"));m.set("utc",V::makeStr(utc()));m.set("summary",V::makeStr("Explicitly retained archived baseline"));}
        m.set("original_id",selected);m.set("original_parent_id",original?need(*original,"parent_id"):selected);m.set("original_previous_head_id",original?need(*original,"previous_head_id"):selected);m.set("parent_id",need(out,"baseline_id"));m.set("previous_head_id",need(out,"baseline_id"));m.set("before_sha256",need(out,"baseline_sha256"));m.set("after_sha256",V::makeStr(iterationSha256(selectedState.dump())));m.set("delta",delta);m.set("ordinal",V::makeNum(need(out,"nodes").arr.size()+1));
        const auto id=nodeId(m);m.set("id",V::makeStr(id));member(out,"nodes").arr.push_back(m);ids[selected.str]=id;mapped(selected.str,id);
    }
    // Undo means previous active state (including across branches), not parent.
    // Keep only the contiguous suffix; never silently skip an omitted target.
    V undo=V::makeArr();const auto& oldUndo=need(h,"undo_ids").arr;
    for(auto it=oldUndo.rbegin();it!=oldUndo.rend();++it){auto found=ids.find(it->str);if(found==ids.end())break;undo.arr.insert(undo.arr.begin(),V::makeStr(found->second));}
    out.set("undo_ids",undo);V record=receipt;record.set("format",V::makeStr("ark.history_compaction.v1"));record.set("utc",V::makeStr(utc()));record.set("previous_head_id",need(h,"head_id"));record.set("previous_baseline_id",need(h,"baseline_id"));record.set("baseline_id",need(out,"baseline_id"));record.set("head_id",need(out,"head_id"));record.set("retained_ids",mapping);
    record.set("nodes_before",V::makeNum(need(h,"nodes").arr.size()));record.set("nodes_retained",V::makeNum(need(out,"nodes").arr.size()));record.set("ancestor_nodes_retained",V::makeNum(chain.size()));record.set("selected_extra_nodes",V::makeNum(need(out,"nodes").arr.size()-chain.size()));record.set("undo_retained",V::makeNum(undo.arr.size()));record.set("redo_cleared",V::makeNum(need(h,"redo_ids").arr.size()));
    size_t omittedHeads=0;const V sourceInfo=iterationInfo(source);for(const auto& head:need(sourceInfo,"branch_heads").arr)if(!ids.count(head.str))++omittedHeads;
    record.set("archived_branch_heads",V::makeNum(omittedHeads));record.set("policy",V::makeStr("head_ancestor_suffix_contiguous_undo_clear_redo"));
    V signedRecord=record;canonical(signedRecord);record.set("sha256",V::makeStr(iterationSha256(signedRecord.dump())));out.set("compaction",record);out.set("compacted",V::makeBool(true));return out;
}
bool iterationExpand(V& root,V& history,std::string& error){try{if(auto h=root.find("iteration_history")){if(!root.find("version")||(root.find("version")->num<27||root.find("version")->num>62))throw std::runtime_error("Iteration history requires a supported document version 27 or later");if(h->find("compaction")&&root.find("version")->num<50)throw std::runtime_error("Compacted history requires document version 50");history=*h;erase(root,"iteration_history");root=unpack(root,need(history,"blobs"));}else if(root.find("version")&&root.find("version")->num==27)throw std::runtime_error("Version 27 requires iteration history");return true;}catch(const std::exception& e){error=e.what();return false;}}
bool iterationValidate(const Document& document,const V& h,std::string& error){
    try{if(h.t!=V::Obj||need(h,"schema").t!=V::Num||(need(h,"schema").num!=1&&need(h,"schema").num!=2))throw std::runtime_error("Unsupported iteration history schema");const V& blobs=need(h,"blobs"),nodes=need(h,"nodes");if(blobs.t!=V::Obj||nodes.t!=V::Arr)throw std::runtime_error("Invalid history blob/node storage");
        const auto index=indexedNodes(h);
        const bool derivedOnly=need(h,"schema").num==2;if(derivedOnly)validateMigrations(h);else if(h.find("migrations"))throw std::runtime_error("History migration records require schema 2");
        if((h.find("compacted")!=nullptr)!=(h.find("compaction")!=nullptr)||(h.find("compacted")&&(h.find("compacted")->t!=V::Bool||!h.find("compacted")->b)))throw std::runtime_error("Missing history compaction receipt or marker");
        if(const auto* record=h.find("compaction")){
            V signedRecord=*record;erase(signedRecord,"sha256");canonical(signedRecord);
            if(record->t!=V::Obj||record->dump().size()>131072||text(*record,"format")!="ark.history_compaction.v1"||text(*record,"sha256")!=iterationSha256(signedRecord.dump())||text(*record,"policy")!="head_ancestor_suffix_contiguous_undo_clear_redo")throw std::runtime_error("Invalid history compaction receipt fingerprint or policy");
            validateActor(need(*record,"actor"));const V& archive=need(*record,"archive");
            if(text(archive,"path").empty()||!digest(text(archive,"document_sha256"))||!digest(text(archive,"file_sha256"))||need(archive,"verified").t!=V::Bool||!need(archive,"verified").b||need(archive,"bytes").t!=V::Num||need(archive,"bytes").num<=0||need(*record,"retained_ids").t!=V::Arr||need(*record,"retained_ids").arr.empty()||need(*record,"retained_ids").arr.size()>257)throw std::runtime_error("Invalid history compaction archive or lineage");
        }
        auto noPayload=[&](const V& s){if(derivedOnly&&inlineBakeState(s))throw std::runtime_error("Schema 2 history state contains inline baked-frame payloads");};
        OpenPhase084A blobPhase("journal.blob_digests");
        for(const auto& blob:blobs.obj)if(!digest(blob.first)||blob.second.t!=V::Str||blob.second.str.size()<1024||iterationSha256(blob.second.str)!=blob.first)throw std::runtime_error("History blob digest mismatch");
        blobPhase.stop();OpenPhase084A baselinePhase("journal.baseline");
        V state=unpack(need(h,"baseline"),blobs);noPayload(state);std::string stateBytes=state.dump();const std::string base=text(h,"baseline_id"),baseHash=iterationSha256(stateBytes);if(base!="baseline-"+baseHash||text(h,"baseline_sha256")!=baseHash)throw std::runtime_error("History baseline digest mismatch");
        std::string parseError;
        // 084A: longer journals run each state's digest and authoring round
        // trip on bounded workers while this thread continues the replay.
        // Workers that cannot start leave the single-thread path in place.
        std::optional<JournalStateChecks084A> checks;if(const unsigned threads=journalCheckThreads084A(nodes.arr.size()))try{checks.emplace(threads);}catch(const std::system_error&){checks.reset();}
        if(checks)OpenPhase084A("journal.state_checks_parallel").stop();
        std::unordered_set<std::string> queued;
        auto queue=[&](const V& checked,std::string bytes,const std::string& expectedHash,const std::string& contentDigest,const char* prefix){
            JournalStateChecks084A::Job job;job.prefix=prefix;job.expectedHash=expectedHash;
            if(checked.find("iteration_history")||checked.find("usage"))job.forbiddenKeys=true;
            // A memo hit, or the same verified digest earlier in this journal,
            // already establishes this exact state's round trip.
            else if(authoringMemoHit(bytes)||!queued.insert(contentDigest).second)job.roundTrip=false;
            job.bytes=std::move(bytes);checks->submit(std::move(job));
        };
        size_t stateSize=stateBytes.size();
        if(checks)queue(state,std::move(stateBytes),{},baseHash,"Invalid history baseline authoring: ");
        else if(!validAuthoringSnapshot(state,stateBytes,parseError))throw std::runtime_error("Invalid history baseline authoring: "+parseError);
        baselinePhase.stop();
        std::map<std::string,std::string> hashes;hashes.emplace(base,baseHash);std::string current=base;
        try{
        for(size_t i=0;i<nodes.arr.size();++i){const V& n=nodes.arr[i];
            // An earlier state already failed; that failure is reported below.
            if(checks&&checks->failed())break;
            OpenPhase084A idPhase("journal.node_identity");const std::string id=text(n,"id"),parent=text(n,"parent_id"),previous=text(n,"previous_head_id");if(id!=nodeId(n)||hashes.count(id)||!hashes.count(parent)||!hashes.count(previous)||text(n,"before_sha256")!=hashes.at(previous)||need(n,"ordinal").num!=(double)(i+1))throw std::runtime_error("History node identity/parent/before digest mismatch");validateActor(need(n,"actor"));if(text(n,"provenance")!="caller_declared"||text(n,"motivation").size()>4096||text(n,"utc").size()!=20||text(n,"tool").empty())throw std::runtime_error("Invalid history node metadata");
            if(auto restored=n.find("restored_from_id");restored&&(restored->t!=V::Str||restored->str!=parent))throw std::runtime_error("Invalid history restore parent");
            idPhase.stop();OpenPhase084A applyPhase("journal.replay_apply");
            // The size of the previous dump is the size of this unchanged state.
            if(parent!=current){state=replayIndexed(h,parent,index);apply(state,need(n,"delta"),blobs);}else applySized(state,need(n,"delta"),blobs,stateSize);
            noPayload(state);applyPhase.stop();OpenPhase084A hashPhase("journal.state_dump_hash");stateBytes=state.dump();stateSize=stateBytes.size();
            if(checks){
                // The declared digest stands in for the next node's before_sha256
                // check; a mismatch here is an earlier failure and wins.
                const std::string& after=text(n,"after_sha256");if(!digest(after))throw std::runtime_error("History authoring delta digest mismatch");
                hashPhase.stop();queue(state,std::move(stateBytes),after,after,"Invalid iteration authoring: ");hashes.emplace(id,after);current=id;continue;
            }
            const std::string hash=iterationSha256(stateBytes);if(!digest(text(n,"after_sha256"))||hash!=text(n,"after_sha256"))throw std::runtime_error("History authoring delta digest mismatch");
            hashPhase.stop();OpenPhase084A snapshotPhase("journal.snapshot_validate");
            if(!validAuthoringSnapshot(state,stateBytes,parseError))throw std::runtime_error("Invalid iteration authoring: "+parseError);hashes.emplace(id,hash);current=id;
        }
        }catch(...){if(checks)if(const auto* failure=checks->finish())JournalStateChecks084A::report(*failure);throw;}
        if(checks){OpenPhase084A waitPhase("journal.state_checks_wait");if(const auto* failure=checks->finish())JournalStateChecks084A::report(*failure);}
        OpenPhase084A headPhase("journal.head_check");
        const std::string head=text(h,"head_id");if(!hashes.count(head)||iterationSha256(iterationAuthoring(document).dump())!=hashes.at(head))throw std::runtime_error("Current document does not match iteration head");
        for(const char* key:{"undo_ids","redo_ids"}){const V& ids=need(h,key);if(ids.t!=V::Arr||ids.arr.size()>nodes.arr.size())throw std::runtime_error("Invalid persistent undo/redo stack");for(const auto& id:ids.arr)if(id.t!=V::Str||!hashes.count(id.str))throw std::runtime_error("Persistent undo/redo target missing");}
        return true;
    }catch(const std::exception& e){error=e.what();return false;}
}
}
