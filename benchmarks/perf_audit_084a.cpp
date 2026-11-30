// A.04 measurement-only harness for the 084A CPU/RAM/threading audit.
// Inputs are public repository examples or synthetic documents generated here;
// it never opens user drawings or sessions. It changes no product behaviour.
//
// Every run puts this process in a Windows job object, so native worker
// processes are accounted with the host. Per phase it reports wall time, host
// and job CPU time, average and sampled busy cores, per-thread host CPU, and
// process/worker memory. Results are local observations on one machine.
//
//   ark-perf-audit-084a-benchmark open <file.ark> <scratch-dir>
//   ark-perf-audit-084a-benchmark synthetic <wide|chain> <count> <scratch-dir> [edits]
//   ark-perf-audit-084a-benchmark transport <vertices>
//   ark-perf-audit-084a-benchmark simulate <scratch-dir>
#include "ark/agent.hpp"
#include "ark/mesh_analysis.hpp"
#include "ark/mesh_query.hpp"
#include "ark/native_backend.hpp"
#include "ark/serialize.hpp"
#include "ark/json.hpp"
#include "ark/rubber_dynamics.hpp"
#include "ark/rubber_patterns.hpp"
#include "ark/io.hpp"
#include "ark/sha256_074b.hpp"
#include <algorithm>
#include <functional>
#include <set>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

using namespace ark;
using V=arkjson::Value;
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;

namespace {
double ms(Clock::time_point a,Clock::time_point b){return std::chrono::duration<double,std::milli>(b-a).count();}
double fileTimeMs(const FILETIME& f){ULARGE_INTEGER v;v.LowPart=f.dwLowDateTime;v.HighPart=f.dwHighDateTime;return (double)v.QuadPart/1e4;}
double largeMs(LARGE_INTEGER v){return (double)v.QuadPart/1e4;}
void check(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}
V num(double v){return V::makeNum(v);}
V jparse(const char* text){V v;check(arkjson::parse(text,v),"fixture JSON");return v;}

// ---------------------------------------------------------------------------
// Job-wide accounting: host + every native worker process ever started.
HANDLE g_job=nullptr;
DWORD g_mainThread=0;
double jobCpuMs(){JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};if(!QueryInformationJobObject(g_job,JobObjectBasicAccountingInformation,&info,sizeof info,nullptr))return -1;return largeMs(info.TotalUserTime)+largeMs(info.TotalKernelTime);}
double hostCpuMs(){FILETIME c,e,k,u;GetProcessTimes(GetCurrentProcess(),&c,&e,&k,&u);return fileTimeMs(k)+fileTimeMs(u);}
// Whole-machine busy CPU (all processes), to label contamination by other work.
double systemBusyMs(){FILETIME idle,kernel,user;if(!GetSystemTimes(&idle,&kernel,&user))return -1;return fileTimeMs(kernel)+fileTimeMs(user)-fileTimeMs(idle);}
struct ThreadTimes {std::map<DWORD,double> cpu;};
ThreadTimes threadTimes(){
    ThreadTimes out;HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);if(snap==INVALID_HANDLE_VALUE)return out;
    THREADENTRY32 entry{};entry.dwSize=sizeof entry;const DWORD self=GetCurrentProcessId();
    if(Thread32First(snap,&entry))do{if(entry.th32OwnerProcessID!=self)continue;HANDLE t=OpenThread(THREAD_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ThreadID);if(!t)continue;FILETIME c,e,k,u;if(GetThreadTimes(t,&c,&e,&k,&u))out.cpu[entry.th32ThreadID]=fileTimeMs(k)+fileTimeMs(u);CloseHandle(t);}while(Thread32Next(snap,&entry));
    CloseHandle(snap);return out;
}
std::vector<DWORD> jobProcesses(){
    std::vector<unsigned char> buffer(sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST)+sizeof(ULONG_PTR)*1024);auto* list=reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*>(buffer.data());
    std::vector<DWORD> out;if(!QueryInformationJobObject(g_job,JobObjectBasicProcessIdList,list,(DWORD)buffer.size(),nullptr))return out;
    for(DWORD i=0;i<list->NumberOfProcessIdsInList;++i)out.push_back((DWORD)list->ProcessIdList[i]);return out;
}
V memoryReport(){
    V r=V::makeObj();PROCESS_MEMORY_COUNTERS_EX pm{};pm.cb=sizeof pm;
    if(GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&pm,sizeof pm)){
        r.set("host_private_mib",num(pm.PrivateUsage/1048576.0));r.set("host_working_set_mib",num(pm.WorkingSetSize/1048576.0));
        r.set("host_peak_working_set_mib",num(pm.PeakWorkingSetSize/1048576.0));r.set("host_peak_commit_mib",num(pm.PeakPagefileUsage/1048576.0));}
    double workersPrivate=0,workersPeakWs=0,workersWs=0;int workers=0;const DWORD self=GetCurrentProcessId();
    for(DWORD pid:jobProcesses()){if(pid==self)continue;HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);if(!p)continue;
        wchar_t name[MAX_PATH]{};DWORD size=MAX_PATH;bool worker=QueryFullProcessImageNameW(p,0,name,&size)&&std::wstring(name).find(L"ark-occt-worker")!=std::wstring::npos;
        PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof m;if(worker&&GetProcessMemoryInfo(p,(PROCESS_MEMORY_COUNTERS*)&m,sizeof m)){++workers;workersPrivate+=m.PrivateUsage/1048576.0;workersWs+=m.WorkingSetSize/1048576.0;workersPeakWs+=m.PeakWorkingSetSize/1048576.0;}CloseHandle(p);}
    r.set("live_native_workers",num(workers));r.set("workers_private_mib",num(workersPrivate));r.set("workers_working_set_mib",num(workersWs));r.set("workers_sum_peak_working_set_mib",num(workersPeakWs));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION ext{};if(QueryInformationJobObject(g_job,JobObjectExtendedLimitInformation,&ext,sizeof ext,nullptr))r.set("job_peak_commit_mib_cumulative",num(ext.PeakJobMemoryUsed/1048576.0));
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION acc{};if(QueryInformationJobObject(g_job,JobObjectBasicAccountingInformation,&acc,sizeof acc,nullptr))r.set("job_processes_started_cumulative",num(acc.TotalProcesses));
    return r;
}

// Sampled concurrency: busy cores between 50 ms samples of job CPU time.
struct Sample {double t,cpu;};
std::mutex g_sampleMutex;std::vector<Sample> g_samples;std::atomic<bool> g_stopSampler{false};
const Clock::time_point g_epoch=Clock::now();
double now(){return ms(g_epoch,Clock::now());}
void sampler(){while(!g_stopSampler){const double t=now(),c=jobCpuMs();{std::lock_guard<std::mutex> lock(g_sampleMutex);g_samples.push_back({t,c});}std::this_thread::sleep_for(std::chrono::milliseconds(50));}}

struct Phase {
    std::string name;double t0,job0,host0,system0;ThreadTimes threads0;
    explicit Phase(std::string n):name(std::move(n)),t0(now()),job0(jobCpuMs()),host0(hostCpuMs()),system0(systemBusyMs()),threads0(threadTimes()){}
    V finish(V extra=V::makeObj()){
        const double t1=now(),job1=jobCpuMs(),host1=hostCpuMs(),system1=systemBusyMs();auto threads1=threadTimes();const double wall=t1-t0;
        V r=extra.t==V::Obj?extra:V::makeObj();r.set("phase",V::makeStr(name));r.set("wall_ms",num(wall));
        // Absolute steady-clock nanoseconds, comparable with ARK_NATIVE_PROFILE_DIRECTORY request stamps.
        const double epochNs=(double)std::chrono::duration_cast<std::chrono::nanoseconds>(g_epoch.time_since_epoch()).count();r.set("t0_steady_ns",num(epochNs+t0*1e6));r.set("t1_steady_ns",num(epochNs+t1*1e6));r.set("job_cpu_ms",num(job1-job0));r.set("host_cpu_ms",num(host1-host0));r.set("worker_cpu_ms",num((job1-job0)-(host1-host0)));
        r.set("avg_busy_cores",num(wall>0?(job1-job0)/wall:0));
        r.set("other_processes_busy_cores",num(wall>0?((system1-system0)-(job1-job0))/wall:0));
        // Host threads: main thread versus others.
        double mainCpu=0,others=0;std::vector<double> perThread;for(const auto& [id,cpu]:threads1.cpu){double before=threads0.cpu.count(id)?threads0.cpu.at(id):0;double delta=cpu-before;if(delta<=0)continue;if(id==g_mainThread)mainCpu+=delta;else{others+=delta;perThread.push_back(delta);}}
        std::sort(perThread.rbegin(),perThread.rend());r.set("host_main_thread_cpu_ms",num(mainCpu));r.set("host_other_threads_cpu_ms",num(others));r.set("host_other_threads_active",num((double)perThread.size()));
        V top=V::makeArr();for(size_t i=0;i<perThread.size()&&i<4;++i)top.arr.push_back(num(perThread[i]));r.set("host_top_other_thread_cpu_ms",top);
        // Instantaneous concurrency histogram (job-wide, 50 ms buckets).
        std::vector<double> busy;{std::lock_guard<std::mutex> lock(g_sampleMutex);for(size_t i=1;i<g_samples.size();++i){const auto& a=g_samples[i-1];const auto& b=g_samples[i];if(a.t<t0||b.t>t1||b.t<=a.t)continue;busy.push_back((b.cpu-a.cpu)/(b.t-a.t));}}
        if(!busy.empty()){std::vector<double> sorted=busy;std::sort(sorted.begin(),sorted.end());r.set("sampled_intervals",num((double)busy.size()));r.set("busy_cores_p50",num(sorted[sorted.size()/2]));r.set("busy_cores_p90",num(sorted[(size_t)std::min(sorted.size()-1,(size_t)std::ceil(.9*sorted.size())-1)]));r.set("busy_cores_max",num(sorted.back()));
            double le1=0,le2=0,ge4=0,ge8=0;for(double b:busy){if(b<=1.25)++le1;if(b<=2.25)++le2;if(b>=3.75)++ge4;if(b>=7.5)++ge8;}const double n=(double)busy.size();
            r.set("fraction_intervals_at_most_1_core",num(le1/n));r.set("fraction_intervals_at_most_2_cores",num(le2/n));r.set("fraction_intervals_at_least_4_cores",num(ge4/n));r.set("fraction_intervals_at_least_8_cores",num(ge8/n));}
        r.set("memory",memoryReport());return r;
    }
};

// ---------------------------------------------------------------------------
// Representation census of an evaluated document (bytes held per form).
V census(const Document& doc){
    double payload=0,brep=0,meshPos=0,meshIdx=0,tris=0,verts=0;size_t bodies=0,packed=0;std::map<const void*,int> owners;
    for(const auto& b:doc.evalBodies){++bodies;if(owners[b.nativeData.ownerIdentity()]++)continue;payload+=b.nativeData.allocatedBytes();if(b.nativeData.packedMesh())++packed;
        if(const auto* s=b.nativeData.find("brep_base64");s&&s->t==V::Str)brep+=s->str.size();}
    double display=0;for(const auto& b:doc.evalBodies){auto m=b.tessellate(doc.tessOpt);verts+=m.vertCount();tris+=m.triCount();display+=(m.pos.size()+m.nrm.size())*4.0+m.idx.size()*4.0;meshPos+=m.pos.size()*4.0;meshIdx+=m.idx.size()*4.0;}
    // Approximate in-memory cost of each top-level metadata field as an arkjson tree
    // (sizeof(Value) per node plus string/vector capacities), over distinct owners.
    std::map<std::string,std::pair<double,double>> fields;std::map<const void*,int> seen;
    std::function<void(const V&,double&,double&)> walk=[&](const V& v,double& nodes,double& bytes){nodes+=1;bytes+=sizeof(V)+v.str.capacity()+(v.arr.capacity()-v.arr.size())*sizeof(V)+v.obj.capacity()*sizeof(std::pair<std::string,V>);for(const auto& a:v.arr)walk(a,nodes,bytes);for(const auto& [k,x]:v.obj){bytes+=k.capacity();walk(x,nodes,bytes);}};
    for(const auto& b:doc.evalBodies){if(seen[b.nativeData.ownerIdentity()]++)continue;const auto& meta=b.nativeData.metadata();if(meta.t!=V::Obj)continue;for(const auto& [k,x]:meta.obj){double n=0,bytes=0;walk(x,n,bytes);fields[k].first+=n;fields[k].second+=bytes;}}
    std::vector<std::pair<std::string,std::pair<double,double>>> ranked(fields.begin(),fields.end());std::sort(ranked.begin(),ranked.end(),[](const auto& a,const auto& b){return a.second.second>b.second.second;});
    V fieldRows=V::makeArr();for(size_t i=0;i<ranked.size()&&i<8;++i){V row=V::makeObj();row.set("field",V::makeStr(ranked[i].first));row.set("json_nodes",num(ranked[i].second.first));row.set("approx_tree_mib",num(ranked[i].second.second/1048576));fieldRows.arr.push_back(row);}
    V r=V::makeObj();r.set("metadata_fields_by_tree_bytes",fieldRows);r.set("features",num((double)doc.features.size()));r.set("eval_bodies",num((double)bodies));r.set("distinct_native_owners",num((double)owners.size()));r.set("packed_mesh_owners",num((double)packed));
    r.set("native_payload_allocated_mib",num(payload/1048576));r.set("brep_base64_mib",num(brep/1048576));r.set("display_mesh_f32_mib_if_tessellated",num(display/1048576));
    r.set("display_vertices",num(verts));r.set("display_triangles",num(tris));r.set("evaluation_cache_entries",num((double)doc.evaluationCache.size()));
    r.set("authoring_json_kib",num(documentToJson(doc).size()/1024.0));return r;
}
// Studio rebuildScene CPU stages per changed part (tessellate, audit, BVH),
// without OpenGL upload, picks or edge buffers: serial versus parallel bodies.
V scenePrep(const Document& doc,unsigned threads){
    const size_t n=doc.evalBodies.size();std::vector<double> tess(n),audit(n),bvh(n);std::atomic<size_t> next{0};
    auto work=[&]{for(;;){size_t i=next++;if(i>=n)return;auto a=Clock::now();Mesh m=doc.evalBodies[i].tessellate(doc.tessOpt);auto b=Clock::now();auto report=analyzeMesh(m);(void)report;auto c=Clock::now();MeshBVH tree(m);(void)tree.nodes();auto d=Clock::now();tess[i]=ms(a,b);audit[i]=ms(b,c);bvh[i]=ms(c,d);}};
    Phase phase(threads==1?"scene_prep_serial":"scene_prep_parallel");
    if(threads<=1)work();else{std::vector<std::thread> pool;for(unsigned t=0;t<threads;++t)pool.emplace_back(work);for(auto& t:pool)t.join();}
    double sumT=0,sumA=0,sumB=0,maxBody=0;for(size_t i=0;i<n;++i){sumT+=tess[i];sumA+=audit[i];sumB+=bvh[i];maxBody=std::max(maxBody,tess[i]+audit[i]+bvh[i]);}
    V extra=V::makeObj();extra.set("threads",num(threads));extra.set("bodies",num((double)n));extra.set("sum_tessellate_ms",num(sumT));extra.set("sum_mesh_audit_ms",num(sumA));extra.set("sum_bvh_ms",num(sumB));extra.set("largest_body_ms",num(maxBody));return phase.finish(extra);
}
V kernelSummary(){
    V k=nativeKernelInfo();V r=V::makeObj();for(const char* key:{"native_admission","native_worker_pool","resource_policy","native_threads"})if(const auto* v=k.find(key))r.set(key,*v);
    if(const auto* cache=k.find("native_memory_cache")){V c=V::makeObj();for(const char* key:{"hits","misses","entries","retained_bytes","capacity_bytes","evictions"})if(const auto* v=cache->find(key))c.set(key,*v);r.set("native_memory_cache",c);}
    return r;
}
V docCounters(const Document& d){V r=V::makeObj();r.set("recompute_ms",num(d.recomputeMs));r.set("evaluated",num((double)d.recomputeEvaluated));r.set("reused",num((double)d.recomputeReused));r.set("parallel_features",num((double)d.parallelFeatures));r.set("peak_parallel_features",num((double)d.peakParallelFeatures));r.set("feature_workers",num(d.featureWorkers));r.set("native_threads_per_worker",num(d.nativeThreadsPerWorker));return r;}

V snapshotPhase(AgentSession& session,int repeats){
    std::vector<double> samples;Phase phase("snapshot_software_x"+std::to_string(repeats));std::string error;
    for(int i=0;i<repeats;++i){V args=V::makeObj();args.set("inline_image",V::makeBool(true));auto a=Clock::now();auto r=session.call("snapshot",args);samples.push_back(ms(a,Clock::now()));if(r.find("isError")->b){error="snapshot tool error";if(const auto* sc=r.find("structuredContent"))if(const auto* e=sc->find("error"))error=e->asStr();break;}}
    std::sort(samples.begin(),samples.end());V extra=V::makeObj();extra.set("median_ms",num(samples[samples.size()/2]));extra.set("min_ms",num(samples.front()));extra.set("max_ms",num(samples.back()));if(!error.empty())extra.set("error",V::makeStr(error));
    V r=phase.finish(extra);
    // Bound for row-band parallel rasterization: renderSnapshot (no materials) on the
    // combined display mesh, one render alone versus 8 independent renders at once.
    Mesh all;for(const auto& b:session.document.evalBodies)all.append(b.tessellate(session.document.tessOpt));
    if(all.triCount()){SnapCam cam;cam.dist=all.computeBBox().diagonal()*2.4;std::vector<double> single;for(int i=0;i<5;++i){auto a=Clock::now();auto img=renderSnapshot(all,1024,640,cam);(void)img;single.push_back(ms(a,Clock::now()));}std::sort(single.begin(),single.end());
        auto a=Clock::now();std::vector<std::thread> pool;for(int t=0;t<8;++t)pool.emplace_back([&]{for(int i=0;i<2;++i){auto img=renderSnapshot(all,1024,640,cam);(void)img;}});for(auto& t:pool)t.join();const double wall=ms(a,Clock::now());
        V scale=V::makeObj();scale.set("triangles",num((double)all.triCount()));scale.set("single_render_median_ms",num(single[2]));scale.set("eight_threads_16_renders_wall_ms",num(wall));scale.set("throughput_scaling_vs_serial",num(16*single[2]/wall));r.set("raster_parallel_bound",scale);}
    return r;
}
// Display-buffer identity cost: platform SHA-256 over pos/idx/nrm (as Studio's
// uploadMesh does on every upload) for a mesh of N vertices.
int hashWorkload(size_t vertices){
    Mesh m;m.pos.resize(vertices*3);m.nrm.resize(vertices*3);m.idx.resize(vertices*6);for(size_t i=0;i<m.pos.size();++i){m.pos[i]=(f32)std::sin((double)i);m.nrm[i]=(f32)std::cos((double)i);}for(size_t i=0;i<m.idx.size();++i)m.idx[i]=(u32)(i%vertices);
    auto view=[](const auto& d){return std::string_view(reinterpret_cast<const char*>(d.data()),d.size()*sizeof(d[0]));};
    std::vector<double> sha,copy;for(int i=0;i<7;++i){std::string key;auto a=Clock::now();check(platformSha256Segments078B({"p",view(m.pos),view(m.idx),view(m.nrm)},key),"sha");sha.push_back(ms(a,Clock::now()));a=Clock::now();Mesh c=m;(void)c;copy.push_back(ms(a,Clock::now()));}
    std::sort(sha.begin(),sha.end());std::sort(copy.begin(),copy.end());const double mib=(m.pos.size()*4.0+m.nrm.size()*4.0+m.idx.size()*4.0)/1048576;
    V r=V::makeObj();r.set("schema",V::makeStr("ark.perf-audit-084a.hash.v1"));r.set("vertices",num((double)vertices));r.set("hashed_mib",num(mib));r.set("sha256_median_ms",num(sha[3]));r.set("sha256_mib_per_s",num(mib/(sha[3]/1000)));r.set("mesh_copy_median_ms",num(copy[3]));std::cout<<r.dump()<<std::endl;return 0;
}
V exportPhase(AgentSession& session,const fs::path& scratch){
    Phase phase("export_step_all_native_bodies");size_t exported=0,failed=0;double largest=0;
    std::vector<u64> ids;for(const auto& b:session.document.evalBodies)if(b.nativeData.find("brep_base64"))ids.push_back(b.id);
    std::sort(ids.begin(),ids.end());ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
    for(u64 id:ids){V args=V::makeObj();args.set("id",num((double)id));args.set("path",V::makeStr((scratch/("export-"+std::to_string(id)+".step")).string()));auto a=Clock::now();auto r=session.call("export_step",args);largest=std::max(largest,ms(a,Clock::now()));if(r.find("isError")->b)++failed;else ++exported;}
    V extra=V::makeObj();extra.set("bodies_exported",num((double)exported));extra.set("bodies_failed",num((double)failed));extra.set("largest_single_export_ms",num(largest));return phase.finish(extra);
}

int openWorkload(const fs::path& file,const fs::path& scratch){
    V phases=V::makeArr();Document doc;std::string error;
    {Phase p("load");check(loadDocument(file.string().c_str(),doc,&error),error);phases.arr.push_back(p.finish());}
    {Phase p("recompute_cold_cache");doc.recompute();size_t failed=0;for(const auto& r:doc.lastResults)if(!r.ok)++failed;V extra=docCounters(doc);extra.set("failed_features",num((double)failed));phases.arr.push_back(p.finish(extra));}
    V representation=census(doc);
    phases.arr.push_back(scenePrep(doc,1));
    phases.arr.push_back(scenePrep(doc,std::max(1u,std::min(16u,(unsigned)doc.evalBodies.size()))));
    {Phase p("reopen_warm_cache");Document again;check(loadDocument(file.string().c_str(),again,&error),error);again.recompute();phases.arr.push_back(p.finish(docCounters(again)));}
    {Phase p("recompute_same_document_cached");doc.recompute();phases.arr.push_back(p.finish(docCounters(doc)));}
    AgentSession session;session.suppressIterationHistory();session.suppressFailureCapture();session.document=std::move(doc);
    phases.arr.push_back(snapshotPhase(session,5));
    if(const char* e=std::getenv("ARK_AUDIT_EXPORT");e&&std::string(e)=="1")phases.arr.push_back(exportPhase(session,scratch));
    V report=V::makeObj();report.set("schema",V::makeStr("ark.perf-audit-084a.open.v1"));report.set("fixture",V::makeStr(file.filename().string()));report.set("representation",representation);report.set("phases",phases);report.set("kernel",kernelSummary());
    std::cout<<report.dump()<<std::endl;return 0;
}

// ---------------------------------------------------------------------------
// Synthetic native fixtures built through doc_apply, the agent/UI write path.
V wideCommands(int branches){
    V commands=jparse(R"([{"op":"param.set","name":"height","expr":"20"},{"op":"param.set","name":"BranchWidth","expr":"14"},{"op":"param.set","name":"Round","expr":"2"}])");
    for(int i=0;i<branches;++i){
        // Distinct depths keep every branch a distinct native request (no cache sharing between branches).
        auto box=jparse(R"({"op":"feature.add","type":"native_solid","native":{"op":"box"},"p":{"width":"BranchWidth","depth":12,"height":"height"}})");box.set("name",V::makeStr("Root "+std::to_string(i)));{V p=*box.find("p");p.set("depth",num(12+0.25*i));box.set("p",p);}commands.arr.push_back(box);
        auto fillet=jparse(R"({"op":"feature.add","type":"native_solid","native":{"op":"fillet","edges":["edge.x.ymin.zmin"]},"p":{"radius":"Round"}})");fillet.set("name",V::makeStr("Rounded "+std::to_string(i)));V in=V::makeArr();in.arr.push_back(num(i*3+1));fillet.set("inputs",in);commands.arr.push_back(fillet);
        auto hole=jparse(R"({"op":"feature.add","type":"native_solid","native":{"op":"hole","cutter":{"kind":"circle","radius":1.5,"depth":24,"frame":[1,0,0,0,0,1,0,0,0,0,1,0,7,6,-1,1]}}})");hole.set("name",V::makeStr("Drilled "+std::to_string(i)));in.arr[0]=num(i*3+2);hole.set("inputs",in);commands.arr.push_back(hole);
    }return commands;
}
// Same geometry as wideCommands, but history ordered by layer (all boxes, then all
// fillets, then all holes). Tests whether history order limits worker concurrency.
V layeredCommands(int branches){
    V commands=jparse(R"([{"op":"param.set","name":"height","expr":"20"},{"op":"param.set","name":"BranchWidth","expr":"14"},{"op":"param.set","name":"Round","expr":"2"}])");
    for(int i=0;i<branches;++i){auto box=jparse(R"({"op":"feature.add","type":"native_solid","native":{"op":"box"},"p":{"width":"BranchWidth","depth":12,"height":"height"}})");box.set("name",V::makeStr("Root "+std::to_string(i)));V p=*box.find("p");p.set("depth",num(12+0.25*i));box.set("p",p);commands.arr.push_back(box);}
    for(int i=0;i<branches;++i){auto fillet=jparse(R"({"op":"feature.add","type":"native_solid","native":{"op":"fillet","edges":["edge.x.ymin.zmin"]},"p":{"radius":"Round"}})");fillet.set("name",V::makeStr("Rounded "+std::to_string(i)));V in=V::makeArr();in.arr.push_back(num(i+1));fillet.set("inputs",in);commands.arr.push_back(fillet);}
    for(int i=0;i<branches;++i){auto hole=jparse(R"({"op":"feature.add","type":"native_solid","native":{"op":"hole","cutter":{"kind":"circle","radius":1.5,"depth":24,"frame":[1,0,0,0,0,1,0,0,0,0,1,0,7,6,-1,1]}}})");hole.set("name",V::makeStr("Drilled "+std::to_string(i)));V in=V::makeArr();in.arr.push_back(num(branches+i+1));hole.set("inputs",in);commands.arr.push_back(hole);}
    return commands;
}
V chainCommands(int holes){
    V commands=jparse(R"([{"op":"param.set","name":"HoleRadius","expr":"1.5"},{"op":"feature.add","type":"native_solid","name":"Plate","native":{"op":"box"},"p":{"width":240,"depth":240,"height":10}}])");
    const int columns=(int)std::ceil(std::sqrt((double)holes));
    for(int i=0;i<holes;++i){double x=10+(i%columns)*(220.0/std::max(1,columns-1)),y=10+(i/columns)*(220.0/std::max(1,columns-1));
        auto hole=jparse(R"({"op":"feature.add","type":"native_solid","native":{"op":"hole","cutter":{"kind":"circle","radius":1.5,"depth":14}},"p":{"radius":"HoleRadius"}})");hole.set("name",V::makeStr("Chain hole "+std::to_string(i)));
        V frame=jparse("[1,0,0,0,0,1,0,0,0,0,1,0,0,0,-2,1]");frame.arr[12]=num(x);frame.arr[13]=num(y);V native=*hole.find("native");V cutter=*native.find("cutter");cutter.set("frame",frame);cutter.set("radius",num(1.5));native.set("cutter",cutter);hole.set("native",native);
        V in=V::makeArr();in.arr.push_back(num(i+1));hole.set("inputs",in);commands.arr.push_back(hole);}
    return commands;
}
V apply(AgentSession& s,const V& commands,const std::string& phaseName){
    // doc_apply accepts at most 128 operations; larger fixtures apply in ordered chunks.
    Phase p(phaseName);V r;size_t chunks=0;
    for(size_t first=0;first<commands.arr.size();first+=120){V part=V::makeArr();for(size_t i=first;i<std::min(commands.arr.size(),first+120);++i)part.arr.push_back(commands.arr[i]);
        V args=V::makeObj();args.set("commands",part);args.set("expected_revision",num((double)s.revision));r=s.call("doc_apply",args);++chunks;if(r.find("isError")->b)break;}
    V extra=docCounters(s.document);extra.set("apply_calls",num((double)chunks));extra.set("is_error",V::makeBool(r.find("isError")->b));if(r.find("isError")->b){if(const auto* sc=r.find("structuredContent"))if(const auto* e=sc->find("error"))extra.set("error",*e);}return p.finish(extra);
}
int syntheticWorkload(const std::string& kind,int count,const fs::path& scratch,int edits){
    AgentSession s;s.suppressIterationHistory();s.suppressFailureCapture();V phases=V::makeArr();
    phases.arr.push_back(apply(s,kind=="wide"?wideCommands(count):kind=="layered"?layeredCommands(count):chainCommands(count),"build_cold_cache"));
    V representation=census(s.document);
    for(int e=0;e<edits;++e){V edit=V::makeArr();V cmd=V::makeObj();cmd.set("op",V::makeStr("param.set"));
        if(kind=="wide"||kind=="layered"){cmd.set("name",V::makeStr("BranchWidth"));cmd.set("expr",V::makeStr(std::to_string(15+e)));}else{cmd.set("name",V::makeStr("HoleRadius"));cmd.set("expr",V::makeStr(std::to_string(1.6+0.05*e)));}
        edit.arr.push_back(cmd);phases.arr.push_back(apply(s,edit,"edit_all_dirty_"+std::to_string(e)));}
    phases.arr.push_back(scenePrep(s.document,1));
    phases.arr.push_back(scenePrep(s.document,std::max(1u,std::min(16u,(unsigned)s.document.evalBodies.size()))));
    phases.arr.push_back(snapshotPhase(s,5));
    // Retain the synthetic document for the Studio viewport profiler (scratch only).
    {const auto saved=scratch/("synthetic-"+kind+"-"+std::to_string(count)+".ark");if(!fs::exists(saved))(void)saveDocument(s.document,saved.string().c_str());}
    V report=V::makeObj();report.set("schema",V::makeStr("ark.perf-audit-084a.synthetic.v1"));report.set("fixture",V::makeStr(kind+"-"+std::to_string(count)));report.set("representation",representation);report.set("phases",phases);report.set("kernel",kernelSummary());
    std::cout<<report.dump()<<std::endl;(void)scratch;return 0;
}

// ---------------------------------------------------------------------------
// Native-result transport cost for a display mesh of N vertices: the worker's
// per-number JSON tree, text encoding, host parse and packing, versus copying
// the same typed arrays. Values are synthetic but have production precision.
int transportWorkload(size_t vertices){
    const size_t triangles=vertices*2;V report=V::makeObj();report.set("schema",V::makeStr("ark.perf-audit-084a.transport.v1"));report.set("vertices",num((double)vertices));report.set("triangles",num((double)triangles));
    auto mem=[]{PROCESS_MEMORY_COUNTERS_EX pm{};pm.cb=sizeof pm;GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&pm,sizeof pm);return pm.PrivateUsage/1048576.0;};
    const double base=mem();
    std::vector<double> pos(vertices*3);std::vector<u32> idx(triangles*3);for(size_t i=0;i<pos.size();++i)pos[i]=std::round((std::sin((double)i*.37)*250.0+(double)(i%977)*.0137)*1e8)/1e8;for(size_t i=0;i<idx.size();++i)idx[i]=(u32)((i*2654435761ull)%vertices);
    const double typedMiB=(pos.size()*8.0+idx.size()*4.0)/1048576.0;report.set("typed_arrays_mib",num(typedMiB));
    auto t0=Clock::now();V mesh=V::makeObj();{V p=V::makeArr(),x=V::makeArr();p.arr.reserve(pos.size());x.arr.reserve(idx.size());for(double v:pos)p.arr.push_back(V::makeNum(v));for(u32 v:idx)x.arr.push_back(V::makeNum((double)v));mesh.set("pos",std::move(p));mesh.set("idx",std::move(x));}
    V result=V::makeObj();result.set("mesh",std::move(mesh));result.set("brep_base64",V::makeStr(std::string(4096,'A')));
    auto t1=Clock::now();const double treeMiB=mem()-base;std::string text=result.dump();auto t2=Clock::now();const double textMiB=text.size()/1048576.0;
    result=V{};const double afterFree=mem();V parsed;check(arkjson::parse(text,parsed),"parse");auto t3=Clock::now();const double parsedMiB=mem()-afterFree;
    NativePayload payload(std::move(parsed));auto t4=Clock::now();const double packedMiB=payload.allocatedBytes()/1048576.0;Mesh display=payload.displayMesh();auto t5=Clock::now();
    std::vector<double> copyPos(pos);std::vector<u32> copyIdx(idx);auto t6=Clock::now();
    report.set("worker_build_value_tree_ms",num(ms(t0,t1)));report.set("value_tree_private_mib",num(treeMiB));report.set("sizeof_json_value_bytes",num(sizeof(V)));
    report.set("worker_dump_ms",num(ms(t1,t2)));report.set("json_text_mib",num(textMiB));report.set("host_parse_ms",num(ms(t2,t3)));report.set("parsed_tree_private_mib",num(parsedMiB));
    report.set("host_pack_native_payload_ms",num(ms(t3,t4)));report.set("packed_payload_mib",num(packedMiB));report.set("display_mesh_ms",num(ms(t4,t5)));report.set("display_mesh_triangles",num((double)display.triCount()));
    report.set("typed_copy_ms",num(ms(t5,t6)));report.set("json_route_total_ms",num(ms(t0,t5)));
    PROCESS_MEMORY_COUNTERS_EX pm{};pm.cb=sizeof pm;GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&pm,sizeof pm);report.set("process_peak_commit_mib",num(pm.PeakPagefileUsage/1048576.0));report.set("baseline_private_mib",num(base));
    std::cout<<report.dump()<<std::endl;return 0;
}

// Fixed native IPC round trip: a trivial kernel_info request through the resident
// worker pool (request file, events, result file, parse), serial and concurrent.
int ipcWorkload(int count){
    V report=V::makeObj();report.set("schema",V::makeStr("ark.perf-audit-084a.ipc.v1"));V rows=V::makeArr();
    for(unsigned threads:{1u,4u,8u}){
        std::vector<double> samples(count*threads);std::atomic<int> next{0};
        auto run=[&]{for(;;){int i=next++;if(i>=(int)(count*threads))return;V request=V::makeObj();request.set("operation",V::makeStr("kernel_info"));auto a=Clock::now();(void)nativeWorkerRequest(request);samples[(size_t)i]=ms(a,Clock::now());}};
        {V warm=V::makeObj();warm.set("operation",V::makeStr("kernel_info"));for(int i=0;i<4;++i)(void)nativeWorkerRequest(warm);}
        Phase phase("kernel_info_roundtrip_threads_"+std::to_string(threads));std::vector<std::thread> pool;for(unsigned t=0;t<threads;++t)pool.emplace_back(run);for(auto& t:pool)t.join();
        std::sort(samples.begin(),samples.end());V extra=V::makeObj();extra.set("requests",num((double)samples.size()));extra.set("median_ms",num(samples[samples.size()/2]));extra.set("p90_ms",num(samples[(size_t)(samples.size()*.9)]));extra.set("min_ms",num(samples.front()));
        V r=phase.finish(extra);r.set("requests_per_second",num(samples.size()/(r.find("wall_ms")->num/1000)));rows.arr.push_back(r);}
    report.set("phases",rows);report.set("kernel",kernelSummary());std::cout<<report.dump()<<std::endl;return 0;
}
// Rubber XPBD network (059C construction) at growing node counts: CPU float64
// reference versus the default D3D11 backend, transfer-inclusive, warm device.
int rubberWorkload(){
    V rows=V::makeArr();
    for(auto [around,rows_]:std::vector<std::pair<unsigned,unsigned>>{{16,8},{64,16},{128,32}}){
        V recipe=V::makeObj();V surface=V::makeObj();surface.set("kind",V::makeStr("sphere"));surface.set("radius_mm",num(30));recipe.set("surface",surface);recipe.set("distribution",V::makeStr("grid"));recipe.set("around",num(around));recipe.set("rows",num(rows_));RubberPatternPlan plan(recipe);
        std::vector<Vec3> points,normals;std::vector<unsigned> triangles;const Vec3 translation{80,0,80};
        for(unsigned j=0;j<rows_;++j)for(unsigned i=0;i<around;++i){auto f=plan.frame(j*around+i);points.push_back((f.position_mm+translation)*.001);normals.push_back(f.normal);}
        auto triangle=[&](unsigned x,unsigned y,unsigned z){if((points[y]-points[x]).cross(points[z]-points[x]).dot(normals[x]+normals[y]+normals[z])<0)std::swap(y,z);triangles.insert(triangles.end(),{x,y,z});};
        for(unsigned j=0;j<rows_-1;++j)for(unsigned i=0;i<around;++i){const unsigned ni=(i+1)%around,nj=j+1;triangle(j*around+i,j*around+ni,nj*around+ni);triangle(j*around+i,nj*around+ni,nj*around+i);}
        std::vector<double> weights(points.size(),0);std::set<std::pair<unsigned,unsigned>> edges;auto edge=[&](unsigned x,unsigned y){if(x!=y)edges.insert(std::minmax(x,y));};
        for(size_t t=0;t<triangles.size();t+=3){unsigned x=triangles[t],y=triangles[t+1],z=triangles[t+2];double area=(points[y]-points[x]).cross(points[z]-points[x]).len()*.5;for(auto n:{x,y,z})weights[n]+=area/3;edge(x,y);edge(y,z);edge(z,x);}
        for(unsigned j=0;j<rows_;++j)for(unsigned i=0;i<around;++i){edge(j*around+i,j*around+(i+2)%around);if(j+1<rows_)edge(j*around+(i+1)%around,(j+1)*around+i);if(j+2<rows_)edge(j*around+i,(j+2)*around+i);}
        double area=0,totalLength=0;for(auto w:weights)area+=w;for(auto e:edges)totalLength+=(points[e.second]-points[e.first]).len();
        const double mass=0.0337,volume=mass/1100.,section=volume/totalLength;std::vector<RubberNode> nodes;for(size_t i=0;i<points.size();++i){RubberNode n;n.position=points[i];n.mass=mass*std::max(weights[i],1e-12)/area;nodes.push_back(n);}
        std::vector<RubberLink> links;for(auto e:edges){const double length=(points[e.second]-points[e.first]).len();links.push_back({e.first,e.second,length,length/(3e6*section)});}
        RubberDynamicsOptions o;o.duration=.2;o.step=1./240;o.outputFps=30;o.iterations=8;o.gravity={0,0,-9.80665};o.ground=true;o.friction=.7;o.damping=2;
        for(const char* backend:{"cpu","gpu"}){o.backend=backend;std::vector<double> samples;for(int run=0;run<6;++run){auto a=Clock::now();auto r=simulateRubber(nodes,links,o);(void)r;if(run>0)samples.push_back(ms(a,Clock::now()));}
            std::sort(samples.begin(),samples.end());V row=V::makeObj();row.set("nodes",num((double)nodes.size()));row.set("links",num((double)links.size()));row.set("backend",V::makeStr(backend));row.set("warm_median_ms",num(samples[samples.size()/2]));row.set("warm_min_ms",num(samples.front()));row.set("warm_max_ms",num(samples.back()));rows.arr.push_back(row);}
    }
    V report=V::makeObj();report.set("schema",V::makeStr("ark.perf-audit-084a.rubber.v1"));report.set("rows",rows);std::cout<<report.dump()<<std::endl;return 0;
}
// Simulation-class workloads available headless: collision and motion inspections.
int simulateWorkload(const fs::path& scratch){
    AgentSession s;s.suppressIterationHistory();s.suppressFailureCapture();V phases=V::makeArr();
    phases.arr.push_back(apply(s,wideCommands(24),"build_cold_cache"));
    {Phase p("collision_inspect_all");V args=V::makeObj();auto r=s.call("collision_inspect",args);V extra=V::makeObj();extra.set("is_error",V::makeBool(r.find("isError")->b));phases.arr.push_back(p.finish(extra));}
    V report=V::makeObj();report.set("schema",V::makeStr("ark.perf-audit-084a.simulate.v1"));report.set("phases",phases);std::cout<<report.dump()<<std::endl;(void)scratch;return 0;
}
}

int main(int argc,char** argv){try{
    g_mainThread=GetCurrentThreadId();disableProcessPowerThrottling();
    g_job=CreateJobObjectW(nullptr,nullptr);check(g_job&&AssignProcessToJobObject(g_job,GetCurrentProcess()),"Cannot assign the harness to its accounting job");
    std::thread samplerThread(sampler);struct StopSampler{std::thread& t;~StopSampler(){g_stopSampler=true;t.join();}} stop{samplerThread};
    if(argc==4&&std::string(argv[1])=="open")return openWorkload(fs::path(argv[2]),fs::path(argv[3]));
    if((argc==5||argc==6)&&std::string(argv[1])=="synthetic")return syntheticWorkload(argv[2],std::stoi(argv[3]),fs::path(argv[4]),argc==6?std::stoi(argv[5]):5);
    if(argc==3&&std::string(argv[1])=="transport")return transportWorkload((size_t)std::stoull(argv[2]));
    if(argc==3&&std::string(argv[1])=="simulate")return simulateWorkload(fs::path(argv[2]));
    if(argc==3&&std::string(argv[1])=="ipc")return ipcWorkload(std::stoi(argv[2]));
    if(argc==2&&std::string(argv[1])=="rubber")return rubberWorkload();
    if(argc==3&&std::string(argv[1])=="hash")return hashWorkload((size_t)std::stoull(argv[2]));
    if(argc==2&&std::string(argv[1])=="compute"){AgentSession s;V r=V::makeObj();r.set("compute_info",s.call("compute_info",V::makeObj()));for(double n:{262144.0,1048576.0,4000000.0}){V a=V::makeObj();a.set("vertices",num(n));r.set("compute_benchmark_"+std::to_string((long long)n),s.call("compute_benchmark",a));}std::cout<<r.dump()<<std::endl;return 0;}
    std::cerr<<"Usage: open FILE SCRATCH | synthetic wide|chain COUNT SCRATCH [EDITS] | transport VERTICES | simulate SCRATCH\n";return 2;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
