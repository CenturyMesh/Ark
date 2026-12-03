// 084A rebuild scheduling and native-request overhead regression. Public
// synthetic fixtures only; no user drawing or session is opened.
#include "ark/agent.hpp"
#include "ark/evaluation_scheduler_070a.hpp"
#include "ark/native_backend.hpp"
#include "ark/serialize.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace ark;using V=arkjson::Value;namespace fs=std::filesystem;
size_t checks=0;
void check(bool ok,const std::string& why){++checks;if(!ok)throw std::runtime_error(why);}
struct Env {
    std::string name,previous;bool had=false;
    Env(const char* key,const std::string& value):name(key){if(const char* old=std::getenv(key)){had=true;previous=old;}set(value);}
    void set(const std::string& value){
#ifdef _WIN32
        _putenv_s(name.c_str(),value.c_str());
#else
        if(value.empty())unsetenv(name.c_str());else setenv(name.c_str(),value.c_str(),1);
#endif
    }
    ~Env(){set(had?previous:std::string());}
};
V json(const std::string& text){V v;if(!arkjson::parse(text,v))throw std::runtime_error("Invalid fixture JSON: "+text.substr(0,120));return v;}
const V& field(const V& value,const char* key){const auto* found=value.find(key);if(!found)throw std::runtime_error(std::string("Missing field ")+key);return *found;}
V call(AgentSession& session,V commands){V args=V::makeObj();args.set("commands",std::move(commands));args.set("expected_revision",V::makeNum((double)session.revision));return session.call("doc_apply",args);}
void apply(AgentSession& session,const V& commands){const auto response=call(session,commands);check(!field(response,"isError").b,"Fixture edit rejected: "+response.dump().substr(0,600));}

#ifdef ARK_REBUILD_SCHEDULING_NATIVE_TESTS
// Several independent parts. Each has two saved-sketch extrusions with a static
// closure (one on XY, one on a parameter-only datum chain) feeding Booleans,
// plus vetoed consumers: a sketch on a face-supported datum and a projected sketch.
V fixture(int parts){
    V commands=V::makeArr();auto add=[&](const std::string& text){commands.arr.push_back(json(text));};
    for(const auto& [name,expr]:std::vector<std::pair<std::string,std::string>>{{"t","3"},{"d","20"},{"ring_r","4"},{"collar_h","3"},{"pin_r","1"},{"lift","1"}})add(R"({"op":"param.set","name":")"+name+R"(","expr":")"+expr+"\"}");
    add(R"({"op":"feature.add","type":"native_solid","name":"Anchor block","native":{"op":"box"},"p":{"width":10,"depth":10,"height":4}})");
    add(R"({"op":"plane.set","name":"Lifted","p":{"oz":"lift"}})");
    add(R"({"op":"plane.set","name":"Raised","parent":"Lifted","p":{"oz":"lift"}})");
    for(int i=0;i<parts;++i){
        const auto s=std::to_string(i),w="w_"+s;
        add(R"({"op":"param.set","name":")"+w+R"(","expr":")"+std::to_string(24+i)+"\"}");
        add(R"({"op":"sketch.set","name":"Plate_)"+s+R"(","sketch":{"plane":"XY","entities":[{"kind":"line","name":"a","dof":[0,0,")"+w+R"(",0]},{"kind":"line","name":"b","dof":[")"+w+R"(",0,")"+w+R"(","d"]},{"kind":"line","name":"c","dof":[")"+w+R"(","d",0,"d"]},{"kind":"line","name":"e","dof":[0,"d",0,0]}]}})");
        add(R"({"op":"sketch.set","name":"Ring_)"+s+R"(","sketch":{"plane":"Raised","entities":[{"kind":"circle","name":"rim","dof":[")"+w+R"(/2","d/2","ring_r"]}]}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Base_)"+s+R"(","native":{"op":"extrude"},"p":{"sketch":"Plate_)"+s+R"(","depth":"t"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Collar_)"+s+R"(","native":{"op":"extrude"},"p":{"sketch":"Ring_)"+s+R"(","depth":"collar_h"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Body_)"+s+R"(","native":{"op":"union"},"inputs":["Base_)"+s+R"(","Collar_)"+s+R"("]})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Pin_)"+s+R"(","native":{"op":"cylinder"},"p":{"radius":"pin_r","height":"3*t"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"PinPlaced_)"+s+R"(","native":{"op":"transform"},"inputs":["Pin_)"+s+R"("],"p":{"tx":"3","ty":"3","tz":"-t"}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Drilled_)"+s+R"(","native":{"op":"cut"},"inputs":["Body_)"+s+R"(","PinPlaced_)"+s+R"("]})");
    }
    // Vetoed consumers: geometry-supported datum and projected sketch.
    add(R"({"op":"plane.set","name":"On top","support":{"kind":"face","feature":1,"reference":"z_max"}})");
    add(R"({"op":"sketch.set","name":"Top pad","sketch":{"plane":"On top","entities":[{"kind":"circle","name":"pad","dof":[5,5,2]}]}})");
    add(R"({"op":"feature.add","type":"native_solid","name":"Top boss","native":{"op":"extrude"},"p":{"sketch":"Top pad","depth":2}})");
    add(R"({"op":"sketch.set","name":"Shadow","sketch":{"plane":"XY","entities":[{"kind":"project","name":"edge","feature":1,"reference":"z_max","mode":"normal"}]}})");
    add(R"({"op":"feature.add","type":"native_solid","name":"Shadow slab","native":{"op":"extrude"},"p":{"sketch":"Shadow","depth":1,"start_offset":-2}})");
    return commands;
}
template<class T>bool sameBuffer(const std::vector<T>& a,const std::vector<T>& b){return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin());}
V stableDiagnostics(const Document& d){V value=d.evaluationDiagnostics;value.obj.erase(std::remove_if(value.obj.begin(),value.obj.end(),[](const auto& f){return f.first=="payload_admission";}),value.obj.end());return value;}
void sameEvaluation(const Document& a,const Document& b,const std::string& label){
    check(a.lastResults.size()==b.lastResults.size(),label+": result count differs");
    for(size_t i=0;i<a.lastResults.size();++i){const auto& x=a.lastResults[i];const auto& y=b.lastResults[i];check(x.id==y.id&&x.ok==y.ok&&x.error==y.error,label+": result order, status or diagnostic differs at feature "+std::to_string(x.id));}
    check(a.evalBodies.size()==b.evalBodies.size(),label+": body count differs");
    for(size_t i=0;i<a.evalBodies.size();++i){
        const auto& x=a.evalBodies[i];const auto& y=b.evalBodies[i];const auto id=std::to_string(x.id);
        check(x.id==y.id,label+": publication order differs at body "+id);
        for(const char* key:{"brep_base64","topology","report","native_cache_key","native_cache_provenance"}){const auto* p=x.nativeData.find(key);const auto* q=y.nativeData.find(key);check(bool(p)==bool(q)&&(!p||p->dump()==q->dump()),label+": native "+key+" differs for body "+id);}
        check(x.nativeData.metadata().dump()==y.nativeData.metadata().dump(),label+": native metadata differs for body "+id);
        check(bool(x.baked)==bool(y.baked),label+": mesh presence differs for body "+id);
        if(x.baked)check(sameBuffer(x.baked->pos,y.baked->pos)&&sameBuffer(x.baked->idx,y.baked->idx)&&sameBuffer(x.baked->nrm,y.baked->nrm),label+": display mesh differs for body "+id);
    }
    check(stableDiagnostics(a).dump()==stableDiagnostics(b).dump(),label+": evaluation diagnostics differ");
    check(documentToJson(a)==documentToJson(b),label+": saved authoring differs");
    check(a.parameterError==b.parameterError,label+": parameter diagnostic differs");
    for(const auto& feature:a.features){
        const auto x=a.evaluationCache.find(feature.id);const auto y=b.evaluationCache.find(feature.id);check((x==a.evaluationCache.end())==(y==b.evaluationCache.end()),label+": cache custody differs");
        if(x==a.evaluationCache.end())continue;const auto& p=x->second.fingerprints;const auto& q=y->second.fingerprints;
        check(x->second.key==y->second.key&&x->second.generation==y->second.generation&&p.definition==q.definition&&p.context==q.context&&p.parameters==q.parameters&&p.dependencies==q.dependencies&&p.tessellation==q.tessellation,label+": cache key, generation or fingerprint differs");
    }
}

V cableBatchFixture(){
    V commands=json(R"([
      {"op":"param.set","name":"CableRadius","expr":"0.5"},
      {"op":"feature.add","name":"Base","type":"native_solid","native":{"op":"box"},"p":{"width":8,"depth":8,"height":3}},
      {"op":"feature.add","name":"Wrist","type":"native_solid","native":{"op":"box"},"p":{"width":6,"depth":6,"height":3}},
      {"op":"assembly.add","name":"Base mount","feature":1,"fixed":true},
      {"op":"assembly.add","name":"Wrist mount","feature":2,"p":{"tx":90}},
      {"op":"assembly.add","name":"Pattern carrier","feature":1,"pattern":{"type":"linear","count":4,"dx":10,"skips":[2],"carry_frame":[1,0,0,0,0,1,0,0,0,0,1,0,12,4,0,1]}},
      {"op":"assembly.add","name":"Rotary carrier","feature":2,"pattern":{"type":"circular","axis":"Z","count":3,"step":30}}
    ])");
    for(int i=0;i<8;++i){
        if(i==1||i==7){
            auto spacer=json(R"({"op":"feature.add","type":"box","p":{"dx":5,"dy":5,"dz":3}})");
            spacer.set("name",V::makeStr("Mount spacer "+std::to_string(i)));commands.arr.push_back(std::move(spacer));
        }
        auto cable=json(R"({"op":"feature.add","type":"cable_route","inputs":[1,2],"native":{
          "route_mode":"spline","start":{"node":1,"reference":"origin","offset":[0,0,0]},
          "end":{"node":2,"reference":"origin","offset":[0,0,15]},
          "waypoints":[[30,8,6],{"node":2,"offset":[-30,-5,12]}],"radius":0.5,"bend_radius":3}})");
        cable.set("name",V::makeStr("Routed link "+std::to_string(i)));auto native=*cable.find("native");
        auto start=*native.find("start");start.set("offset",json("[0,"+std::to_string(i*2)+",0]"));native.set("start",std::move(start));
        native.set("radius",i==4?V::makeStr("CableRadius"):V::makeNum(.52+.005*i));cable.set("native",std::move(native));commands.arr.push_back(std::move(cable));
    }
    return commands;
}

void boundCables(bool benchmark){
    Env disk("ARK_NATIVE_RESULT_CACHE","0"),nativeThreads("ARK_NATIVE_THREADS","1");
    AgentSession setup;setup.suppressIterationHistory();setup.suppressFailureCapture();apply(setup,cableBatchFixture());
    AgentSession serial,parallel;
    for(auto* session:{&serial,&parallel}){session->suppressIterationHistory();session->suppressFailureCapture();session->document=setup.document;}
    auto movement=[](int step){return json("[{\"op\":\"assembly.edit\",\"id\":2,\"p\":{\"tx\":"+std::to_string(90+step)+",\"ry\":"+std::to_string(step*2)+"}}]");};
    std::vector<double> serialMs,parallelMs;V result=V::makeObj();
    const int count=benchmark?4:1;
    for(int step=1;step<=count;++step){
        auto run=[&](AgentSession& s,int workers,std::vector<double>& times){
            Env limit("ARK_FEATURE_THREADS",std::to_string(workers));
            const auto start=std::chrono::steady_clock::now();apply(s,movement(step));
            times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
            return evaluationSchedulerDiagnostics070A();
        };
        EvaluationSchedulerDiagnostics070A s,p;
        if(step%2){s=run(serial,1,serialMs);p=run(parallel,4,parallelMs);}
        else{p=run(parallel,4,parallelMs);s=run(serial,1,serialMs);}
        check(s.cablePoseSolves==1&&s.boundCableJobs==0,"Serial cables should share one resolved pose");
        check(p.cablePoseSolves==1,"Parallel cables resolved the same pose repeatedly");
        if(p.resourcePolicy.featureWorkers>=2&&p.resourcePolicy.payloadLimitBytes>16*1024*1024)
            check(p.boundCableJobs>=2,"Independent occurrence-bound cables did not reach the worker pool");
        result.set("last_parallel_jobs",V::makeNum(p.boundCableJobs));
        result.set("last_pose_solves",V::makeNum(p.cablePoseSolves));
        for(size_t i=0;i<serial.document.features.size();++i)if(serial.document.features[i].type==FeatureType::CableRoute){
            const auto& a=serial.document.evalBodies[i];const auto& b=parallel.document.evalBodies[i];
            for(const auto* key:{"brep_base64","topology","electronics"}){
                const auto* left=a.nativeData.find(key);const auto* right=b.nativeData.find(key);
                check(left&&right&&left->dump()==right->dump(),std::string("Cable output differs: ")+key);
            }
            check(a.baked->pos==b.baked->pos&&a.baked->idx==b.baked->idx&&a.baked->nrm==b.baked->nrm,"Cable display buffers differ between workers");
            check(field(*a.nativeData.find("report"),"occurrence_binding_report").dump()==field(*b.nativeData.find("report"),"occurrence_binding_report").dump(),"Occurrence binding provenance differs");
        }
    }
    const auto revision=parallel.revision;const auto before=documentToJson(parallel.document);
    auto invalid=movement(9);invalid.arr.push_back(json(R"({"op":"param.set","name":"CableRadius","expr":"-0.1"})"));
    V rejection1,rejection4;{Env limit("ARK_FEATURE_THREADS","1");rejection1=call(serial,invalid);}
    {Env limit("ARK_FEATURE_THREADS","4");rejection4=call(parallel,invalid);}
    check(field(rejection1,"isError").b&&field(rejection4,"isError").b&&field(field(rejection1,"structuredContent"),"error").str==field(field(rejection4,"structuredContent"),"error").str,"Cable rejection changed with pool size");
    check(revision==parallel.revision&&before==documentToJson(parallel.document),"An invalid cable published a partial assembly");
    if(benchmark){
        V a=V::makeArr(),b=V::makeArr();for(double t:serialMs)a.arr.push_back(V::makeNum(t));for(double t:parallelMs)b.arr.push_back(V::makeNum(t));
        result.set("serial_ms",a);result.set("parallel_ms",b);std::cout<<result.dump()<<'\n';
    }
}

void literalCableWithMetadata(){
    AgentSession s;s.suppressIterationHistory();s.suppressFailureCapture();
    apply(s,json(R"([{"op":"param.set","name":"r","expr":0.5},
      {"op":"feature.add","type":"box","name":"Fixture","p":{"dx":5,"dy":5,"dz":5}},
      {"op":"assembly.add","feature":1,"name":"Mount","fixed":true},
      {"op":"feature.add","name":"Free cable","type":"cable_route","inputs":[1],
       "native":{"start":[0,0,0],"end":[15,0,0],"radius":"r","notes":{"node":1}}}])"));
    apply(s,json(R"([{"op":"param.set","name":"r","expr":0.6}])"));
    check(!s.document.evalBodies.back().nativeData.find("report")->find("occurrence_binding_report"),
          "A metadata node was reported as an occurrence binding on a literal cable");
}

void consumedDisplayIsDeferred(){
    AgentSession session;session.suppressIterationHistory();session.suppressFailureCapture();
    Env nativeMemo("ARK_NATIVE_BODY_CACHE","0");
    const auto commands=json(R"([{"op":"feature.add","name":"Plate","type":"native_solid","native":{"op":"box"},"p":{"width":12,"depth":11,"height":3}},{"op":"feature.add","name":"Rounded","type":"native_solid","inputs":[1],"native":{"op":"fillet","edges":["edge.x.ymin.zmin"]},"p":{"radius":0.5}}])");
    apply(session,commands);
    const auto& stock=session.document.evalBodies.front();
    check(stock.baked && stock.baked.displayPending(),"Consumed exact stock allocated a display mesh eagerly");
    const auto bounds=stock.bbox();const auto triangles=stock.baked.triangleCount();
    check(bounds.valid()&&triangles>0&&stock.baked.displayPending(),"Volume bounds or triangle counters materialized a consumed mesh");
    const Mesh expected=stock.nativeData.displayMesh();
    auto copy=stock.baked;
    auto parallel=std::async(std::launch::async,[copy]{return copy.get();});
    const auto* rendered=stock.baked.get();
    check(parallel.get()==rendered&&!stock.baked.displayPending(),"Concurrent display requests must share one immutable mesh");
    check(rendered->pos==expected.pos&&rendered->idx==expected.idx&&rendered->nrm==expected.nrm&&triangles==expected.triCount(),"Deferred display or normals differ from the native producer");
    auto changed=copy;changed.mutate([](Mesh& mesh){mesh.pos[0]+=10;});
    check(copy.get()==rendered&&rendered->pos==expected.pos&&changed.get()!=rendered,"Deferred mesh mutation escaped its owning value");
    for(const char* raw:{R"({"mesh":{"pos":[0,0,0],"idx":[0,0,1]}})",R"({"mesh":{"pos":[100000001,0,0],"idx":[0,0,0]}})"}){
        bool rejected=false;try{(void)MeshSnapshot::fromNative(NativePayload(json(raw)));}catch(const std::exception&){rejected=true;}
        check(rejected,"Invalid native display input was admitted pending validation");
    }
}

void staticExtrusionParityAndVetoes(){
    constexpr int parts=6;
    AgentSession serial,parallel;for(auto* s:{&serial,&parallel}){s->suppressIterationHistory();s->suppressFailureCapture();}
    auto both=[&](const V& commands,const std::string& label){
        size_t jobs=0,eligible=0;
        {Env workers("ARK_FEATURE_THREADS","1");apply(serial,commands);const auto d=evaluationSchedulerDiagnostics070A();check(d.staticSketchExtrusionJobs084A==0,label+": one feature worker dispatched a pool job");}
        {Env workers("ARK_FEATURE_THREADS","8");Env cpu("ARK_CPU_THREADS","16");apply(parallel,commands);const auto d=evaluationSchedulerDiagnostics070A();jobs=d.staticSketchExtrusionJobs084A;eligible=d.staticSketchExtrusions084A;
            check(d.peakRunningJobs<=parallel.document.featureWorkers,label+": running jobs exceeded the worker ceiling");}
        check(serial.revision==parallel.revision,label+": revisions differ");sameEvaluation(serial.document,parallel.document,label);
        return std::pair{eligible,jobs};
    };
    auto [eligible,jobs]=both(fixture(parts),"initial build");
    // Exactly the 2*parts static extrusions qualify; the face-supported datum
    // sketch and the projected sketch keep the ordered owner barrier.
    check(eligible==2*parts,"Static saved-sketch extrusion count is "+std::to_string(eligible));
    const bool pooled=parallel.document.featureWorkers>=2;if(pooled)check(jobs>0,"Static extrusions never crossed to the pool");
    const auto veto=[&](const char* name){for(const auto& row:field(parallel.document.evaluationDiagnostics,"features").arr)if(field(row,"name").str==name)return field(row,"dependency_scope").str;return std::string();};
    check(veto("Top boss")=="semantic"&&veto("Shadow slab")=="semantic","Vetoed consumers lost their semantic diagnostics");
    // Global, part-local, datum-chain, ring and veto-source edits; each must
    // reach the same geometry, diagnostics, cache custody and revision.
    for(const auto& [commands,label]:std::vector<std::pair<std::string,std::string>>{
        {R"([{"op":"param.set","name":"t","expr":"3.5"}])","global thickness"},
        {R"([{"op":"param.set","name":"w_0","expr":"26.25"}])","first part width"},
        {R"([{"op":"param.set","name":"lift","expr":"1.25"}])","datum chain offset"},
        {R"([{"op":"param.set","name":"ring_r","expr":"4.5"}])","ring sketch"},
        {R"([{"op":"sketch.patch","name":"Ring_2","entity":"rim","r":3.5}])","sketch patch"},
        {R"([{"op":"feature.edit","id":"Collar_3","p":{"depth":"collar_h+0.5"}}])","leaf definition"}}){
        const auto [count,dispatched]=both(json(commands),label);check(count==2*parts,label+": eligibility changed");(void)dispatched;
    }
    // A failing static extrusion is published as the same failure and the whole
    // batch is rejected atomically in both modes.
    const auto beforeSerial=documentToJson(serial.document),beforeParallel=documentToJson(parallel.document);const auto revision=serial.revision;
    const auto failing=json(R"([{"op":"param.set","name":"collar_h","expr":"0"},{"op":"param.set","name":"t","expr":"3.75"}])");
    V serialError,parallelError;
    {Env workers("ARK_FEATURE_THREADS","1");const auto r=call(serial,failing);check(field(r,"isError").b,"Zero-depth extrusion accepted serially");serialError=field(field(r,"structuredContent"),"error");}
    {Env workers("ARK_FEATURE_THREADS","8");Env cpu("ARK_CPU_THREADS","16");const auto r=call(parallel,failing);check(field(r,"isError").b,"Zero-depth extrusion accepted in parallel");parallelError=field(field(r,"structuredContent"),"error");if(pooled)check(evaluationSchedulerDiagnostics070A().staticSketchExtrusionJobs084A>0,"Failing static extrusion did not run on the pool");}
    check(serialError.dump()==parallelError.dump(),"Pool failure text differs: "+serialError.dump()+" vs "+parallelError.dump());
    check(serial.revision==revision&&parallel.revision==revision&&documentToJson(serial.document)==beforeSerial&&documentToJson(parallel.document)==beforeParallel,"Failed batch was not rolled back completely");
    sameEvaluation(serial.document,parallel.document,"after rejected batch");

    // Repeated fresh full recomputes with the native result cache disabled:
    // every run constructs every body again and must be byte-identical.
    Env noCache("ARK_NATIVE_RESULT_CACHE","0");const auto source=documentToJson(serial.document);
    Document reference;std::string error;check(documentFromJson(source,reference,&error),error);{Env workers("ARK_FEATURE_THREADS","1");reference.recompute();}
    for(const auto& r:reference.lastResults)check(r.ok,"Reference recompute failed: "+r.error);
    for(int repeat=0;repeat<5;++repeat){
        Document fresh;check(documentFromJson(source,fresh,&error),error);
        {Env workers("ARK_FEATURE_THREADS","8");Env cpu("ARK_CPU_THREADS","16");fresh.recompute();}
        const auto d=evaluationSchedulerDiagnostics070A();check((!pooled||d.staticSketchExtrusionJobs084A>0)&&d.peakRunningJobs<=fresh.featureWorkers,"Repeat "+std::to_string(repeat)+" did not use bounded pool evaluation");
        // Look-ahead is no longer capped by worker slots, only by the RAM allowance.
        if(repeat==0&&pooled)std::cout<<"  full recompute: workers="<<fresh.featureWorkers<<" peak running="<<d.peakRunningJobs<<" peak unpublished="<<d.peakUnpublishedResults084A<<" static extrusion jobs="<<d.staticSketchExtrusionJobs084A<<"\n";
        sameEvaluation(reference,fresh,"fresh parallel repeat "+std::to_string(repeat));
    }
    // A tiny snapshot allowance forces admission retries and owner fallbacks;
    // zero disables parallel admission. Results must still be identical.
    for(const char* limit:{"1","0"}){
        Document constrained;check(documentFromJson(source,constrained,&error),error);
        {Env workers("ARK_FEATURE_THREADS","8");Env cpu("ARK_CPU_THREADS","16");Env payload("ARK_FEATURE_PAYLOAD_MAX_MB",limit);constrained.recompute();}
        sameEvaluation(reference,constrained,std::string("payload limit ")+limit+" MiB");
    }
}

// Static extrusions on the pool inherit the owner's native cancellation scope:
// every dispatched request is cancelled explicitly, the source is unchanged,
// and a later recompute succeeds with no stale cancellation policy.
void staticExtrusionCancellation(){
    Env cpu("ARK_CPU_THREADS","2"),workers("ARK_FEATURE_THREADS","2"),native("ARK_NATIVE_THREADS","1"),cache("ARK_NATIVE_RESULT_CACHE","0");
    Document document;
    for(int i=0;i<4;++i){
        NamedSketch sketch;sketch.name="Cancel profile "+std::to_string(i);std::string error;
        check(sketchFromJson(R"({"plane":"XY","entities":[{"kind":"circle","name":"rim","dof":[0,0,)"+std::to_string(3+i)+"]}]}",sketch.sk,&error),error);document.sketches.push_back(std::move(sketch));
        Feature extrusion;extrusion.type=FeatureType::NativeSolid;extrusion.name="Cancel extrusion "+std::to_string(i);extrusion.nativeSpec=V::makeObj();extrusion.nativeSpec.set("op",V::makeStr("extrude"));extrusion.p={{"sketch","Cancel profile "+std::to_string(i)},{"depth",std::to_string(4+i)}};document.addFeature(extrusion);
    }
    const auto original=documentToJson(document);unsigned cancelled=0;
    {NativeRequestControlScope control([&]{if(nativeRequestExecuting()){++cancelled;return true;}return false;},120000);document.recompute();}
    const auto d=evaluationSchedulerDiagnostics070A();check(d.staticSketchExtrusions084A==4,"Cancellation fixture extrusions were not static");
    if(document.featureWorkers>=2)check(d.staticSketchExtrusionJobs084A>0,"Cancellation fixture never used the pool");
    for(const auto& result:document.lastResults)check(!result.ok&&result.error.find("NATIVE_CANCELLED")!=std::string::npos,"A cancelled static extrusion did not fail explicitly: "+result.error);
    check(cancelled==document.features.size()&&documentToJson(document)==original&&!nativeRequestExecuting(),"Cancellation missed a dispatch, changed the source or leaked its phase");
    document.recompute();for(const auto& result:document.lastResults)check(result.ok,"Retry after cancellation failed: "+result.error);
    check(document.evalBodies.size()==4,"Retry after cancellation lost bodies");
}

// Several features with the same resolved native request share one staged
// saved result after reopening. Concurrent identical requests used to race for
// it (one restored, the other evaluated fresh, reports differing in the last
// bits). Every parallel reopen must now equal the one-worker reopen.
void reopenedIdenticalRequestsAreDeterministic(const fs::path& root){
    AgentSession author;author.suppressIterationHistory();author.suppressFailureCapture();
    V commands=V::makeArr();auto add=[&](const std::string& text){commands.arr.push_back(json(text));};
    add(R"({"op":"sketch.set","name":"Same plate","sketch":{"plane":"XY","entities":[{"kind":"line","name":"a","dof":[0,0,30,0]},{"kind":"line","name":"b","dof":[30,0,30,20]},{"kind":"line","name":"c","dof":[30,20,0,20]},{"kind":"line","name":"e","dof":[0,20,0,0]}]}})");
    for(int i=0;i<6;++i){const auto s=std::to_string(i);
        add(R"({"op":"feature.add","type":"native_solid","name":"Plate )"+s+R"(","native":{"op":"extrude"},"p":{"sketch":"Same plate","depth":3}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Pin )"+s+R"(","native":{"op":"cylinder"},"p":{"radius":2,"height":9}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Pin placed )"+s+R"(","native":{"op":"transform"},"inputs":["Pin )"+s+R"("],"p":{"tx":15,"ty":10,"tz":-3}})");
        add(R"({"op":"feature.add","type":"native_solid","name":"Drilled )"+s+R"(","native":{"op":"cut"},"inputs":["Plate )"+s+R"(","Pin placed )"+s+R"("]})");
    }
    apply(author,commands);
    const auto saved=root/"identical-requests.ark";const auto u8=saved.u8string();const std::string path(u8.begin(),u8.end());check(saveDocument(author.document,path.c_str()),"Saving the identical-request fixture failed");
    auto reopen=[&](const char* workers,int index){
        const auto cache=root/("reopen-"+std::string(workers)+"-"+std::to_string(index));fs::create_directories(cache);
        Env directory("ARK_NATIVE_CACHE_DIRECTORY",cache.string());Env enabled("ARK_NATIVE_RESULT_CACHE","1");Env count("ARK_FEATURE_THREADS",workers);Env cpu("ARK_CPU_THREADS","16");
        const auto restoresBefore=field(nativeKernelInfo(),"native_document_restores").num;
        Document document;std::string error;check(loadDocument(path.c_str(),document,&error),"Reopen failed: "+error);document.recompute();
        for(const auto& result:document.lastResults)check(result.ok,"Reopened recompute failed: "+result.error);
        check(!document.evalBodies.empty()&&document.evalBodies.size()==author.document.evalBodies.size(),"Reopened fixture lost bodies");
        const auto restoresAfter=field(nativeKernelInfo(),"native_document_restores").num;
#ifdef _WIN32
        check(restoresAfter>restoresBefore,"Reopened fixture restored no saved native result");
#else
        // ELF dependency identity is not verified yet. Each reopen must rebuild.
        check(restoresAfter==restoresBefore,"Reopen reused a saved result without a verified producer");
        check(fs::is_empty(cache),"Reopen populated the disabled persistent cache");
#endif
        return document;
    };
    const auto reference=reopen("1",0);
    for(int repeat=1;repeat<=4;++repeat)sameEvaluation(reference,reopen("8",repeat),"parallel reopen "+std::to_string(repeat));
}

#ifdef _WIN32
V box(double width){V r=V::makeObj(),m=V::makeObj();m.set("op",V::makeStr("box"));m.set("width",V::makeNum(width));m.set("depth",V::makeNum(4));m.set("height",V::makeNum(5));r.set("operation",V::makeStr("model_solid"));r.set("request",std::move(m));return r;}
size_t cacheEntries(const fs::path& directory){size_t n=0;for(const auto& e:fs::directory_iterator(directory))if(e.path().extension()==".arknative")++n;return n;}
std::string dummyName(int i){const char* hex="0123456789abcdef";std::string name;unsigned long long v=0x9e3779b97f4a7c15ull*(unsigned long long)(i+1);for(int k=0;k<64;++k){name+=hex[(v>>((k%16)*4))&15];if(k%16==15)v=v*6364136223846793005ull+1442695040888963407ull;}return name+".arknative";}

void nativeIdentityAndCacheTrim(const fs::path& root){
    const auto cache=root/"trim-cache";fs::create_directories(cache);
    Env directory("ARK_NATIVE_CACHE_DIRECTORY",cache.string());Env enabled("ARK_NATIVE_RESULT_CACHE","1");Env limit("ARK_NATIVE_CACHE_MAX_MB","");
    // A long-used cache: 8189 synthetic entries, all older than any real one.
    // They never authenticate, so they can only be evicted, never hit.
    constexpr int dummies=8189;const auto old=fs::file_time_type::clock::now()-std::chrono::hours(24*400);
    for(int i=0;i<dummies;++i){const auto path=cache/dummyName(i);{std::ofstream f(path,std::ios::binary);f<<"x";}std::error_code e;fs::last_write_time(path,old+std::chrono::seconds(i),e);}
    check(cacheEntries(cache)==dummies,"Synthetic cache fill failed");
    // Producer identity: equal requests resolve the same key and producer, and
    // the second is an authenticated disk hit (first store scans: 8190).
    const auto first=nativeWorkerRequest(box(7.25));const auto hitsBefore=field(nativeKernelInfo(),"native_result_cache_hits").num;
    const auto second=nativeWorkerRequest(box(7.25));const auto hitsAfter=field(nativeKernelInfo(),"native_result_cache_hits").num;
    check(field(first,"native_cache_key").str==field(second,"native_cache_key").str&&field(first,"native_cache_provenance").dump()==field(second,"native_cache_provenance").dump(),"Producer identity changed between equal requests");
    check(hitsAfter==hitsBefore+1,"Equal request did not reuse the authenticated disk entry");
    check(field(first,"brep_base64").str==field(second,"brep_base64").str&&field(first,"native_cache_producer_local").b,"Cache hit changed exact geometry or lost producer-local verification");
    // Resident worker module-audit memo: every new result stays cacheable.
    for(double w:{8.,9.}){const auto r=nativeWorkerRequest(box(w));check(field(r,"native_cache_producer_local").b,"Resident worker result lost its producer-local verification");}
    check(cacheEntries(cache)==8192,"An entry was evicted while the cache was within its entry bound");
    const auto third=nativeWorkerRequest(box(10)); // 8193: bound exceeded; LRU trim to the low-water mark
    check(field(third,"native_cache_producer_local").b,"Resident worker result lost its producer-local verification");
    const auto remaining=cacheEntries(cache);check(remaining==8192-8192/32,"Cache was not trimmed to its low-water mark: "+std::to_string(remaining));
    check(!fs::exists(cache/dummyName(0))&&!fs::exists(cache/dummyName(256))&&fs::exists(cache/dummyName(257))&&fs::exists(cache/dummyName(dummies-1)),"Trim did not remove exactly the least recently used entries");
    const auto beforeHit=field(nativeKernelInfo(),"native_result_cache_hits").num;
    for(double w:{7.25,8.,9.,10.})nativeWorkerRequest(box(w));
    check(field(nativeKernelInfo(),"native_result_cache_hits").num==beforeHit+4,"Recent real entries did not survive the trim");
}
#endif
#endif
}
int main(int argc,char** argv){try{
#ifdef ARK_REBUILD_SCHEDULING_NATIVE_TESTS
    // Private native result cache for the whole run; the user's cache is untouched.
    const auto root=fs::temp_directory_path()/("ark-rebuild-084a-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(root/"cache");
    struct Cleanup {fs::path path;~Cleanup(){std::error_code e;fs::remove_all(path,e);}} cleanup{root};
    Env directory("ARK_NATIVE_CACHE_DIRECTORY",(root/"cache").string());
    if(argc==2&&std::string(argv[1])=="--profile-cables"){boundCables(true);return 0;}
    literalCableWithMetadata();boundCables(false);consumedDisplayIsDeferred();staticExtrusionParityAndVetoes();staticExtrusionCancellation();reopenedIdenticalRequestsAreDeterministic(root);
#ifdef _WIN32
    nativeIdentityAndCacheTrim(root);
#endif
#endif
    std::cout<<"084A rebuild scheduling: "<<checks<<" parity, veto, determinism, rollback, identity and cache-trim checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<"084A rebuild scheduling failed after "<<checks<<" checks: "<<e.what()<<"\n";return 1;}}
