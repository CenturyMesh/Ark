#include "ark/agent.hpp"
#include "ark/native_backend.hpp"
#include "ark/serialize.hpp"
#include <chrono>
#include <map>
#include <mutex>
#include <thread>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
using namespace ark;
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
struct Setting {
    const char* name;std::string previous;
    Setting(const char* key,const char* value):name(key),previous(std::getenv(key)?std::getenv(key):""){set(value);}
    void set(const char* value){
#ifdef _WIN32
        _putenv_s(name,value);
#else
        if(*value)setenv(name,value,1);else unsetenv(name);
#endif
    }
    ~Setting(){set(previous.c_str());}
};
Document fixture(){
    Document d;Feature base;base.type=FeatureType::Box;base.p={{"dx","2"},{"dy","3"},{"dz","4"}};d.addFeature(base);
    for(int i=0;i<12;++i){Feature owner;owner.type=FeatureType::Transform;owner.inputs={1};owner.p={{"tx",std::to_string(i)}};d.addFeature(owner);Feature independent=base;independent.p["dx"]=std::to_string(i+3);d.addFeature(independent);}
    return d;
}
void healthy(const Document& d){check(d.evalBodies.size()==d.features.size(),"Every feature must retain its ordered output");for(const auto& r:d.lastResults)check(r.ok,r.error.c_str());}
#ifdef ARK_CONTRACTS_NATIVE_TESTS
void nativePoolCancellation(){
    Setting cpu("ARK_CPU_THREADS","2"),workers("ARK_FEATURE_THREADS","2"),native("ARK_NATIVE_THREADS","1"),cache("ARK_NATIVE_RESULT_CACHE","0");
    Document document;for(int i=0;i<4;++i){Feature feature;feature.type=FeatureType::NativeSolid;feature.name="Cancellation probe "+std::to_string(i);feature.nativeSpec=arkjson::Value::makeObj();feature.nativeSpec.set("op",arkjson::Value::makeStr("box"));feature.p={{"width",std::to_string(11+i)},{"depth","17"},{"height","23"}};document.addFeature(feature);}
    // Named resources that are not proven static require the owner context
    // regardless of completion timing in the independent box frontier. Exercise
    // both legitimate dispatch paths. Since 084A a saved-sketch extrusion whose
    // datum chain has no support may run on the pool, so this profile lies on a
    // supported (offset_plane) datum, which keeps the ordered owner barrier.
    DatumPlane datum;datum.name="Cancellation owner datum";check(arkjson::parse(R"({"kind":"offset_plane","plane":"XY","offset":0})",datum.support),"datum support JSON");document.planes.push_back(std::move(datum));
    NamedSketch sketch;sketch.name="Cancellation owner profile";std::string sketchError;check(sketchFromJson(R"({"plane":"Cancellation owner datum","entities":[{"kind":"circle","name":"rim","dof":[0,0,4]}]})",sketch.sk,&sketchError),sketchError.c_str());document.sketches.push_back(std::move(sketch));
    Feature extrusion;extrusion.type=FeatureType::NativeSolid;extrusion.name="Cancellation owner extrusion";extrusion.nativeSpec=arkjson::Value::makeObj();extrusion.nativeSpec.set("op",arkjson::Value::makeStr("extrude"));extrusion.p={{"sketch","Cancellation owner profile"},{"depth","5"}};document.addFeature(extrusion);
    const auto owner=std::this_thread::get_id();std::mutex mutex;std::map<std::thread::id,unsigned> polls;std::map<std::thread::id,std::pair<unsigned,unsigned>> phases;bool wrongLimit=false;unsigned dispatchedCancellations=0,ownerCancellations=0,workerCancellations=0;
    const auto original=documentToJson(document);check(!nativeRequestExecuting(),"native execution phase leaked into the owner before dispatch");
    const auto before=nativeKernelInfo().find("total_worker_process_starts")->num;const auto started=std::chrono::steady_clock::now();
    {
        NativeRequestControlScope control([&]{
            std::lock_guard lock(mutex);const auto thread=std::this_thread::get_id();
            auto& phase=phases[thread];if(nativeRequestExecuting())++phase.second;else ++phase.first;
            wrongLimit|=nativeRequestLimitMs()!=120000;
            ++polls[thread];
            // Shared admission adds a variable number of pre-dispatch polls.
            // Cancel only after a real resident event/process dispatch, never
            // infer execution from poll counts or newly-created processes.
            if(nativeRequestExecuting()){++dispatchedCancellations;if(thread==owner)++ownerCancellations;else ++workerCancellations;return true;}return false;
        },120000);
        document.recompute();
    }
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    const auto after=nativeKernelInfo().find("total_worker_process_starts")->num;
    std::cerr<<"cancellation diagnostic: dispatched_cancellations="<<dispatchedCancellations<<" owner_cancellations="<<ownerCancellations<<" worker_cancellations="<<workerCancellations<<" features="<<document.features.size()<<" parallel_features="<<document.parallelFeatures<<" process_starts_delta="<<after-before<<" wrong_limit="<<wrongLimit<<'\n';
    for(const auto& [thread,phase]:phases)std::cerr<<"  thread="<<thread<<" owner="<<(thread==owner)<<" queued_or_cache_polls="<<phase.first<<" executing_polls="<<phase.second<<'\n';
    for(const auto& result:document.lastResults)std::cerr<<"  feature="<<result.id<<" ok="<<result.ok<<" error="<<result.error<<'\n';
    check(document.parallelFeatures>0&&workerCancellations>0&&ownerCancellations>0&&!wrongLimit,"native owner and pool tasks inherit executing cancellation and allowance");
    check(dispatchedCancellations==document.features.size(),"cancellation must reach every real isolated native dispatch, including reused processes");
    check(documentToJson(document)==original&&!nativeRequestExecuting(),"cancelled evaluation changed authored source or leaked its execution phase");
    check(elapsed<5000,"pooled native cancellation must not wait for its 120-second watchdog");
    for(const auto& result:document.lastResults)check(!result.ok&&result.error.find("NATIVE_CANCELLED")!=std::string::npos,"each cancelled native job remains an explicit failure");
    check(nativeRequestLimitMs()==30000,"owner request allowance restored after scope");
    const auto savedPolls=polls;document.recompute();healthy(document);
    check(polls==savedPolls&&document.parallelFeatures>0,"retry on reused pool threads has no stale cancellation policy");
    AgentSession session;session.document=document.authoringCopy();session.document.recompute();healthy(session.document);const auto source=documentToJson(session.document);const auto revision=session.revision;
    arkjson::Value args=arkjson::Value::makeObj(),commands=arkjson::Value::makeArr();for(int i=0;i<4;++i){auto edit=arkjson::Value::makeObj(),parameters=arkjson::Value::makeObj();edit.set("op",arkjson::Value::makeStr("feature.edit"));edit.set("id",arkjson::Value::makeNum(i+1));parameters.set("width",arkjson::Value::makeNum(101+i));edit.set("p",std::move(parameters));commands.arr.push_back(std::move(edit));}args.set("commands",std::move(commands));args.set("expected_revision",arkjson::Value::makeNum(revision));
    {NativeRequestControlScope control([]{return nativeRequestExecuting();},120000);const auto rejected=session.call("doc_apply",args);check(rejected.find("isError")->b&&documentToJson(session.document)==source&&session.revision==revision,"Cancellation after native dispatch must reject publication atomically");}
    check(nativeRequestLimitMs()==30000&&!nativeRequestExecuting(),"atomic cancellation did not restore owner request control");
    std::cout<<"real pooled native cancellation "<<elapsed<<" ms; processes started="<<after-before<<"; retry passed\n";
}
#endif
void run(){
    Setting cpu("ARK_CPU_THREADS","2"),workers("ARK_FEATURE_THREADS","1"),native("ARK_NATIVE_THREADS","1");
    Document serial=fixture();serial.recompute();healthy(serial);workers.set("2");Document parallel=fixture();parallel.recompute();healthy(parallel);
    check(parallel.parallelFeatures>0,"Independent jobs must run past intervening owner-only rows");check(parallel.peakParallelFeatures<=2,"Look-ahead must honor the configured CPU/feature bound");
    for(size_t i=0;i<serial.evalBodies.size();++i){const auto& a=serial.evalBodies[i];const auto& b=parallel.evalBodies[i];check(a.id==b.id,"Publication preserves document order");const auto aa=a.bbox(),bb=b.bbox();check((aa.mn-bb.mn).len()<1e-12&&(aa.mx-bb.mx).len()<1e-12,"Look-ahead must preserve evaluated bounds");}
    const auto old=parallel.evaluationCache;parallel.recompute();healthy(parallel);check(parallel.recomputeEvaluated==0,"Stable authoring still reuses every cached result");for(const auto& [id,entry]:old)check(parallel.evaluationCache.at(id).body==entry.body,"A cache hit preserves immutable owners");
    AgentSession session;session.document=fixture();session.document.recompute();const auto before=documentToJson(session.document);const auto revision=session.revision;arkjson::Value args;check(arkjson::parse(R"({"commands":[{"op":"feature.edit","id":1,"p":{"dx":-1}}]})",args),"fixture JSON");args.set("expected_revision",arkjson::Value::makeNum(revision));const auto rejected=session.call("doc_apply",args);check(rejected.find("isError")->b&&session.revision==revision&&documentToJson(session.document)==before,"Failed source edit remains atomic across staged independent jobs");
}
}
int main(){try{run();
#ifdef ARK_CONTRACTS_NATIVE_TESTS
 nativePoolCancellation();
#endif
std::cout<<"Bounded cross-row scheduling, serial parity, ordered publication, reuse and atomic rejection passed\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
