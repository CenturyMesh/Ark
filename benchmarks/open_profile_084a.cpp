// 084A: document-open profile and fixture generator (A.04 evidence harness).
// Uses only public APIs, so the same source measures a baseline and a candidate.
//   ark-open-profile-084a fixtures OUT_DIR EXAMPLES_DIR [small|medium|large]...
//   ark-open-profile-084a open FILE [--reopen] [--no-display] [--no-identity]
// "open" runs AgentSession doc_load (the Studio and MCP entry point), then the
// CPU part of Studio's display preparation (tessellate, mesh analysis, BVH).
// GPU upload, window creation and presentation are not included.
#include "ark/agent.hpp"
#include "ark/assembly.hpp"
#include "ark/document_container.hpp"
#include "ark/history_authoring.hpp"
#include "ark/iteration_history.hpp"
#include "ark/mesh_analysis.hpp"
#include "ark/mesh_query.hpp"
#include "ark/native_backend.hpp"
#include "ark/open_profile_084a.hpp"
#include "ark/serialize.hpp"
#include "ark/version.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#endif
namespace {
using V=arkjson::Value;namespace fs=std::filesystem;using Clock=std::chrono::steady_clock;
double since(Clock::time_point start){return std::chrono::duration<double,std::milli>(Clock::now()-start).count();}
void check(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}
std::string utf8(const fs::path& p){auto s=p.u8string();return {reinterpret_cast<const char*>(s.data()),s.size()};}
fs::path path(const char* s){return fs::path(reinterpret_cast<const char8_t*>(s));}
std::string sha(const std::string& bytes){return ark::iterationSha256(bytes);}
std::string fileSha(const fs::path& p){std::ifstream in(p,std::ios::binary);std::ostringstream out;out<<in.rdbuf();return sha(out.str());}
struct Sink final:ark::OpenPhaseSink084A {
    std::mutex mutex;std::vector<std::string> order;std::map<std::string,std::pair<double,size_t>> rows;
    void phase(const char* name,double ms) noexcept override{try{std::lock_guard<std::mutex> lock(mutex);auto [it,inserted]=rows.try_emplace(name,0.,0);if(inserted)order.push_back(name);it->second.first+=ms;++it->second.second;}catch(...){}}
    V json(){std::lock_guard<std::mutex> lock(mutex);V out=V::makeArr();for(const auto& name:order){V row=V::makeObj();row.set("phase",V::makeStr(name));row.set("ms",V::makeNum(rows[name].first));row.set("calls",V::makeNum((double)rows[name].second));out.arr.push_back(std::move(row));}return out;}
};
V actor(){V a=V::makeObj();a.set("kind",V::makeStr("human"));a.set("id",V::makeStr("studio"));return a;}
V call(ark::AgentSession& s,const std::string& tool,V args){if(!args.find("actor"))args.set("actor",actor());auto r=s.call(tool,args);if(r.find("isError")->b)throw std::runtime_error(tool+": "+r.find("structuredContent")->dump().substr(0,2000));return *r.find("structuredContent");}
V parse(const std::string& text){V v;check(arkjson::parse(text,v),"Invalid JSON literal");return v;}
V apply(ark::AgentSession& s,const V& commands,bool* failed=nullptr){V args=V::makeObj();args.set("commands",commands);args.set("expected_revision",V::makeNum((double)s.revision));args.set("actor",actor());auto r=s.call("doc_apply",args);if(r.find("isError")->b){if(failed){*failed=true;return {};}throw std::runtime_error("doc_apply: "+r.find("structuredContent")->dump().substr(0,2000));}if(failed)*failed=false;return *r.find("structuredContent");}
std::string number(double v){char b[64];std::snprintf(b,sizeof b,"%.6g",v);return b;}
// Alternating edits of literal-valued parameters; an edit that the model
// rejects drops that parameter. Every accepted edit is one journal node.
size_t parameterEdits(ark::AgentSession& s,size_t count,const std::vector<std::string>& preferred={}){
    struct P{std::string name;double original;bool changed=false;};std::vector<P> params;
    auto literal=[](const std::string& e,double& v){char* end=nullptr;v=std::strtod(e.c_str(),&end);return end&&*end==0&&!e.empty()&&std::isfinite(v)&&v!=0;};
    for(const auto& p:s.document.params){double v=0;if(literal(p.expr,v)&&(preferred.empty()||std::find(preferred.begin(),preferred.end(),p.name)!=preferred.end()))params.push_back({p.name,v});}
    size_t done=0,attempts=0,failures=0;size_t cursor=0;
    while(done<count&&!params.empty()){
        auto& p=params[cursor%params.size()];const double target=p.changed?p.original:p.original*1.01;
        V commands=V::makeArr(),c=V::makeObj();c.set("op",V::makeStr("param.set"));c.set("name",V::makeStr(p.name));c.set("expr",V::makeStr(number(target)));commands.arr.push_back(c);
        bool failed=false;++attempts;apply(s,commands,&failed);
        if(failed){++failures;params.erase(params.begin()+(long)(cursor%params.size()));continue;}
        p.changed=!p.changed;++done;++cursor;if(done%25==0)std::cerr<<"  edits "<<done<<"/"<<count<<std::endl;
    }
    std::cerr<<"  parameter edits accepted="<<done<<" attempts="<<attempts<<" rejected="<<failures<<std::endl;return done;
}
V syntheticPart(int i){
    const std::string n=std::to_string(i);const int columns=8;
    std::ostringstream c;c<<"["
      <<R"({"op":"param.set","name":"w)"<<n<<R"(","expr":")"<<(40+i%7)<<R"("},)"
      <<R"({"op":"param.set","name":"r)"<<n<<R"(","expr":")"<<(4+i%3)<<R"("},)"
      <<R"({"op":"feature.add","type":"native_solid","name":"Plate )"<<n<<R"(","native":{"op":"box"},"p":{"width":"w)"<<n<<R"(","depth":"30","height":"6"}},)"
      <<R"({"op":"feature.add","type":"native_solid","name":"Plate fillet )"<<n<<R"(","inputs":["Plate )"<<n<<R"("],"native":{"op":"fillet","selection":"all"},"p":{"radius":"1"}},)"
      <<R"({"op":"feature.add","type":"native_solid","name":"Boss source )"<<n<<R"(","native":{"op":"cylinder"},"p":{"radius":"r)"<<n<<R"(","height":"14"}},)"
      <<R"({"op":"feature.add","type":"native_solid","name":"Boss )"<<n<<R"(","inputs":["Boss source )"<<n<<R"("],"native":{"op":"transform"},"p":{"tx":"w)"<<n<<R"(/2","ty":"15","tz":"2"}},)"
      <<R"({"op":"feature.add","type":"native_solid","name":"Part )"<<n<<R"(","inputs":["Plate fillet )"<<n<<R"(","Boss )"<<n<<R"("],"native":{"op":"union"}},)"
      <<R"({"op":"assembly.add","name":"Occurrence )"<<n<<R"(","feature":"Part )"<<n<<R"(","fixed":true,"p":{"tx":")"<<(i%columns)*60<<R"(","ty":")"<<(i/columns)*45<<R"(","tz":"0"}})"
      <<"]";
    return parse(c.str());
}
void save(ark::AgentSession& s,const fs::path& file){V args=V::makeObj();args.set("path",V::makeStr(utf8(file)));auto r=call(s,"doc_save",args);std::cerr<<"  saved "<<utf8(file)<<" "<<r.dump().substr(0,600)<<std::endl;}
int fixtures(const fs::path& out,const fs::path& examples,const std::set<std::string>& which){
    fs::create_directories(out);V report=V::makeObj();
    auto finish=[&](const std::string& name,ark::AgentSession& s,const std::string& recipe){
        const auto file=out/(name+".ark");check(!fs::exists(file),"Refusing to replace an existing fixture "+utf8(file));save(s,file);
        V row=V::makeObj();row.set("recipe",V::makeStr(recipe));row.set("file_sha256",V::makeStr(fileSha(file)));row.set("file_bytes",V::makeNum((double)fs::file_size(file)));
        row.set("features",V::makeNum((double)s.document.features.size()));row.set("assembly_nodes",V::makeNum((double)s.document.assembly.size()));
        row.set("history_nodes",V::makeNum((double)(s.document.iterationHistory.find("nodes")?s.document.iterationHistory.find("nodes")->arr.size():0)));
        row.set("authoring_sha256",V::makeStr(sha(ark::documentToJson(s.document))));report.set(name,row);
    };
    if(which.count("small")){std::cerr<<"small"<<std::endl;ark::AgentSession s;V a=V::makeObj();a.set("path",V::makeStr(utf8(examples/"drone-hull.ark")));call(s,"doc_load",a);parameterEdits(s,30);finish("small",s,"examples/drone-hull.ark + 30 alternating parameter edits");}
    if(which.count("medium")){std::cerr<<"medium"<<std::endl;ark::AgentSession s;V a=V::makeObj();a.set("path",V::makeStr(utf8(examples/"kioks.ark")));call(s,"doc_load",a);parameterEdits(s,150);finish("medium",s,"examples/kioks.ark + 150 alternating parameter edits");}
    if(which.count("large")){std::cerr<<"large"<<std::endl;ark::AgentSession s;const int parts=40;for(int i=0;i<parts;++i){apply(s,syntheticPart(i));if((i+1)%5==0)std::cerr<<"  parts "<<i+1<<"/"<<parts<<std::endl;}
        std::vector<std::string> names;for(int i=0;i<parts;++i)names.push_back("w"+std::to_string(i));parameterEdits(s,360,names);
        finish("large",s,"40 synthetic native parts (box, fillet, cylinder, transform, union; one node each) + 360 alternating width edits");}
    std::cout<<report.dump()<<std::endl;return 0;
}
#ifdef _WIN32
V memory(){
    V m=V::makeObj();PROCESS_MEMORY_COUNTERS_EX c{};c.cb=sizeof c;
    if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c),sizeof c)){m.set("host_peak_working_set_bytes",V::makeNum((double)c.PeakWorkingSetSize));m.set("host_peak_private_bytes",V::makeNum((double)c.PeakPagefileUsage));m.set("host_working_set_bytes",V::makeNum((double)c.WorkingSetSize));}
    // Resident native workers are child processes of this host.
    double peak=0,sum=0;size_t children=0;const DWORD self=GetCurrentProcessId();HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap!=INVALID_HANDLE_VALUE){PROCESSENTRY32W e{};e.dwSize=sizeof e;if(Process32FirstW(snap,&e))do{if(e.th32ParentProcessID!=self)continue;HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,e.th32ProcessID);if(!p)continue;PROCESS_MEMORY_COUNTERS w{};w.cb=sizeof w;if(GetProcessMemoryInfo(p,&w,sizeof w)){peak=std::max(peak,(double)w.PeakWorkingSetSize);sum+=(double)w.PeakWorkingSetSize;++children;}CloseHandle(p);}while(Process32NextW(snap,&e));CloseHandle(snap);}
    m.set("worker_processes",V::makeNum((double)children));m.set("worker_max_peak_working_set_bytes",V::makeNum(peak));m.set("worker_sum_peak_working_set_bytes",V::makeNum(sum));return m;
}
#else
V memory(){return V::makeObj();}
#endif
std::string meshDigest(const ark::Mesh& m){std::string bytes;bytes.append(reinterpret_cast<const char*>(m.pos.data()),m.pos.size()*sizeof(float));bytes.append(reinterpret_cast<const char*>(m.idx.data()),m.idx.size()*sizeof(uint32_t));bytes.append(reinterpret_cast<const char*>(m.nrm.data()),m.nrm.size()*sizeof(float));return sha(bytes);}
// Studio rebuildScene CPU work for every visible placed definition, once each.
V display(const ark::Document& d,V* meshes){
    const auto start=Clock::now();std::vector<ark::AssemblyPlacement> placements;std::string error;
    if(d.assembly.empty()){const auto consumed=ark::consumedFeatureInputs(d);for(const auto& b:d.evalBodies)if(!consumed.count(b.id))placements.push_back({0,b.id,"Body",ark::Mat4{},true});}
    else check(ark::resolveAssembly(d,placements,error),"resolveAssembly: "+error);
    std::unordered_map<ark::u64,const ark::Body*> bodies;for(const auto& b:d.evalBodies)bodies.emplace(b.id,&b);
    std::set<ark::u64> done;size_t triangles=0,parts=0;double tess=0,analysis=0,bvh=0;
    for(const auto& p:placements){if(!p.visible||!done.insert(p.feature).second)continue;auto found=bodies.find(p.feature);if(found==bodies.end())continue;
        auto t=Clock::now();ark::Mesh mesh=found->second->tessellate(d.tessOpt);tess+=since(t);t=Clock::now();auto report=ark::analyzeMesh(mesh);analysis+=since(t);t=Clock::now();ark::MeshBVH tree(mesh);bvh+=since(t);(void)report;
        triangles+=mesh.triCount();++parts;if(meshes){V row=V::makeObj();row.set("id",V::makeNum((double)p.feature));row.set("mesh_sha256",V::makeStr(meshDigest(mesh)));row.set("triangles",V::makeNum((double)mesh.triCount()));meshes->arr.push_back(std::move(row));}}
    V out=V::makeObj();out.set("total_ms",V::makeNum(since(start)));out.set("tessellate_ms",V::makeNum(tess));out.set("analyze_ms",V::makeNum(analysis));out.set("bvh_ms",V::makeNum(bvh));out.set("parts",V::makeNum((double)parts));out.set("triangles",V::makeNum((double)triangles));return out;
}
V identity(ark::AgentSession& s,const fs::path& scratch){
    const auto& d=s.document;V out=V::makeObj();
    out.set("revision",V::makeNum((double)s.revision));out.set("authoring_sha256",V::makeStr(sha(ark::documentToJson(d))));out.set("iteration_authoring_sha256",V::makeStr(sha(ark::iterationAuthoring(d).dump())));
    if(const auto* head=d.iterationHistory.find("head_id"))out.set("history_head_id",*head);
    out.set("history_nodes",V::makeNum((double)(d.iterationHistory.find("nodes")?d.iterationHistory.find("nodes")->arr.size():0)));
    out.set("derived_geometry_status",d.derivedGeometryStatus);
    V results=V::makeArr();for(const auto& r:d.lastResults){V row=V::makeObj();row.set("id",V::makeNum((double)r.id));row.set("ok",V::makeBool(r.ok));if(!r.ok)row.set("error",V::makeStr(r.error));results.arr.push_back(std::move(row));}out.set("results",results);
    V bodies=V::makeArr();std::string all;
    for(const auto& b:d.evalBodies){V row=V::makeObj();row.set("id",V::makeNum((double)b.id));
        if(const auto* brep=b.nativeData.find("brep_base64"))row.set("brep_sha256",V::makeStr(sha(brep->str)));
        if(const auto* topology=b.nativeData.find("topology"))row.set("topology_sha256",V::makeStr(sha(topology->dump())));
        if(const auto* key=b.nativeData.find("native_cache_key"))row.set("native_cache_key",*key);
        if(const auto* report=b.nativeData.find("report"))row.set("report_sha256",V::makeStr(sha(report->dump())));
        all+=row.dump();bodies.arr.push_back(std::move(row));}
    out.set("bodies_sha256",V::makeStr(sha(all)));out.set("bodies",bodies);
    // Saved bytes: authoring export and the derived geometry the next save would write.
    fs::create_directories(scratch);const auto exported=scratch/"identity.arkjson";std::error_code ec;fs::remove(exported,ec);check(ark::saveDocument(d,utf8(exported).c_str()),"arkjson export failed");out.set("export_arkjson_sha256",V::makeStr(fileSha(exported)));fs::remove(exported,ec);
    std::string derived;for(const auto& record:ark::nativeDocumentResults(d))derived+=record.key+":"+sha(record.bytes)+"\n";out.set("derived_payloads_sha256",V::makeStr(sha(derived)));
    const auto container=scratch/"identity.ark";fs::remove(container,ec);check(ark::saveDocument(d,utf8(container).c_str()),"container save failed");
    {ark::Document reopened;std::string error;check(ark::loadDocument(utf8(container).c_str(),reopened,&error),"saved container reopen: "+error);out.set("saved_container_authoring_sha256",V::makeStr(sha(ark::documentToJson(reopened))));}
    fs::remove(container,ec);return out;
}
ark::u64 dumpReport=0;
int open(const fs::path& file,bool reopen,bool withDisplay,bool withIdentity){
    ark::disableProcessPowerThrottling();
    const auto fixtureBefore=fileSha(file);
    Sink sink;V report=V::makeObj();report.set("schema",V::makeStr("ark.open-profile.084a.v1"));report.set("version",V::makeStr(ARK_APP_VERSION));report.set("iteration_code",V::makeStr(ARK_ITERATION_CODE));report.set("fixture",V::makeStr(utf8(file.filename())));report.set("fixture_sha256",V::makeStr(fixtureBefore));
    ark::AgentSession session;V args=V::makeObj();args.set("path",V::makeStr(utf8(file)));args.set("actor",actor());
    V opens=V::makeArr();
    for(int round=0;round<(reopen?2:1);++round){
        Sink local;ark::openPhaseSink084A.store(&local);const auto start=Clock::now();auto response=session.call("doc_load",args);const double docLoad=since(start);ark::openPhaseSink084A.store(nullptr);
        check(!response.find("isError")->b,"doc_load failed: "+response.find("structuredContent")->dump().substr(0,2000));
        V row=V::makeObj();row.set("round",V::makeNum(round));row.set("doc_load_ms",V::makeNum(docLoad));row.set("phases",local.json());
        {const auto& info=*response.find("structuredContent");V scheduler=V::makeObj();for(const char* key:{"feature_workers","native_threads_per_worker","parallel_features","peak_parallel_features","dependency_edges"})if(const auto* v=info.find(key))scheduler.set(key,*v);row.set("scheduler",scheduler);}
        row.set("recompute_ms",V::makeNum(session.document.recomputeMs));row.set("features_evaluated",V::makeNum((double)session.document.recomputeEvaluated));row.set("features_reused",V::makeNum((double)session.document.recomputeReused));
        if(withDisplay){row.set("display",display(session.document,nullptr));row.set("open_to_display_ready_ms",V::makeNum(since(start)));}
        if(dumpReport)for(const auto& b:session.document.evalBodies)if(b.id==dumpReport)if(const auto* r=b.nativeData.find("report"))std::cerr<<"report round="<<round<<" id="<<b.id<<" "<<r->dump()<<std::endl;
        opens.arr.push_back(std::move(row));
    }
    report.set("opens",opens);
    report.set("memory",memory());
    {V kernel=ark::nativeKernelInfo();V k=V::makeObj();for(const char* key:{"total_worker_requests","total_worker_process_starts","native_result_cache_hits","native_result_cache_misses","native_document_restores","native_document_rejections","native_document_rejection_reasons"})if(const auto* v=kernel.find(key))k.set(key,*v);report.set("native_counters",k);}
    if(withIdentity){V meshes=V::makeArr();(void)display(session.document,&meshes);std::string all;for(const auto& m:meshes.arr)all+=m.dump();report.set("display_meshes_sha256",V::makeStr(sha(all)));
        const auto scratch=fs::temp_directory_path()/("ark-open-084a-"+std::to_string(GetCurrentProcessId()));report.set("identity",identity(session,scratch));std::error_code ec;fs::remove_all(scratch,ec);}
    report.set("fixture_unchanged",V::makeBool(fileSha(file)==fixtureBefore));
    std::cout<<report.dump()<<std::endl;return 0;
}
}
int main(int argc,char** argv){try{
    if(argc>=4&&std::string(argv[1])=="fixtures"){std::set<std::string> which;for(int i=4;i<argc;++i)which.insert(argv[i]);if(which.empty())which={"small","medium","large"};return fixtures(path(argv[2]),path(argv[3]),which);}
    if(argc>=3&&std::string(argv[1])=="open"){bool reopen=false,withDisplay=true,withIdentity=true;for(int i=3;i<argc;++i){std::string a=argv[i];if(a=="--reopen")reopen=true;else if(a=="--no-display")withDisplay=false;else if(a=="--no-identity")withIdentity=false;else if(a=="--dump-report"&&i+1<argc)dumpReport=std::stoull(argv[++i]);else throw std::runtime_error("Unknown option "+a);}return open(path(argv[2]),reopen,withDisplay,withIdentity);}
    std::cerr<<"Usage: ark-open-profile-084a fixtures OUT_DIR EXAMPLES_DIR [small|medium|large]... | open FILE [--reopen] [--no-display] [--no-identity]\n";return 2;
}catch(const std::exception& e){std::cerr<<"error: "<<e.what()<<std::endl;return 1;}}
