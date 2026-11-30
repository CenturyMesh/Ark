// 084A open-path optimizations: results must be identical to the original
// single-thread journal validation and per-file producer verification.
#include "ark/agent.hpp"
#include "ark/iteration_history.hpp"
#include "ark/native_backend.hpp"
#include "ark/open_profile_084a.hpp"
#include "ark/serialize.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace {
using V=arkjson::Value;namespace fs=std::filesystem;size_t checks=0;
void check(bool ok,const std::string& message){++checks;if(!ok)throw std::runtime_error(message);}
V json(const std::string& text){V value;check(arkjson::parse(text,value),"fixture JSON");return value;}
const V& field(const V& value,const char* key){const auto* found=value.find(key);if(!found)throw std::runtime_error(std::string("missing ")+key);return *found;}
void applyCommands(ark::AgentSession& s,const std::string& commands){V args=V::makeObj();args.set("commands",json(commands));args.set("expected_revision",V::makeNum((double)s.revision));auto r=s.call("doc_apply",args);if(r.find("isError")->b)throw std::runtime_error(r.dump());}
struct Environment {
    std::string name,previous;bool existed=false;
    Environment(const char* key,const std::string& value):name(key){if(const char* old=std::getenv(key)){existed=true;previous=old;}set(value);}
    void set(const std::string& value){
#ifdef _WIN32
        check(_putenv_s(name.c_str(),value.c_str())==0,"test environment");
#else
        check(setenv(name.c_str(),value.c_str(),1)==0,"test environment");
#endif
    }
    ~Environment(){
#ifdef _WIN32
        _putenv_s(name.c_str(),existed?previous.c_str():"");
#else
        if(existed)setenv(name.c_str(),previous.c_str(),1);else unsetenv(name.c_str());
#endif
    }
};
struct Phases final:ark::OpenPhaseSink084A {std::mutex mutex;std::set<std::string> names;void phase(const char* name,double) noexcept override{try{std::lock_guard<std::mutex> lock(mutex);names.insert(name);}catch(...){}}};
struct Outcome {bool ok=false;std::string error;bool parallel=false,sequential=false;};
// A fresh thread has an empty authoring memo, so every state is checked.
Outcome validate(const ark::Document& document,const V& history,bool parallel){
    Outcome out;Environment cpu("ARK_CPU_THREADS",parallel?"8":"1");Phases phases;
    std::thread worker([&]{ark::openPhaseSink084A.store(&phases);out.ok=ark::iterationValidate(document,history,out.error);ark::openPhaseSink084A.store(nullptr);});worker.join();
    out.parallel=phases.names.count("journal.state_checks_parallel")!=0;out.sequential=phases.names.count("journal.snapshot_validate")!=0;return out;
}
void erase(V& value,const char* key){value.obj.erase(std::remove_if(value.obj.begin(),value.obj.end(),[&](const auto& item){return item.first==key;}),value.obj.end());}
void canonical(V& value){if(value.t==V::Obj){for(auto& item:value.obj)canonical(item.second);std::sort(value.obj.begin(),value.obj.end(),[](const auto& a,const auto& b){return a.first<b.first;});}else if(value.t==V::Arr)for(auto& item:value.arr)canonical(item);}
std::string nodeId(V node){erase(node,"id");canonical(node);return "iteration-"+ark::iterationSha256(node.dump());}
V& member(V& value,const char* key){for(auto& item:value.obj)if(item.first==key)return item.second;throw std::runtime_error(std::string("missing ")+key);}
std::string paramExpr(const V& state,const char* name){if(const auto* params=state.find("params"))for(const auto& p:params->arr)if(const auto* n=p.find("name");n&&n->str==name)return field(p,"expr").str;return {};}
// Rewritten (schema 2) journal with every digest and id recomputed by the
// library, optionally transforming the state whose parameter p equals target.
V rewritten(const V& history,const std::string& target,const std::function<void(V&)>& corrupt){
    std::map<std::string,std::string> ids;V out=ark::iterationRewrite(history,[&](V& state){if(!target.empty()&&paramExpr(state,"p")==target)corrupt(state);},ids);
    V migration=V::makeObj();V actor=V::makeObj();actor.set("kind",V::makeStr("human"));actor.set("id",V::makeStr("test"));migration.set("kind",V::makeStr("derived_bakes"));migration.set("actor",actor);migration.set("provenance",V::makeStr("caller_declared"));migration.set("utc",V::makeStr("2026-11-25T00:00:00Z"));
    V migrations=V::makeArr();migrations.arr.push_back(migration);out.set("migrations",migrations);return out;
}
void breakNodeMetadata(V& history,size_t index){auto& node=member(history,"nodes").arr.at(index);node.set("tool",V::makeStr(""));}
// Changes a node's declared result digest and re-seals only that node's id.
void breakNodeDigest(V& history,size_t index){auto& node=member(history,"nodes").arr.at(index);node.set("after_sha256",V::makeStr(std::string(64,'0')));node.set("id",V::makeStr(nodeId(node)));}
void same(const Outcome& parallel,const Outcome& sequential,const std::string& expected,const char* label){
    check(parallel.ok==sequential.ok&&parallel.error==sequential.error,std::string(label)+": parallel/sequential differ: '"+parallel.error+"' vs '"+sequential.error+"'");
    check(sequential.sequential,std::string(label)+": sequential reference path was not taken");
    if(std::thread::hardware_concurrency()>=2)check(parallel.parallel,std::string(label)+": parallel state checks were not exercised");
    if(expected.empty())check(parallel.ok,std::string(label)+": expected success, got '"+parallel.error+"'");
    else check(!parallel.ok&&parallel.error.find(expected)!=std::string::npos,std::string(label)+": expected '"+expected+"', got '"+parallel.error+"'");
}
ark::AgentSession journaled(int commits){
    ark::AgentSession s;s.suppressFailureCapture();
    applyCommands(s,R"([{"op":"param.set","name":"p","expr":"1"},{"op":"feature.add","type":"box","name":"Block","p":{"dx":"p+10","dy":"5","dz":"5"}},{"op":"feature.add","type":"box","name":"Other","p":{"dx":"3","dy":"4","dz":"5"}}])");
    for(int i=2;i<=commits;++i){applyCommands(s,R"([{"op":"param.set","name":"p","expr":")"+std::to_string(i)+R"("}])");if(i%10==0)applyCommands(s,R"([{"op":"feature.edit","id":2,"p":{"dx":")"+std::to_string(3+i%4)+R"("}}])");}
    return s;
}
void journalEquivalence(){
    auto s=journaled(48);const V& history=s.document.iterationHistory;check(field(history,"nodes").arr.size()>=48,"fixture journal length");
    same(validate(s.document,history,true),validate(s.document,history,false),"","valid journal");
    {V rewrittenHistory=rewritten(history,"",{});same(validate(s.document,rewrittenHistory,true),validate(s.document,rewrittenHistory,false),"","valid rewritten journal");}
    auto invalid=[](V& state){for(auto& f:member(state,"features").arr)if(field(f,"name").str=="Other")f.set("type",V::makeStr("bogus_084a"));};
    {V h=rewritten(history,"6",invalid);same(validate(s.document,h,true),validate(s.document,h,false),"Invalid iteration authoring: unknown feature type: bogus_084a","invalid authoring state");}
    {V h=rewritten(history,"6",invalid);breakNodeMetadata(h,30);same(validate(s.document,h,true),validate(s.document,h,false),"Invalid iteration authoring: unknown feature type: bogus_084a","invalid state before a later structural failure");}
    {V h=rewritten(history,"30",invalid);breakNodeMetadata(h,5);same(validate(s.document,h,true),validate(s.document,h,false),"History node identity/parent/before digest mismatch","structural failure before a later invalid state");}
    {V h=rewritten(history,"9",[](V& state){state.set("usage",V::makeObj());});same(validate(s.document,h,true),validate(s.document,h,false),"Invalid iteration authoring: ","forbidden usage key in a state");}
    {V h=history;breakNodeDigest(h,7);same(validate(s.document,h,true),validate(s.document,h,false),"History authoring delta digest mismatch","declared digest mismatch before the next node's parent failure");}
    {V h=history;breakNodeDigest(h,(size_t)field(history,"nodes").arr.size()-1);same(validate(s.document,h,true),validate(s.document,h,false),"History authoring delta digest mismatch","last node digest mismatch");}
    {V h=rewritten(history,"1",invalid);same(validate(s.document,h,true),validate(s.document,h,false),"unknown feature type: bogus_084a","invalid early state");}
    {ark::Document other=s.document.authoringCopy();other.setParam("p","999");same(validate(other,history,true),validate(other,history,false),"Current document does not match iteration head","head mismatch");}
}
void loadEquivalence(){
    auto s=journaled(40);const auto file=fs::temp_directory_path()/("ark-open-084a-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ark");
    struct Remove{fs::path p;~Remove(){std::error_code e;fs::remove(p,e);}} remove{file};
    check(ark::saveDocument(s.document,file.string().c_str()),"save journaled fixture");
    auto load=[&](bool parallel){Environment cpu("ARK_CPU_THREADS",parallel?"8":"1");std::string out,error;std::thread t([&]{ark::Document d;if(ark::loadDocument(file.string().c_str(),d,&error))out=ark::documentToJson(d);});t.join();check(!out.empty(),"load: "+error);return out;};
    const auto sequential=load(false),parallel=load(true);check(sequential==parallel,"parallel journal validation changed the loaded document or journal");
    check(sequential==ark::documentToJson(s.document),"loaded document differs from the saved session document");
    // Concurrent loads, each with its own bounded workers, agree exactly.
    std::vector<std::string> results(4);std::vector<std::thread> threads;
    for(size_t i=0;i<results.size();++i)threads.emplace_back([&,i]{ark::Document d;std::string error;if(ark::loadDocument(file.string().c_str(),d,&error))results[i]=ark::documentToJson(d);});
    for(auto& t:threads)t.join();for(const auto& r:results)check(r==sequential,"concurrent journal validation result differs");
}
#ifdef _WIN32
V box(double width){V model=V::makeObj();model.set("op",V::makeStr("box"));model.set("width",V::makeNum(width));model.set("depth",V::makeNum(4));model.set("height",V::makeNum(5));V request=V::makeObj();request.set("operation",V::makeStr("model_solid"));request.set("request",model);return request;}
std::string bytes(const fs::path& p){std::ifstream in(p,std::ios::binary);std::ostringstream out;out<<in.rdbuf();return out.str();}
// The documented producer identity, computed here from the files themselves.
std::string expectedProducer(const fs::path& worker){
    std::vector<fs::path> files{worker};for(const auto& entry:fs::directory_iterator(worker.parent_path()))if(entry.is_regular_file()){auto ext=entry.path().extension().wstring();std::transform(ext.begin(),ext.end(),ext.begin(),::towlower);if(ext==L".dll")files.push_back(entry.path());}
    std::sort(files.begin(),files.end());std::string identity="ark-native-result-v1\n";
    for(const auto& file:files){const auto name=file.filename().u8string();identity+=std::string(name.begin(),name.end())+":"+ark::iterationSha256(bytes(file))+"\n";}
    return ark::iterationSha256(identity);
}
ark::DocumentDerivedPayload encoded(const std::string& key,const V& result){const auto payload=result.dump();return {key,"ARK-NATIVE-CACHE1\n"+key+"\n"+ark::iterationSha256(payload)+"\n"+payload};}
V payloadOf(const ark::DocumentDerivedPayload& record){V result;check(arkjson::parse(record.bytes.substr(std::string("ARK-NATIVE-CACHE1\n").size()+130),result),"saved result parses");return result;}
// Staging decodes entries on several threads; its accept/reject outcome,
// request index and later restore behavior must match the one-thread path.
void stageEquivalence(){
    const auto cache=fs::temp_directory_path()/("ark-open-084a-stage-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(cache);
    struct Remove{fs::path p;~Remove(){std::error_code e;fs::remove_all(p,e);}} remove{cache};
    Environment directory("ARK_NATIVE_CACHE_DIRECTORY",cache.string()),enabled("ARK_NATIVE_RESULT_CACHE","1");
    ark::Document source;for(double width:{3.,4.,5.,6.,7.}){ark::Body body;body.nativeData=ark::nativeWorkerRequest(box(width));source.evalBodies.push_back(std::move(body));}
    auto records=ark::nativeDocumentResults(source);check(records.size()==5,"five portable saved results");
    auto mixed=records;
    {auto bad=records[0];bad.key[0]='X';mixed.push_back(bad);}                                   // malformed key
    {auto corrupt=records[1];corrupt.bytes.back()^=1;corrupt.key=std::string(63,'a')+"b";mixed.push_back(corrupt);} // digest mismatch
    mixed.push_back(records[2]);                                                                // duplicate key
    {V result=payloadOf(records[3]);V receipt=field(result,"native_cache_provenance");receipt.set("schema",V::makeNum(2));result.set("native_cache_provenance",receipt);mixed.push_back(encoded(std::string(63,'c')+"d",result));} // unknown receipt schema
    {V result=payloadOf(records[4]);erase(result,"native_cache_provenance");mixed.push_back(encoded(std::string(63,'e')+"f",result));} // legacy exact-key entry
    {V result=payloadOf(records[0]);mixed.push_back(encoded(std::string(63,'1')+"2",result));}  // ambiguous second binding of a request
    auto staged=[&](bool parallel){Environment cpu("ARK_CPU_THREADS",parallel?"8":"1");ark::Document d;const auto status=ark::stageNativeDocumentResults(d,mixed);return std::make_pair(status.dump(),d.pendingNativeGeometry);};
    const auto sequential=staged(false),parallel=staged(true);
    check(sequential.first==parallel.first,"parallel staging changed the saved geometry status: "+parallel.first+" vs "+sequential.first);
    const V status=json(sequential.first);
    check(field(status,"entries_staged").num==7&&field(status,"entries_discarded").num==4&&field(status,"legacy_exact_key_entries").num==1&&field(status,"ambiguous_request_entries").num==1&&field(status,"portable_request_entries").num==4,"staging counts: "+sequential.first);
    // The staged context restores the same requests in both cases.
    for(const auto* context:{&sequential.second,&parallel.second}){
        fs::remove_all(cache);fs::create_directories(cache);ark::NativeDocumentResultScope scope(*context);
        for(double width:{5.,6.,7.}){const double before=field(ark::nativeKernelInfo(),"native_document_restores").num;const auto r=ark::nativeWorkerRequest(box(width));check(std::abs(field(field(r,"report"),"volume_mm3").num-width*20)<1e-8,"restored volume");check(field(ark::nativeKernelInfo(),"native_document_restores").num==before+1,"saved entry restored through validation");}
    }
}
int producerChild(const fs::path& directory){
    const auto worker=directory/"ark-occt-worker.exe";const auto cache=directory.parent_path()/(directory.filename().wstring()+L"-cache");fs::create_directories(cache);
    _wputenv_s(L"ARK_OCCT_WORKER",worker.c_str());_wputenv_s(L"ARK_NATIVE_CACHE_DIRECTORY",cache.c_str());_wputenv_s(L"ARK_NATIVE_RESULT_CACHE",L"1");
    double width=3;auto producer=[&]{auto r=ark::nativeWorkerRequest(box(width+=1));check(std::abs(field(field(r,"report"),"volume_mm3").num-width*20)<1e-8,"native box volume");return field(field(r,"native_cache_provenance"),"producer_sha256").str;};
    const auto first=producer();check(first==expectedProducer(worker),"first producer identity differs from its documented file digest");
    check(producer()==first&&producer()==first,"repeated producer identity changed without a file change");
    const auto extra=directory/"zz-extra-084a.dll";{std::ofstream out(extra,std::ios::binary);out<<"not a real library 084a";}
    const auto added=producer();check(added!=first&&added==expectedProducer(worker),"an added DLL must change the producer identity");
    check(producer()==added,"repeated identity with the added DLL");
    const auto second=directory/"zz-second-084a.dll";{std::ofstream out(second,std::ios::binary);out<<"different bytes 084a";}
    {std::ofstream out(directory/"zz-empty-084a.dll",std::ios::binary);}
    const auto both=producer();check(both!=added&&both!=first&&both==expectedProducer(worker),"added DLLs, including an empty one, are measured");check(producer()==both,"repeated identity with the added DLLs");
    // The reuse relies on this process's pins: once measured, a producer file
    // cannot be written, renamed, replaced or deleted while this process runs.
    for(const auto& pinned:{extra,directory/"ark-occt-worker.exe"}){
        HANDLE w=CreateFileW(pinned.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);const bool blocked=w==INVALID_HANDLE_VALUE;if(!blocked)CloseHandle(w);check(blocked,"a pinned producer file must not be writable");
        check(!MoveFileExW(pinned.c_str(),(directory/L"moved-084a.dll").c_str(),0),"a pinned producer file must not be renamable");
        check(!MoveFileExW(second.c_str(),pinned.c_str(),MOVEFILE_REPLACE_EXISTING)||!fs::exists(second),"a pinned producer file must not be replaced");
        std::error_code removed;fs::remove(pinned,removed);check(removed&&fs::exists(pinned),"a pinned producer file must not be deletable");
    }
    check(producer()==both,"identity after rejected replacement attempts");
    // Replacing the directory itself must not reuse digests of the old one.
    const auto moved=directory.parent_path()/(directory.filename().wstring()+L"-moved");
    if(MoveFileExW(directory.c_str(),moved.c_str(),0)){
        fs::create_directories(directory);for(const auto& entry:fs::directory_iterator(moved))fs::copy_file(entry.path(),directory/entry.path().filename());{std::ofstream out(directory/"zz-replaced-084a.dll",std::ios::binary);out<<"replacement directory 084a";}
        const auto replaced=producer();check(replaced==expectedProducer(worker)&&replaced!=both,"a replaced producer directory must be measured again");std::cout<<"producer directory rename was permitted; replacement measured\n";
    }else std::cout<<"producer directory rename blocked by pinned files (error "<<GetLastError()<<")\n";
    std::cout<<"producer checks passed: "<<checks<<"\n";return 0;
}
void producerIdentity(const fs::path& builtWorker,const char* self){
    const auto root=fs::temp_directory_path()/("ark-open-084a-producer-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto directory=root/"bin";fs::create_directories(directory);
    fs::copy_file(builtWorker,directory/"ark-occt-worker.exe");
    for(const auto& entry:fs::directory_iterator(builtWorker.parent_path())){auto ext=entry.path().extension().wstring();std::transform(ext.begin(),ext.end(),ext.begin(),::towlower);if(entry.is_regular_file()&&ext==L".dll")fs::copy_file(entry.path(),directory/entry.path().filename());}
    // A child process owns the pins, so this process can remove the copies.
    std::wstring command=L"\""+fs::path(self).wstring()+L"\" --producer-child \""+directory.wstring()+L"\"";STARTUPINFOW startup{};startup.cb=sizeof startup;PROCESS_INFORMATION info{};
    check(CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&info)!=0,"start producer child");WaitForSingleObject(info.hProcess,INFINITE);DWORD code=1;GetExitCodeProcess(info.hProcess,&code);CloseHandle(info.hThread);CloseHandle(info.hProcess);
    for(int attempt=0;attempt<50;++attempt){std::error_code error;fs::remove_all(root,error);if(!fs::exists(root))break;std::this_thread::sleep_for(std::chrono::milliseconds(100));}
    check(code==0,"producer identity child failed");
}
#endif
}
int main(int argc,char** argv){
    try{
#ifdef _WIN32
        if(argc==3&&std::string(argv[1])=="--producer-child")return producerChild(fs::u8path(argv[2]));
#endif
        journalEquivalence();loadEquivalence();
#ifdef _WIN32
        if(argc>=2){stageEquivalence();producerIdentity(fs::u8path(argv[1]),argv[0]);}
#endif
        std::cout<<"open-performance-084a tests passed: "<<checks<<" checks\n";return 0;
    }catch(const std::exception& error){std::cerr<<"open-performance-084a test failed: "<<error.what()<<"\n";return 1;}
}
