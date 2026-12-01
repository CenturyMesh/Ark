// 084A rebuild benchmark: synthetic public fixtures only (no user drawings or
// sessions). Builds a document through the real doc_apply tool path, then
// times representative edits and records evaluation/reuse counters, CPU time
// (host plus native worker children) and an identity digest of every result.
#include "ark/agent.hpp"
#include "ark/evaluation_scheduler_070a.hpp"
#include "ark/iteration_history.hpp"
#include "ark/native_backend.hpp"
#include "ark/serialize.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace {
using namespace ark;using V=arkjson::Value;namespace fs=std::filesystem;
double now(){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();}
V json(const std::string& text){V value;if(!arkjson::parse(text,value))throw std::runtime_error("Invalid benchmark JSON: "+text.substr(0,200));return value;}
std::string num(double value){std::ostringstream s;s.precision(10);s<<value;return s.str();}

#ifdef _WIN32
double fileTimeMs(const FILETIME& t){ULARGE_INTEGER v;v.LowPart=t.dwLowDateTime;v.HighPart=t.dwHighDateTime;return double(v.QuadPart)/1e4;}
double processCpuMs(HANDLE process){FILETIME c,e,k,u;if(!GetProcessTimes(process,&c,&e,&k,&u))return 0;return fileTimeMs(k)+fileTimeMs(u);}
// Host CPU plus every live direct child (resident OCCT workers). Children that
// exit inside a measured interval would be undercounted; resident workers stay
// alive across these short edits.
struct CpuSample {double host=0,children=0;size_t childCount=0;};
CpuSample cpuSample(){
    CpuSample sample;sample.host=processCpuMs(GetCurrentProcess());
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snapshot==INVALID_HANDLE_VALUE)return sample;
    PROCESSENTRY32W entry{};entry.dwSize=sizeof entry;const DWORD self=GetCurrentProcessId();
    if(Process32FirstW(snapshot,&entry))do{if(entry.th32ParentProcessID!=self)continue;HANDLE child=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);if(!child)continue;sample.children+=processCpuMs(child);++sample.childCount;CloseHandle(child);}while(Process32NextW(snapshot,&entry));
    CloseHandle(snapshot);return sample;
}
// Children may be created during an interval; their full CPU then belongs to it.
std::map<DWORD,double> childTimes(){
    std::map<DWORD,double> times;HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snapshot==INVALID_HANDLE_VALUE)return times;
    PROCESSENTRY32W entry{};entry.dwSize=sizeof entry;const DWORD self=GetCurrentProcessId();
    if(Process32FirstW(snapshot,&entry))do{if(entry.th32ParentProcessID!=self)continue;HANDLE child=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);if(!child)continue;times[entry.th32ProcessID]=processCpuMs(child);CloseHandle(child);}while(Process32NextW(snapshot,&entry));
    CloseHandle(snapshot);return times;
}
void setEnv(const char* key,const std::string& value){_putenv_s(key,value.c_str());}
#else
std::map<int,double> childTimes(){return {};}
double processCpuMs(int){return 0;}
void setEnv(const char* key,const std::string& value){setenv(key,value.c_str(),1);}
#endif

// ---------------------------------------------------------------- fixture
struct Fixture {std::string name;int parts=0;};
V fixtureCommands(int parts){
    V commands=V::makeArr();auto add=[&](const std::string& text){commands.arr.push_back(json(text));};
    for(const auto& [name,expr]:std::vector<std::pair<std::string,std::string>>{{"t","3"},{"plate_d","24"},{"boss_r","5"},{"boss_h","8"},{"pin_r","1.2"},{"rib_h","2"},{"leaf_h","2"},{"fillet_r","0.6"},{"gap","40"}})
        add(R"({"op":"param.set","name":")"+name+R"(","expr":")"+expr+"\"}");
    for(int i=0;i<parts;++i)add(R"({"op":"param.set","name":"w_)"+std::to_string(i)+R"(","expr":")"+num(30+i%5)+"\"}");
    const int leafPart=parts/2;
    for(int i=0;i<parts;++i){
        const std::string s=std::to_string(i),w="w_"+s;
        add(R"({"op":"sketch.set","name":"Plate_)"+s+R"(","sketch":{"plane":"XY","entities":[{"kind":"line","name":"a","dof":[0,0,")"+w+R"(",0]},{"kind":"line","name":"b","dof":[")"+w+R"(",0,")"+w+R"(","plate_d"]},{"kind":"line","name":"c","dof":[")"+w+R"(","plate_d",0,"plate_d"]},{"kind":"line","name":"d","dof":[0,"plate_d",0,0]}]}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Base_)"+s+R"(","native":{"op":"extrude"},"p":{"sketch":"Plate_)"+s+R"(","depth":"t"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Rib_)"+s+R"(","native":{"op":"extrude"},"p":{"sketch":"Plate_)"+s+R"(","depth":")"+(i==leafPart?"leaf_h":"rib_h")+R"(","start_offset":"t+boss_h+2"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Boss_)"+s+R"(","native":{"op":"cylinder"},"p":{"radius":"boss_r","height":"boss_h"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"BossPlaced_)"+s+R"(","native":{"op":"transform"},"inputs":["Boss_)"+s+R"("],"p":{"tx":")"+w+R"(/2","ty":"plate_d/2","tz":"t"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Body_)"+s+R"(","native":{"op":"union"},"inputs":["Base_)"+s+R"(","BossPlaced_)"+s+R"("]})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Pin_)"+s+R"(","native":{"op":"cylinder"},"p":{"radius":"pin_r","height":"3*t"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"PinPlaced_)"+s+R"(","native":{"op":"transform"},"inputs":["Pin_)"+s+R"("],"p":{"tx":"4","ty":"4","tz":"-t"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"PinRow_)"+s+R"(","native":{"op":"linear_pattern"},"inputs":["PinPlaced_)"+s+R"("],"p":{"count":3,"dx":"()"+w+R"(-8)/2"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Drilled_)"+s+R"(","native":{"op":"cut"},"inputs":["Body_)"+s+R"(","PinRow_)"+s+R"("]})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Spoke_)"+s+R"(","native":{"op":"box"},"p":{"width":"boss_r+6","depth":2,"height":2}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"SpokePlaced_)"+s+R"(","native":{"op":"transform"},"inputs":["Spoke_)"+s+R"("],"p":{"tx":")"+w+R"(/2","ty":"plate_d/2-1","tz":"t"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Spokes_)"+s+R"(","native":{"op":"circular_pattern"},"inputs":["SpokePlaced_)"+s+R"("],"p":{"count":6,"step":60,"ox":")"+w+R"(/2","oy":"plate_d/2"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Final_)"+s+R"(","native":{"op":"union"},"inputs":["Drilled_)"+s+R"(","Spokes_)"+s+R"("]})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Rounded_)"+s+R"(","native":{"op":"fillet","selection":"all"},"inputs":["Boss_)"+s+R"("],"p":{"radius":"fillet_r"}})");
    }
    for(int i=0;i<parts;++i){const std::string s=std::to_string(i);add(R"({"op":"assembly.add","name":"Part_)"+s+R"(","feature":"Final_)"+s+"\""+(i==0?R"(,"fixed":true)":"")+R"(,"p":{"tx":")"+num(45.0*i)+"\"}}");}
    for(int i=1;i<parts;++i)add(R"({"op":"mate.add","a":"Part_)"+std::to_string(i-1)+R"(","b":"Part_)"+std::to_string(i)+R"(","type":"distance","reference_a":"origin","reference_b":"origin","value":"gap+)"+std::to_string(i%3)+"\"}");
    return commands;
}

// ---------------------------------------------------------------- identity
std::string sha(const std::string& bytes){return iterationSha256(bytes);}
template<class T>std::string bufferSha(const std::vector<T>& values){return sha(std::string(reinterpret_cast<const char*>(values.data()),values.size()*sizeof(T)));}
// Producer identity (worker/DLL bytes) legitimately differs when a candidate
// rebuilds the worker; it is reported separately from geometry identity.
V identity(const AgentSession& session,const V& applied){
    const auto& d=session.document;V out=V::makeObj(),bodies=V::makeArr(),results=V::makeArr();std::string geometry,producers;
    for(const auto& body:d.evalBodies){
        V row=V::makeObj();row.set("id",V::makeNum((double)body.id));
        const auto metadata=body.nativeData.metadata();
        if(const auto* brep=body.nativeData.find("brep_base64"))row.set("brep_sha256",V::makeStr(sha(brep->str)));
        if(const auto* topology=body.nativeData.find("topology"))row.set("topology_sha256",V::makeStr(sha(topology->dump())));
        if(const auto* report=body.nativeData.find("report"))row.set("report_sha256",V::makeStr(sha(report->dump())));
        V stable=metadata;stable.obj.erase(std::remove_if(stable.obj.begin(),stable.obj.end(),[](const auto& f){return f.first=="native_cache_key"||f.first=="native_cache_provenance"||f.first=="native_snapshot_source_producer_sha256";}),stable.obj.end());
        row.set("native_metadata_sha256",V::makeStr(sha(stable.dump())));
        for(const char* key:{"native_cache_key","native_cache_provenance"})if(const auto* p=body.nativeData.find(key))producers+=p->dump();
        if(body.baked)row.set("mesh_sha256",V::makeStr(sha(bufferSha(body.baked->pos)+bufferSha(body.baked->idx)+bufferSha(body.baked->nrm))));
        geometry+=row.dump();bodies.arr.push_back(std::move(row));
    }
    std::string resultText;for(const auto& r:d.lastResults)resultText+=std::to_string(r.id)+(r.ok?":ok:":":failed:")+r.error+";";
    V diagnostics=d.evaluationDiagnostics;diagnostics.obj.erase(std::remove_if(diagnostics.obj.begin(),diagnostics.obj.end(),[](const auto& f){return f.first=="payload_admission";}),diagnostics.obj.end());
    // Timing and scheduling counters (worker allowance, concurrency, scheduling
    // edges) describe how the work ran, not its result; they are recorded apart.
    V stableApply=applied,scheduling=V::makeObj();for(const char* key:{"recompute_ms","apply_ms","elapsed_ms","timing","timings","duration_ms","exact_job","feature_workers","native_threads_per_worker","parallel_features","peak_parallel_features","dependency_edges"}){if(const auto* p=stableApply.find(key))scheduling.set(key,*p);stableApply.obj.erase(std::remove_if(stableApply.obj.begin(),stableApply.obj.end(),[&](const auto& f){return f.first==key;}),stableApply.obj.end());}
    out.set("scheduling",scheduling);
    std::string fingerprints;for(const auto& feature:d.features){auto found=d.evaluationCache.find(feature.id);if(found==d.evaluationCache.end())continue;const auto& p=found->second.fingerprints;fingerprints+=std::to_string(feature.id)+":"+std::to_string(found->second.generation)+":"+p.definition+p.context+p.parameters+p.dependencies+p.tessellation+";";}
    out.set("revision",V::makeNum((double)session.revision));
    out.set("authoring_sha256",V::makeStr(sha(documentToJson(d))));
    out.set("geometry_sha256",V::makeStr(sha(geometry)));
    out.set("results_sha256",V::makeStr(sha(resultText)));
    out.set("diagnostics_sha256",V::makeStr(sha(diagnostics.dump())));
    out.set("apply_result_sha256",V::makeStr(sha(stableApply.dump())));
    out.set("fingerprints_sha256",V::makeStr(sha(fingerprints)));
    out.set("producer_identity_sha256",V::makeStr(sha(producers)));
    out.set("body_count",V::makeNum((double)d.evalBodies.size()));
    out.set("all_ok",V::makeBool(std::all_of(d.lastResults.begin(),d.lastResults.end(),[](const FeatureResult& r){return r.ok;})));
    std::string combined;for(const char* key:{"revision","authoring_sha256","geometry_sha256","results_sha256","diagnostics_sha256","apply_result_sha256","fingerprints_sha256"})combined+=out.find(key)->dump();
    out.set("identity_sha256",V::makeStr(sha(combined)));
    return out;
}

// ---------------------------------------------------------------- timing
struct Observed {double first=-1,last=-1;size_t started=0,completed=0,reusedEvents=0;};
V timedApply(AgentSession& session,V commands,V* applied=nullptr){
    Observed observed;auto previous=setEvaluationObserver([&](u64,const std::string&,size_t,size_t,bool done,bool reused){const double t=now();if(observed.first<0)observed.first=t;observed.last=t;if(done)++observed.completed;else ++observed.started;if(reused&&!done)++observed.reusedEvents;});
    V args=V::makeObj();args.set("commands",std::move(commands));args.set("expected_revision",V::makeNum((double)session.revision));
    const auto beforeChildren=childTimes();
#ifdef _WIN32
    const double hostBefore=processCpuMs(GetCurrentProcess());
#else
    const double hostBefore=0;
#endif
    const double start=now();const auto response=session.call("doc_apply",args);const double end=now();
#ifdef _WIN32
    const double hostAfter=processCpuMs(GetCurrentProcess());
#else
    const double hostAfter=0;
#endif
    const auto afterChildren=childTimes();setEvaluationObserver(previous);
    if(response.find("isError")->b)throw std::runtime_error("doc_apply rejected: "+response.dump().substr(0,2000));
    const auto& data=*response.find("structuredContent");if(applied)*applied=data;
    double children=0;for(const auto& [pid,ms]:afterChildren){auto before=beforeChildren.find(pid);children+=ms-(before==beforeChildren.end()?0:before->second);}
    const auto& d=session.document;V row=V::makeObj();
    row.set("apply_ms",V::makeNum(end-start));row.set("recompute_ms",V::makeNum(d.recomputeMs));
    row.set("pre_first_feature_ms",V::makeNum(observed.first<0?-1:observed.first-start));
    row.set("feature_loop_ms",V::makeNum(observed.first<0?0:observed.last-observed.first));
    row.set("post_last_feature_ms",V::makeNum(observed.last<0?-1:end-observed.last));
    row.set("features_evaluated",V::makeNum((double)d.recomputeEvaluated));row.set("features_reused",V::makeNum((double)d.recomputeReused));
    row.set("features_total",V::makeNum((double)d.features.size()));
    row.set("feature_workers",V::makeNum(d.featureWorkers));row.set("native_threads_per_worker",V::makeNum(d.nativeThreadsPerWorker));
    row.set("parallel_features",V::makeNum((double)d.parallelFeatures));row.set("peak_parallel_features",V::makeNum((double)d.peakParallelFeatures));
    row.set("host_cpu_ms",V::makeNum(hostAfter-hostBefore));row.set("worker_cpu_ms",V::makeNum(children));row.set("worker_processes",V::makeNum((double)afterChildren.size()));
    row.set("busy_cores",V::makeNum(end>start?(hostAfter-hostBefore+children)/(end-start):0));
    double featureMs=0;for(const auto& r:d.lastResults)featureMs+=r.ms;row.set("sum_feature_ms",V::makeNum(featureMs));
    if(const auto* g=data.find("geometry_recomputed"))row.set("geometry_recomputed",*g);
    return row;
}

struct Edit {std::string name;std::function<V(int)> commands;};
std::vector<Edit> edits(int parts){
    const std::string last=std::to_string(parts-1);
    return {
        {"leaf",[](int k){return json(R"([{"op":"param.set","name":"leaf_h","expr":")"+num(2+0.001*(k+1))+"\"}]");}},
        {"early_part",[](int k){return json(R"([{"op":"param.set","name":"w_0","expr":")"+num(30+0.001*(k+1))+"\"}]");}},
        {"early_global",[](int k){return json(R"([{"op":"param.set","name":"t","expr":")"+num(3+0.001*(k+1))+"\"}]");}},
        {"appearance",[](int k){return json(R"([{"op":"feature.edit","id":"Final_0","appearance":{"opacity":)"+num(0.5+0.01*(k%40))+"}}]");}},
        {"assembly",[parts](int k){if(parts<2)return json(R"([{"op":"assembly.edit","id":"Part_0","p":{"tx":")"+num(0.001*(k+1))+"\"}}]");return json(R"([{"op":"mate.edit","id":1,"value":")"+num(40+0.001*(k+1))+"\"}]");}},
    };
}
V stats(const std::vector<double>& input){std::vector<double> v=input;std::sort(v.begin(),v.end());V s=V::makeObj();if(v.empty())return s;const double median=v.size()%2?v[v.size()/2]:(v[v.size()/2-1]+v[v.size()/2])/2;s.set("median",V::makeNum(median));s.set("min",V::makeNum(v.front()));s.set("max",V::makeNum(v.back()));s.set("n",V::makeNum((double)v.size()));return s;}
}

int main(int argc,char** argv){try{
    std::string fixture="small",out,only;int repeats=5,warmups=2,prefill=0,reopens=0;bool full=true;std::string cacheDir;
    for(int i=1;i<argc;++i){std::string a=argv[i];auto value=[&]{if(i+1>=argc)throw std::runtime_error("Missing value for "+a);return std::string(argv[++i]);};
        if(a=="--fixture")fixture=value();else if(a=="--repeats")repeats=std::stoi(value());else if(a=="--warmups")warmups=std::stoi(value());else if(a=="--out")out=value();else if(a=="--edits")only=value();else if(a=="--no-full")full=false;else if(a=="--cache-dir")cacheDir=value();else if(a=="--prefill-cache")prefill=std::stoi(value());else if(a=="--reopen")reopens=std::stoi(value());
        else if(a=="--help"){std::cout<<"ark-rebuild-084a-benchmark --fixture small|medium|large|N --repeats N --warmups N --out FILE --cache-dir DIR [--edits a,b] [--no-full] [--prefill-cache N] [--reopen N]\n";return 0;}else throw std::runtime_error("Unknown option "+a);}
    const int parts=fixture=="small"?2:fixture=="medium"?8:fixture=="large"?24:std::stoi(fixture);
    // A private, initially empty native disk cache: equal inputs across
    // baseline and candidate processes, and the user's cache is untouched.
    if(cacheDir.empty())throw std::runtime_error("--cache-dir is required (fresh private native cache)");
    std::error_code ec;fs::remove_all(fs::u8path(cacheDir),ec);fs::create_directories(fs::u8path(cacheDir));setEnv("ARK_NATIVE_CACHE_DIRECTORY",cacheDir);
    // Optional: emulate a long-used cache directory with N synthetic, oldest
    // entries (one byte each; they never authenticate, so they are never hits).
    if(prefill>0){const char* hex="0123456789abcdef";const auto old=fs::file_time_type::clock::now()-std::chrono::hours(24*365);
        for(int i=0;i<prefill;++i){std::string name;unsigned long long v=0x9e3779b97f4a7c15ull*(unsigned long long)(i+1);for(int k=0;k<64;++k){name+=hex[(v>>((k%16)*4))&15];if(k%16==15)v=v*6364136223846793005ull+1442695040888963407ull;}
            const auto path=fs::u8path(cacheDir)/(name+".arknative");{std::ofstream file(path,std::ios::binary);file<<"x";}fs::last_write_time(path,old+std::chrono::seconds(i),ec);}}
    disableProcessPowerThrottling();
    V report=V::makeObj();report.set("schema",V::makeStr("ark.rebuild-benchmark.084a.v1"));report.set("fixture",V::makeStr(fixture));report.set("parts",V::makeNum(parts));report.set("repeats",V::makeNum(repeats));report.set("warmups",V::makeNum(warmups));report.set("prefilled_cache_entries",V::makeNum(prefill));
    V env=V::makeObj();for(const char* key:{"ARK_CPU_THREADS","ARK_FEATURE_THREADS","ARK_NATIVE_THREADS","ARK_NATIVE_RESULT_CACHE","ARK_NATIVE_PROFILE_DIRECTORY"}){const char* v=std::getenv(key);env.set(key,V::makeStr(v?v:""));}report.set("environment",env);
    AgentSession session;session.suppressIterationHistory();session.suppressFailureCapture();
    // doc_apply accepts at most 128 commands; the ordered list is applied in
    // consecutive batches, each a normal revision-checked transaction.
    V applied,initial=V::makeObj();{const auto all=fixtureCommands(parts);double total=0;size_t batches=0;
        for(size_t begin=0;begin<all.arr.size();begin+=120){V batch=V::makeArr();for(size_t i=begin;i<std::min(all.arr.size(),begin+120);++i)batch.arr.push_back(all.arr[i]);auto row=timedApply(session,std::move(batch),&applied);total+=row.find("apply_ms")->num;++batches;initial=row;}
        initial.set("apply_ms",V::makeNum(total));initial.set("batches",V::makeNum((double)batches));}
    initial.set("identity",identity(session,applied));report.set("initial_build",initial);
    std::cerr<<"initial build "<<initial.find("apply_ms")->num<<" ms, features="<<session.document.features.size()<<"\n";
    V editRows=V::makeObj();
    for(const auto& edit:edits(parts)){
        if(!only.empty()&&(","+only+",").find(","+edit.name+",")==std::string::npos)continue;
        V samples=V::makeArr(),identities=V::makeArr();std::vector<double> apply,recompute,busy,host,worker;int k=0;
        for(int w=0;w<warmups;++w)timedApply(session,edit.commands(k++));
        for(int r=0;r<repeats;++r){auto row=timedApply(session,edit.commands(k++),&applied);row.set("identity",identity(session,applied));
            apply.push_back(row.find("apply_ms")->num);recompute.push_back(row.find("recompute_ms")->num);busy.push_back(row.find("busy_cores")->num);host.push_back(row.find("host_cpu_ms")->num);worker.push_back(row.find("worker_cpu_ms")->num);samples.arr.push_back(std::move(row));}
        V summary=V::makeObj();summary.set("apply_ms",stats(apply));summary.set("recompute_ms",stats(recompute));summary.set("busy_cores",stats(busy));summary.set("host_cpu_ms",stats(host));summary.set("worker_cpu_ms",stats(worker));
        const auto& lastRow=samples.arr.back();for(const char* key:{"features_evaluated","features_reused","features_total","feature_workers","native_threads_per_worker","peak_parallel_features"})summary.set(key,*lastRow.find(key));
        V entry=V::makeObj();entry.set("summary",summary);entry.set("samples",samples);editRows.set(edit.name,entry);
        std::cerr<<edit.name<<": apply median "<<summary.find("apply_ms")->find("median")->num<<" ms, recompute "<<summary.find("recompute_ms")->find("median")->num<<" ms, evaluated "<<lastRow.find("features_evaluated")->num<<"/"<<lastRow.find("features_total")->num<<", busy cores "<<summary.find("busy_cores")->find("median")->num<<"\n";
    }
    report.set("edits",editRows);
    if(full){
        // Full recompute: a fresh copy of the saved authoring with native
        // result reuse disabled, so every feature is constructed by OCCT.
        const auto source=documentToJson(session.document);V samples=V::makeArr();std::vector<double> times,busy;
        setEnv("ARK_NATIVE_RESULT_CACHE","0");
        for(int r=0;r<warmups/2+repeats;++r){
            Document fresh;std::string error;if(!documentFromJson(source,fresh,&error))throw std::runtime_error(error);
            const auto before=childTimes();const double hostBefore=
#ifdef _WIN32
                processCpuMs(GetCurrentProcess());
#else
                0;
#endif
            const double start=now();fresh.recompute();const double end=now();
            const double hostAfter=
#ifdef _WIN32
                processCpuMs(GetCurrentProcess());
#else
                0;
#endif
            const auto after=childTimes();double children=0;for(const auto& [pid,ms]:after){auto b=before.find(pid);children+=ms-(b==before.end()?0:b->second);}
            for(const auto& result:fresh.lastResults)if(!result.ok)throw std::runtime_error("Full recompute failed: "+result.error);
            if(r<warmups/2)continue;
            std::string geometry;for(const auto& body:fresh.evalBodies){geometry+=std::to_string(body.id)+":";if(const auto* brep=body.nativeData.find("brep_base64"))geometry+=sha(brep->str);if(const auto* topology=body.nativeData.find("topology"))geometry+=sha(topology->dump());geometry+=";";}
            V row=V::makeObj();row.set("recompute_ms",V::makeNum(end-start));row.set("features_evaluated",V::makeNum((double)fresh.recomputeEvaluated));row.set("feature_workers",V::makeNum(fresh.featureWorkers));row.set("native_threads_per_worker",V::makeNum(fresh.nativeThreadsPerWorker));row.set("peak_parallel_features",V::makeNum((double)fresh.peakParallelFeatures));
            row.set("host_cpu_ms",V::makeNum(hostAfter-hostBefore));row.set("worker_cpu_ms",V::makeNum(children));row.set("busy_cores",V::makeNum((hostAfter-hostBefore+children)/(end-start)));row.set("geometry_sha256",V::makeStr(sha(geometry)));
            double featureMs=0;for(const auto& res:fresh.lastResults)featureMs+=res.ms;row.set("sum_feature_ms",V::makeNum(featureMs));
            times.push_back(end-start);busy.push_back(row.find("busy_cores")->num);samples.arr.push_back(std::move(row));
        }
        setEnv("ARK_NATIVE_RESULT_CACHE","");
        V entry=V::makeObj(),summary=V::makeObj();summary.set("recompute_ms",stats(times));summary.set("busy_cores",stats(busy));const auto& lastRow=samples.arr.back();for(const char* key:{"features_evaluated","feature_workers","native_threads_per_worker","peak_parallel_features"})summary.set(key,*lastRow.find(key));
        entry.set("summary",summary);entry.set("samples",samples);report.set("full_recompute",entry);
        std::cerr<<"full: recompute median "<<summary.find("recompute_ms")->find("median")->num<<" ms, evaluated "<<lastRow.find("features_evaluated")->num<<", busy cores "<<summary.find("busy_cores")->find("median")->num<<"\n";
    }
    // Saved bytes: the same document saved through the normal container path.
    const auto savedPath=fs::u8path(cacheDir)/"saved-084a.ark";const auto savedU8=savedPath.u8string();const std::string savedText(savedU8.begin(),savedU8.end());
    {DocumentSaveReport saveReport;if(!saveDocument(session.document,savedText.c_str(),&saveReport))throw std::runtime_error("Benchmark save failed");std::ifstream file(savedPath,std::ios::binary);std::ostringstream bytes;bytes<<file.rdbuf();report.set("saved_sha256",V::makeStr(sha(bytes.str())));report.set("saved_bytes",V::makeNum((double)bytes.str().size()));}
    // Reopen: load the saved .ark (staged saved native results) into a fresh,
    // empty native cache and recompute; record every body's report and B-rep
    // digest so repeated reopenings can be compared for determinism.
    if(reopens>0){
        V rows=V::makeArr();std::map<u64,std::set<std::string>> reports,breps;double restoredTotal=0;
        for(int r=0;r<reopens;++r){
            const auto fresh=fs::u8path(cacheDir)/("reopen-cache-"+std::to_string(r));fs::remove_all(fresh,ec);fs::create_directories(fresh);const auto freshU8=fresh.u8string();setEnv("ARK_NATIVE_CACHE_DIRECTORY",std::string(freshU8.begin(),freshU8.end()));
            const auto restoresBefore=nativeKernelInfo().find("native_document_restores")->num;
            Document opened;std::string error;if(!loadDocument(savedText.c_str(),opened,&error))throw std::runtime_error("Reopen failed: "+error);
            const double start=now();opened.recompute();const double end=now();
            for(const auto& result:opened.lastResults)if(!result.ok)throw std::runtime_error("Reopen recompute failed: "+result.error);
            const auto restored=nativeKernelInfo().find("native_document_restores")->num-restoresBefore;restoredTotal+=restored;
            std::string all;for(const auto& body:opened.evalBodies){std::string reportDigest,brepDigest;if(const auto* p=body.nativeData.find("report"))reportDigest=sha(p->dump());if(const auto* p=body.nativeData.find("brep_base64"))brepDigest=sha(p->str);reports[body.id].insert(reportDigest);breps[body.id].insert(brepDigest);all+=reportDigest+brepDigest;}
            V row=V::makeObj();row.set("recompute_ms",V::makeNum(end-start));row.set("restored",V::makeNum(restored));row.set("bodies_sha256",V::makeStr(sha(all)));rows.arr.push_back(std::move(row));
            fs::remove_all(fresh,ec);
        }
        size_t reportVaried=0,brepVaried=0;for(const auto& [id,set]:reports)reportVaried+=set.size()>1;for(const auto& [id,set]:breps)brepVaried+=set.size()>1;
        V reopen=V::makeObj();reopen.set("repeats",V::makeNum(reopens));reopen.set("bodies",V::makeNum((double)reports.size()));reopen.set("bodies_with_varying_report",V::makeNum((double)reportVaried));reopen.set("bodies_with_varying_brep",V::makeNum((double)brepVaried));reopen.set("restored_total",V::makeNum(restoredTotal));reopen.set("samples",rows);report.set("reopen",reopen);
        std::cerr<<"reopen: "<<reopens<<" repeats, bodies with varying report "<<reportVaried<<"/"<<reports.size()<<", varying brep "<<brepVaried<<", restored "<<restoredTotal<<"\n";
        setEnv("ARK_NATIVE_CACHE_DIRECTORY",cacheDir);
    }
    report.set("kernel",nativeKernelInfo());
    if(!out.empty()){std::ofstream file(fs::u8path(out),std::ios::binary|std::ios::trunc);file<<report.dump();if(!file)throw std::runtime_error("Cannot write "+out);}
    fs::remove_all(fs::u8path(cacheDir),ec);
    return 0;
}catch(const std::exception& e){std::cerr<<"rebuild benchmark: "<<e.what()<<"\n";return 1;}}
