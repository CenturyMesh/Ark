// ARK-Point :: evaluate.cpp â€” feature-history recompute pipeline.
#include "ark/model.hpp"
#include "ark/scan_mesh.hpp"
#include "ark/modeling_031b.hpp"
#include "ark/open_profile_084a.hpp"
#include "ark/evaluation_scheduler_070a.hpp"
#include "ark/evaluation_diagnostics_074b.hpp"
#include "ark/iteration_history.hpp"
#include "ark/native_body_cache_074b.hpp"
#include "ark/history_authoring.hpp"
#include "ark/assembly_authoring.hpp"
#include "ark/serialize.hpp"
#include <cctype>
#include "ark/mesh_model.hpp"
#include "ark/source_tube.hpp"
#include "ark/sketch.hpp"
#include "ark/datum_authoring.hpp"
#include "ark/prism_cut.hpp"
#include "ark/mesh_analysis.hpp"
#include "ark/native_features.hpp"
#include "ark/suspension.hpp"
#include "ark/native_backend.hpp"
#include "ark/skeleton.hpp"
#include <chrono>
#include <exception>
#include <future>
#include <set>

namespace ark {
namespace {thread_local EvaluationObserver evaluationObserver;}
namespace {thread_local EvaluationSchedulerDiagnostics070A schedulerDiagnostics070A;}
EvaluationSchedulerDiagnostics070A evaluationSchedulerDiagnostics070A(){return schedulerDiagnostics070A;}
void resetEvaluationDiagnostics074B(Document& document,const char* mode){
    using V=arkjson::Value;V value=V::makeObj();value.set("schema",V::makeStr("ark.evaluation-diagnostics.074b.v1"));value.set("mode",V::makeStr(mode));
    value.set("evaluated",V::makeNum(0));value.set("reused",V::makeNum(document.evalBodies.size()));value.set("inactive",V::makeNum(0));value.set("suppressed",V::makeNum(0));value.set("failed",V::makeNum(0));value.set("projection_builds",V::makeNum(0));value.set("projection_reused",V::makeNum(0));value.set("features",V::makeArr());document.evaluationDiagnostics=std::move(value);
}
EvaluationObserver setEvaluationObserver(EvaluationObserver observer){auto previous=std::move(evaluationObserver);evaluationObserver=std::move(observer);return previous;}
static void evaluationProgress(u64 id,const std::string& name,size_t index,size_t total,bool completed,bool reused){if(evaluationObserver)try{evaluationObserver(id,name,index,total,completed,reused);}catch(...){/* An observer cannot alter geometric acceptance. */}}

static f64 nowMs() {
    using namespace std::chrono;
    return duration<f64,std::milli>(steady_clock::now().time_since_epoch()).count();
}
// Only audited operations with explicit feature inputs may cross the ordered
// publication boundary. Sketch/datum/instance consumers retain a serial barrier.
static bool explicitDependencies(const Feature& f){
    if(f.suppressed)return false;
    if(f.type==FeatureType::Box||f.type==FeatureType::Sphere||f.type==FeatureType::Cylinder||f.type==FeatureType::Cone||f.type==FeatureType::Torus||f.type==FeatureType::MeshBody||f.type==FeatureType::ScanMesh)return f.inputs.empty();
    if(f.p.count("sketch")||f.p.count("plane"))return false;
    std::function<bool(const arkjson::Value&)> local=[](const arkjson::Value&){return true;};
    local=[&](const arkjson::Value& value){for(const auto& pair:value.obj){if(pair.first=="sketch"||pair.first=="source_sketch"||pair.first=="instances"||pair.first=="node"||pair.first=="source_instance"||pair.first=="alternate_node")return false;if(pair.first=="plane"&&(pair.second.t!=arkjson::Value::Str||(pair.second.str!="XY"&&pair.second.str!="XZ"&&pair.second.str!="YZ")))return false;if(!local(pair.second))return false;}for(const auto& item:value.arr)if(!local(item))return false;return true;};
    if(!local(f.nativeSpec))return false;
    // These normalized producers read only their explicit program and scalar
    // environment. Occurrence-bound endpoints/obstacles were vetoed above;
    // keep those on the owner with the current assembly frontier.
    if(f.type==FeatureType::PCB||f.type==FeatureType::CableRoute)return f.inputs.empty();
    // Mesh evaluation consumes only the authored payload, expression environment,
    // tessellation options and explicit input bodies; it has no Document access.
    if(isMeshModelFeature(f.type))return f.type==FeatureType::MeshNet?f.inputs.empty():f.inputs.size()==1;
    auto inlineProfile=[&](const char* key){const auto* value=f.nativeSpec.find(key);return value&&value->t==arkjson::Value::Obj;};
    if(f.type==FeatureType::BSplineSurface)return f.inputs.empty()&&f.nativeSpec.find("poles");
    if(f.type==FeatureType::SurfaceFill||f.type==FeatureType::ExtrudeSurface||f.type==FeatureType::RevolveSurface)return inlineProfile("profile");
    if(f.type==FeatureType::Thicken||f.type==FeatureType::OffsetSurface)return f.inputs.size()==1;
    if(f.type==FeatureType::Sew)return f.inputs.size()>=2&&f.inputs.size()<=16;
    if(f.type==FeatureType::Sweep){
        if(!inlineProfile("path"))return false;
        if(const auto* sections=f.nativeSpec.find("sections")){
            if(sections->t!=arkjson::Value::Arr)return false;
            for(const auto& station:sections->arr){const auto* section=station.find("section");if(!section||section->t!=arkjson::Value::Obj)return false;}
        }else if(!inlineProfile("section"))return false;
        if(const auto* orientation=f.nativeSpec.find("orientation"))if(const auto* guide=orientation->find("guide");guide&&guide->t!=arkjson::Value::Obj)return false;
        return true;
    }
    if(f.type==FeatureType::SurfaceEdit){
        const auto* operation=f.nativeSpec.find("op");if(!operation||operation->t!=arkjson::Value::Str)return false;
        // These producers read only declared input bodies/topology and resolved
        // scalar expressions. Source/target hash guards still run on any changed
        // input generation; the generic named/occurrence veto above still applies.
        static const std::set<std::string> edits{"extract_face","trim_plane","trim_wire","repair","untrim","extend","mutual_trim","deform_poles","match_boundary","multi_trim","extend_trimmed","to_bspline","refine","split"};
        return edits.count(operation->str)!=0;
    }
    if(f.type!=FeatureType::NativeSolid)return false;
    std::string op=f.get("op");if(op.empty())if(auto value=f.nativeSpec.find("op"))op=value->str;
    static const std::set<std::string> pure{"box","sphere","cylinder","cone","torus","union","cut","common","hole","fillet","chamfer","transform","linear_pattern","circular_pattern","mirror","shell","draft","split_plane","curve_pattern","hole_pattern","vertex_pull","rib","gusset","mount_pad","boss","screw_support","nut_seat","lid_lip","lid_groove","split_surface","split_tool",
        // 090B: explicit input bodies and scalar expressions only (sketch-based taper/revolve ops stay serial).
        "wedge","frustum","polygon_prism","scale","scale_xyz","unify_faces","defeature","fragments","grid_pattern","push_pull","pipe","pipe_cut","cap_surface"};return pure.count(op)!=0;
}
struct NativeBudgetScope {int previous;explicit NativeBudgetScope(unsigned budget):previous(setNativeThreadBudget((int)budget)){}~NativeBudgetScope(){setNativeThreadBudget(previous);}};
struct OuterParallelScope {bool previous;explicit OuterParallelScope(bool value):previous(setOuterParallelRegion(value)){}~OuterParallelScope(){setOuterParallelRegion(previous);}};
static size_t valueMemory(const arkjson::Value& value){size_t bytes=sizeof(value)+value.str.size()+64;for(const auto& child:value.arr)bytes+=valueMemory(child);for(const auto& pair:value.obj)bytes+=sizeof(pair.first)+pair.first.size()+valueMemory(pair.second);return bytes;}
// Actual retained allocation. Payloads are shared immutable storage, so a job
// that reads an input does not duplicate it; the bound is not a worst case
// for a JSON mesh expansion that scheduled evaluation never performs.
static size_t valueMemory(const NativePayload& value){return value.allocatedBytes();}

static std::string featureParameterError(const Feature& f,const ExprEnv& env){
    std::string error;
        for(auto& kv:f.p){
            if(kv.first=="shape"||kv.first=="section"||kv.first=="sketch"||kv.first=="plane"||kv.first=="name"||kv.first=="op"||
               (f.type==FeatureType::ParametricSurface&&(kv.first=="x"||kv.first=="y"||kv.first=="z")))continue;
            bool ok=false; f64 value=evalExpr(kv.second,env,&ok);
            if(!ok || std::fabs(value)>1e8)error="Invalid expression for '"+kv.first+"': "+kv.second;
        }
        auto positive=[&](std::initializer_list<const char*> keys){for(auto key:keys)if(f.p.count(key)&&f.num(env,key)<=0)error=std::string(key)+" must be positive";};
        switch(f.type){
            case FeatureType::Box:positive({"dx","dy","dz"});break;
            case FeatureType::Cylinder:positive({"r","h"});break;
            case FeatureType::Sphere:positive({"r"});break;
            case FeatureType::Cone:positive({"rb","h"});if(f.num(env,"rt")<0)error="rt cannot be negative";break;
            case FeatureType::Torus:positive({"R","r"});if(f.num(env,"r",2)>=f.num(env,"R",8))error="torus requires R > r";break;
            case FeatureType::SketchCut:positive({"depth"});break;
            case FeatureType::Extrude:positive({"w","d","r","height"});break;
            case FeatureType::Revolve:positive({"w","d","r","angle"});break;
            case FeatureType::LinearPattern:if(f.num(env,"count",3)<1||f.num(env,"count",3)>256||std::floor(f.num(env,"count",3))!=f.num(env,"count",3))error="count must be an integer in 1..256";break;
            case FeatureType::ParametricSurface:for(auto key:{"nu","nv"})if(f.p.count(key)&&std::floor(f.num(env,key))!=f.num(env,key))error="surface subdivisions must be integers";break;
            default:break;
        }
    return error;
}
static bool makeProfile(const Feature& f, const ExprEnv& env, Document& doc,
                        SketchProfile& prof, std::string& err, std::vector<SketchProfile>* holes=nullptr) {
    std::string sname=f.get("sketch");
    if(!sname.empty()){
        NamedSketch* ns=doc.findSketch(sname);
        if(!ns){ err="sketch '"+sname+"' not found"; return false; }
        if(!ns->error.empty()){err=ns->error;return false;}
        try{
            const Mat4 frame=resolvePlane(doc,ns->sk.plane)*Mat4::translation({f.num(env,"ox"),f.num(env,"oy"),f.num(env,"oz")});
            if(holes&&sketchProfileComponents(ns->sk)>1){
                // 046B: one region (outer loop minus its direct holes) per mesh body.
                auto regions=sketchProfileRegions(ns->sk,frame);
                if(regions.size()!=1){std::string outers;for(const auto& region:regions)outers+=(outers.empty()?"":"; ")+region.outerName;err="Profile has "+std::to_string(regions.size())+" separate regions (outer loops: "+outers+"); a mesh extrude publishes one body. Extrude each region separately, or use native_solid extrude with native.regions to select one";return false;}
                prof=std::move(regions.front().outer);*holes=std::move(regions.front().holes);return true;
            }
            auto profiles=sketchProfiles(ns->sk,frame);
            if(profiles.size()!=1){err=holes?"Extrude requires one outer loop; use sketch_cut for multiple openings":"Mesh revolve requires one closed loop; use revolve_surface with p.solid=1 for profile regions with holes";return false;}
            prof=std::move(profiles.front());return true;
        }catch(const std::exception& e){err=e.what();if(!holes&&err.find("Nested sketch loops")!=std::string::npos)err="Mesh revolve requires one closed loop; use revolve_surface with p.solid=1 for profile regions with holes";return false;}
    }

    prof.frame = resolvePlane(doc,f.get("plane","XY"))*Mat4::translation({f.num(env,"ox"),f.num(env,"oy"),f.num(env,"oz")});
    std::string shape=f.get("shape","rect");
    f64 cx=f.num(env,"cx",0), cy=f.num(env,"cy",0);
    if(shape=="rect"){
        f64 w=tmax(f.num(env,"w",10),1e-9), d=tmax(f.num(env,"d",10),1e-9);
        Vec2 a{cx-w/2,cy-d/2}, b{cx+w/2,cy+d/2};
        prof.segs={
            {ProfileSeg::Line,a,{b.x,a.y}},
            {ProfileSeg::Line,{b.x,a.y},b},
            {ProfileSeg::Line,b,{a.x,b.y}},
            {ProfileSeg::Line,{a.x,b.y},a},
        };
    } else if(shape=="polygon"){
        int n=(int)clamp(f.num(env,"n",6),3.0,64.0);
        f64 r=tmax(f.num(env,"r",5),1e-9);
        std::vector<Vec2> pts;
        for(int i=0;i<n;++i){
            f64 t=K_2PI*(f64)i/n;
            pts.push_back({cx+r*std::cos(t), cy+r*std::sin(t)});
        }
        for(int i=0;i<n;++i)
            prof.segs.push_back({ProfileSeg::Line,pts[i],pts[(i+1)%n]});
    } else { // circle: 4 arcs
        f64 r=tmax(f.num(env,"r",5),1e-9);
        Vec2 c{cx,cy};
        for(int q=0;q<4;++q)
            prof.segs.push_back({ProfileSeg::Arc,{},{},c,r,
                                 (f64)q*K_HALF_PI,(f64)(q+1)*K_HALF_PI});
    }
    err.clear();
    return true;
}

static Body evalFeatureBody(const Feature& f, const ExprEnv& env, Document& doc,
                            std::vector<Body>& work, FeatureResult& res,
                            const TessOptions& topt, bool deferDisplay) {
    auto findInput=[&](u64 id)->Body*{
        for(auto&w:work) if(w.id==id) return &w;
        return nullptr;
    };

    if(f.type==FeatureType::Suspension){
        if(!f.inputs.empty())throw std::runtime_error("Suspension uses authored hardpoints, not feature inputs");
        Body body=evaluateSuspensionFeature(f,env);res.tris=body.baked?body.baked->triCount():0;return body;
    }
    if(isNativeFeature(f.type)){
        Body body=evaluateNativeFeature(f,env,doc,work,deferDisplay);
        res.tris=body.baked.triangleCount();
        return body;
    }
    bool exactInput=false;
    for(u64 input:f.inputs)for(const Body& source:work)
        if(source.id==input&&source.nativeData.find("brep_base64"))exactInput=true;
    if(exactInput && (f.type==FeatureType::Transform||f.type==FeatureType::Boolean||f.type==FeatureType::LinearPattern)){
        Body body=evaluateExactLegacyOperation(f,env,doc,work);
        res.tris=body.baked.triangleCount();
        return body;
    }
    if(exactInput && f.type==FeatureType::SketchCut){
        res.ok=false;res.error="Exact native B-rep needs an exact solid operation";return {};
    }
    switch(f.type){
        case FeatureType::SourceTube: {
            try{auto preview=buildSourceTubePreview(f.sourceData);Body body;body.baked=std::make_unique<Mesh>(std::move(preview.straight));res.tris=body.baked->triCount();return body;}
            catch(const std::exception& e){res.ok=false;res.error=e.what();return {};}
        }
        case FeatureType::NotchedTube: {
            try{auto preview=buildNotchPreview(notchRequestForFeature(f,env));Body body;body.baked=std::make_unique<Mesh>(std::move(preview.straight));res.tris=body.baked->triCount();return body;}
            catch(const std::exception& e){res.ok=false;res.error=e.what();return {};}
        }
        case FeatureType::Tube: {
            auto tube=buildTube(f,env);if(!tube.error.empty()){res.ok=false;res.error=tube.error;return {};}
            Body body;body.baked=std::make_unique<Mesh>(std::move(tube.mesh));res.tris=body.baked->triCount();return body;
        }
        case FeatureType::ParametricSurface: {
            int nu=(int)f.num(env,"nu",96), nv=(int)f.num(env,"nv",48);
            if(nu<3||nv<3||nu>256||nv>256){res.ok=false;res.error="surface resolution must be 3..256";return {};}
            bool wrapU=f.num(env,"wrap_u",0)!=0,wrapV=f.num(env,"wrap_v",0)!=0;
            f64 u0=f.num(env,"u0",0),u1=f.num(env,"u1",K_2PI);
            f64 v0=f.num(env,"v0",0),v1=f.num(env,"v1",K_2PI);
            if(u1<=u0||v1<=v0){res.ok=false;res.error="surface domains must increase";return {};}
            Body out;Mesh m;
            int cols=nu+(wrapU?0:1),rows=nv+(wrapV?0:1);
            m.pos.reserve((size_t)cols*rows*3);m.idx.reserve((size_t)nu*nv*6);
            ExprEnv local=env;
            auto point=[&](f64 u,f64 v,Vec3& p){
                local.vars["u"]=u;local.vars["v"]=v;bool ok=true,k=false;
                p.x=evalExpr(f.get("x"),local,&k);ok &= k;
                p.y=evalExpr(f.get("y"),local,&k);ok &= k;
                p.z=evalExpr(f.get("z"),local,&k);ok &= k;
                return ok && std::fabs(p.x)<1e8 && std::fabs(p.y)<1e8 && std::fabs(p.z)<1e8;
            };
            for(int j=0;j<rows;++j)for(int i=0;i<cols;++i){
                Vec3 p;f64 u=lerp(u0,u1,(f64)i/nu),v=lerp(v0,v1,(f64)j/nv);
                if(!point(u,v,p)){res.ok=false;res.error="invalid/non-finite surface expression";return {};}
                // Periodic indexing must not silently bridge non-periodic endpoints.
                Vec3 seam;
                if((wrapU&&i==0&&(!point(u1,v,seam)||!p.approx(seam,1e-6))) ||
                   (wrapV&&j==0&&(!point(u,v1,seam)||!p.approx(seam,1e-6)))){
                    res.ok=false;res.error="surface periodic seam does not match";return {};
                }
                m.addVertex(p);
            }
            for(int j=0;j<nv;++j)for(int i=0;i<nu;++i){
                u32 a=j*cols+i,b=j*cols+(i+1)%cols;
                u32 c=((j+1)%rows)*cols+(i+1)%cols,d=((j+1)%rows)*cols+i;
                m.addTri(a,b,c);m.addTri(a,c,d);
            }
            if(wrapU&&wrapV)meshOrientOutward(m);
            m.computeNormals();res.tris=m.triCount();out.baked=std::make_unique<Mesh>(std::move(m));return out;
        }
        case FeatureType::Box:
            return makeBox({ f.num(env,"dx",10), f.num(env,"dy",10), f.num(env,"dz",10) });
        case FeatureType::Cylinder:
            return makeCylinder(tmax(f.num(env,"r",5),1e-9), tmax(f.num(env,"h",10),1e-9));
        case FeatureType::Sphere:
            return makeSphere(tmax(f.num(env,"r",5),1e-9));
        case FeatureType::Cone:
            return makeCone(tmax(f.num(env,"rb",5),1e-9), tmax(f.num(env,"rt",0.0),0.0),
                            tmax(f.num(env,"h",10),1e-9));
        case FeatureType::Torus:
            return makeTorus(tmax(f.num(env,"R",8),1e-9), tmax(f.num(env,"r",2),1e-9));

        case FeatureType::Extrude: {
            SketchProfile prof; std::string perr; std::vector<SketchProfile> holes;
            if(!makeProfile(f,env,doc,prof,perr,&holes)){ res.ok=false; res.error=perr; return {}; }
            Body body=extrudeProfile(prof,tmax(f.num(env,"height",8),1e-9),f.num(env,"both",0)!=0.0);
            if(!holes.empty()){
                // Holes are full-depth openings of this same prism: reuse the
                // validated prismatic path (area x height volume, closed mesh).
                for(auto& hole:holes)hole.frame=body.profile.frame;Body opened;
                try{if(!tryPrismaticCut(body,holes,body.pd1.x,opened)){res.ok=false;res.error="Extrusion with profile holes requires a rigid sketch frame";return {};}}
                catch(const std::exception& e){res.ok=false;res.error=std::string("Extrusion with profile holes: ")+e.what();return {};}
                res.tris=opened.baked->triCount();return opened;
            }
            auto mesh=body.tessellate(topt);
            auto audit=analyzeMesh(mesh);
            if(!audit.closedOriented()||!(audit.signedVolume>0)){res.ok=false;res.error="Extrusion failed closed mesh/positive volume validation; check profile and mesh precision at this placement";return {};}
            res.tris=mesh.triCount();body.baked=std::make_unique<Mesh>(std::move(mesh));return body;
        }
        case FeatureType::SketchCut: {
            if(f.inputs.size()!=1){res.ok=false;res.error="sketch_cut requires one base feature";return {};}
            auto base=findInput(f.inputs[0]);auto source=doc.find(f.inputs[0]);
            if(!base||!source){res.ok=false;res.error="sketch_cut base missing";return {};}
            if(source->type==FeatureType::SourceTube||source->type==FeatureType::SourceSheet){res.ok=false;res.error="Imported source geometry stays read-only";return {};}
            auto ns=doc.findSketch(f.get("sketch"));if(!ns){res.ok=false;res.error="Cut sketch not found";return {};}
            if(!ns->error.empty()){res.ok=false;res.error=ns->error;return {};}
            auto profiles=sketchProfiles(ns->sk,resolvePlane(doc,ns->sk.plane)*Mat4::translation({0,0,f.num(env,"offset")}));
            Body prismatic;
            if(tryPrismaticCut(*base,profiles,f.num(env,"depth",10),prismatic)){res.tris=prismatic.baked->triCount();return prismatic;}
            Mesh mesh=base->tessellate(topt);
            for(auto& profile:profiles){auto cutter=extrudeProfile(profile,f.num(env,"depth",10));mesh=meshBoolean(mesh,cutter.tessellate(topt),CsgOp::Subtract);}
            if(!mesh.triCount()){res.ok=false;res.error="Cut removed the entire body";return {};}
            auto audit=analyzeMesh(mesh);
            if(!audit.closedOriented()||!(audit.signedVolume>0)){res.ok=false;res.error="General sketch cut failed closed mesh/positive volume validation; use disjoint through-openings in an extrusion or change the operation";return {};}
            meshOrientOutward(mesh);mesh.computeNormals();Body body;body.baked=std::make_unique<Mesh>(std::move(mesh));res.tris=body.baked->triCount();return body;
        }
        case FeatureType::Revolve: {
            SketchProfile prof; std::string perr;
            if(!makeProfile(f,env,doc,prof,perr)){ res.ok=false; res.error=perr; return {}; }
            return revolveProfile(prof, clamp(f.num(env,"angle",360),1e-6,360.0));
        }

        case FeatureType::Transform: {
            Body* src = f.inputs.empty()?nullptr:findInput(f.inputs[0]);
            if(!src){ res.ok=false; res.error="transform: input missing"; return {}; }
            Mat4 M = Mat4::translation({f.num(env,"tx"),f.num(env,"ty"),f.num(env,"tz")})
                   * Mat4::rotZ(deg2rad(f.num(env,"rz")))
                   * Mat4::rotY(deg2rad(f.num(env,"ry")))
                   * Mat4::rotX(deg2rad(f.num(env,"rx")));
            return transformBody(*src,M);
        }

        case FeatureType::Boolean: {
            if(f.inputs.size()<2){ res.ok=false; res.error="boolean: need 2 inputs"; return {}; }
            Body *A=nullptr,*B=nullptr;
            for(auto&w:work){ if(w.id==f.inputs[0])A=&w; else if(w.id==f.inputs[1])B=&w; }
            if(!A||!B){ res.ok=false; res.error="boolean: inputs missing"; return {}; }
            Mesh ma=A->tessellate(topt), mb=B->tessellate(topt);
            CsgOp op = f.opInt==1?CsgOp::Subtract : f.opInt==2?CsgOp::Intersect : CsgOp::Union;
            Body out; out.id=f.id;
            Mesh combined=meshBoolean(ma,mb,op);meshOrientOutward(combined);combined.computeNormals();
            out.baked=std::make_unique<Mesh>(std::move(combined));
            res.tris=out.baked->triCount();
            return out;
        }

        case FeatureType::MeshBody:
        case FeatureType::MeshWeld:
        case FeatureType::MeshSmooth:
        case FeatureType::MeshDecimate:
        case FeatureType::MeshOffset:
        case FeatureType::MeshEdit:
        case FeatureType::MeshNet:
        case FeatureType::MeshFill: {
            Body body = evaluateMeshFeature(f, env, work, topt);
            res.tris = body.baked->triCount();
            return body;
        }
        case FeatureType::ScanMesh: {
            Body body = evaluateScanMesh(f);
            res.tris = body.baked->triCount();
            return body;
        }
        case FeatureType::LinearPattern: {
            Body* src = f.inputs.empty()?nullptr:findInput(f.inputs[0]);
            if(!src || (!src->baked && src->faces.empty())){
                res.ok=false; res.error="pattern: input missing"; return {}; }
            int n=(int)clamp(f.num(env,"count",3),1.0,256.0);
            Vec3 dir={f.num(env,"dx",20),f.num(env,"dy",0),f.num(env,"dz",0)};
            Body acc; acc.id=f.id;Mesh combined;
            Mesh base=src->tessellate(topt);
            for(int k=0;k<n;++k){
                Mesh part; part.pos=base.pos; part.idx=base.idx;
                Mat4 M=Mat4::translation(dir*(f64)k);
                size_t nv=part.vertCount();
                std::vector<Vec3> in(nv),outv(nv);
                for(size_t i=0;i<nv;++i) in[i]={part.pos[i*3],part.pos[i*3+1],part.pos[i*3+2]};
                transform_points_f32(M,in.data(),outv.data(),nv);
                for(size_t i=0;i<nv;++i){ part.pos[i*3]=(f32)outv[i].x; part.pos[i*3+1]=(f32)outv[i].y; part.pos[i*3+2]=(f32)outv[i].z; }
                combined.append(part);
            }
            combined.weld(1e-7*tmax(src->bbox().diagonal(),1.0));
            meshOrientOutward(combined);combined.computeNormals();acc.baked=std::make_unique<Mesh>(std::move(combined));
            res.tris=acc.baked->triCount();
            return acc;
        }
        // Native features and Suspension return before this portable switch.
        // Preserve the explicit error below for any unsupported future type.
        default:break;
    }
    res.ok=false; res.error="unknown feature type";
    return {};
}

static bool deferredSketch(const Document& document,const NamedSketch& sketch);
static bool deferredDatum(const Document& document,const std::string& name);

// Collect semantic authoring inputs without touching evaluated bodies. Named
// point -> datum -> sketch/feature chains must be checked before cache reuse or
// native evaluation, including when their producer appears later in history.
struct AuthoringSources {
    using V=arkjson::Value;
    const Document& document;std::set<u64> features;std::set<std::string> visiting,done;bool named=false,sweepProfiles=false,occurrences=false;
    explicit AuthoringSources(const Document& doc):document(doc){}
    void producer(const V& id){
        if(id.t!=V::Num||id.num<1||id.num>9007199254740990.||id.num!=std::floor(id.num))throw std::runtime_error("Associative producer requires a stable numeric feature ID");
        const auto* source=document.find((u64)id.num);if(!source)throw std::runtime_error("Associative source feature not found");
        if(source->suppressed)throw std::runtime_error("Associative source feature is suppressed");features.insert(source->id);
    }
    void occurrence(const V& id){
        occurrences=true;
        if(id.t==V::Obj){const auto* node=id.find("node");if(!node)throw std::runtime_error("Associative occurrence object requires a node");occurrence(*node);return;}
        if(id.t==V::Str){u64 found=0;size_t count=0;for(const auto& node:document.assembly)if(node.name==id.str){found=node.id;++count;}if(count!=1)throw std::runtime_error("Associative occurrence name is missing or ambiguous");occurrence(V::makeNum((double)found));return;}
        if(id.t!=V::Num||id.num<1||id.num>9007199254740990.||id.num!=std::floor(id.num))throw std::runtime_error("Associative occurrence requires a stable numeric node ID");
        auto sources=assemblyOccurrenceDependencies(document,(u64)id.num);features.insert(sources.begin(),sources.end());named=true;
    }
    bool enter(const std::string& key){named=true;if(done.count(key))return false;if(!visiting.insert(key).second)throw std::runtime_error("Cyclic associative authoring dependency: "+key);return true;}
    void leave(const std::string& key){visiting.erase(key);done.insert(key);}
    void datum(const std::string& name){
        if(name=="XY"||name=="XZ"||name=="YZ")return;const auto key="datum:"+name;if(!enter(key))return;
        const DatumPlane* definition=nullptr;for(const auto& d:document.planes)if(d.name==name)definition=&d;
        if(!definition)throw std::runtime_error("Associative construction datum not found: "+name);validateDatumDefinition(*definition);
        if(definition->support.isNull())datum(definition->parent);
        else {
            const auto& support=definition->support;for(const char* p:{"feature","second_feature"})if(auto id=support.find(p))producer(*id);
            for(const char* p:{"plane","axis","point","a","b","c","start","end","first","second","x_axis"})if(auto ref=support.find(p))anchor(*ref);
        }leave(key);
    }
    void sketch(const std::string& name){
        const auto key="sketch:"+name;if(!enter(key))return;const NamedSketch* source=nullptr;for(const auto& s:document.sketches)if(s.name==name)source=&s;
        if(!source)throw std::runtime_error("Associative sketch not found: "+name);datum(source->sk.plane);
        for(const auto& e:source->sk.ents)if(e.kind==SketchEnt::Project){if(!e.sourceSketch.empty())sketch(e.sourceSketch);else if(e.sourceFeature)producer(V::makeNum((double)e.sourceFeature));if(e.sourceInstance)occurrence(V::makeNum((double)e.sourceInstance));}
        leave(key);
    }
    void anchor(const V& ref){
        if(ref.t==V::Str){datum(ref.str);return;}if(ref.t!=V::Obj)return;
        if(auto p=ref.find("datum")){if(p->t!=V::Str)throw std::runtime_error("Datum anchor name must be a string");datum(p->str);}
        if(auto p=ref.find("sketch")){if(p->t!=V::Str)throw std::runtime_error("Sketch anchor name must be a string");sketch(p->str);}
        if(auto p=ref.find("feature"))producer(*p);
        for(const char* key:{"node","source_instance"})if(auto p=ref.find(key))occurrence(*p);
    }
    void profile(const V& value){
        if(value.t==V::Obj){native(value);return;}if(value.t!=V::Str)return;named=true;for(const auto& s:document.sketches)if(s.name==value.str){sketch(s.name);return;}
        for(const auto& d:document.planes)if(d.name==value.str&&d.kind=="point"){datum(d.name);return;}
        const Feature* source=nullptr;for(const auto& f:document.features)if(f.name==value.str){if(source)throw std::runtime_error("Ambiguous associative curve name: "+value.str);source=&f;}
        if(source){producer(V::makeNum((double)source->id));return;}
        throw std::runtime_error("Associative profile/curve source not found: "+value.str);
    }
    void native(const V& value){
        if(value.t==V::Arr){for(const auto& child:value.arr)native(child);return;}if(value.t!=V::Obj)return;
        if(const auto* type=value.find("type");type&&type->t==V::Str&&type->str=="on_axis")if(const auto* axis=value.find("axis");axis&&axis->t==V::Str)datum(axis->str);
        for(const auto& kv:value.obj){
            if((kv.first=="feature"||kv.first=="second_feature"||kv.first=="source_feature"||kv.first=="alternate_feature"||kv.first=="curve"||kv.first=="support")&&kv.second.t==V::Num)producer(kv.second);
            else if(kv.first=="node"||kv.first=="source_instance"||kv.first=="alternate_node")occurrence(kv.second);
            else if(kv.first=="instances"){if(kv.second.t!=V::Arr)throw std::runtime_error("Associative instances must be an array");for(const auto& id:kv.second.arr)occurrence(id);}
            else if(kv.first=="start_ref"||kv.first=="to_ref"||kv.first=="through_ref"||kv.first=="point_ref"||kv.first=="normal_ref")anchor(kv.second);
            else if(kv.first=="datum") {if(kv.second.t==V::Str)datum(kv.second.str);}
            else if(kv.first=="plane") {if(kv.second.t==V::Str)datum(kv.second.str);else if(kv.second.t==V::Obj)anchor(kv.second);}
            else if(kv.first=="sketch"||kv.first=="source_sketch") {if(kv.second.t==V::Str)sketch(kv.second.str);}
            else if(kv.first=="sections"||kv.first=="guides") {if(kv.second.t==V::Arr)for(const auto& name:kv.second.arr)profile(name);}
            // A construction-frame profile's section="round"/"rect" is
            // its cross-section enum. Only a sweep interprets section/path
            // strings as named CAD resources, including station objects.
            else if(sweepProfiles&&(kv.first=="path"||kv.first=="section")&&kv.second.t==V::Str)profile(kv.second);
            else if(sweepProfiles&&kv.first=="guide"&&kv.second.t==V::Str)profile(kv.second);
            else native(kv.second);
        }
    }
    void collect(const Feature& feature){
        sweepProfiles=feature.type==FeatureType::Sweep;
        for(u64 id:feature.inputs)producer(V::makeNum((double)id));
        if(auto p=feature.p.find("plane");p!=feature.p.end())datum(p->second);
        if(auto p=feature.p.find("sketch");p!=feature.p.end()&&!p->second.empty())sketch(p->second);
        native(feature.nativeSpec);
    }
};

// Occurrence ancestry alone does not cover its solved pose: geometric mates
// also read both endpoint bodies. Ordinary unpatterned assemblies have no other
// geometry-reading pose machinery. Keep patterns and drag-chain followers on
// the conservative path until their full producer closure is separately audited.
static bool addSimpleAssemblyPoseSources073B(const Document& document,AuthoringSources& sources){
    if(!document.dragChains.isNull()&&(document.dragChains.t!=arkjson::Value::Arr||!document.dragChains.arr.empty()))return false;
    for(const auto& node:document.assembly)if(node.pattern.active)return false;
    for(const auto& mate:document.mates)for(u64 endpoint:{mate.a,mate.b}){
        const AssemblyNode* node=nullptr;for(const auto& candidate:document.assembly)if(candidate.id==endpoint){node=&candidate;break;}
        if(!node)throw std::runtime_error("Assembly pose dependency endpoint not found");
        if(node->feature)sources.producer(arkjson::Value::makeNum(double(node->feature)));
    }
    return true;
}

// These producers consume their authored profile/region recipe, the complete
// named sketch/datum closure and declared source/limit bodies. They do not read
// unrelated history rows. Keep their execution on the owner when named sources
// are involved; this audit narrows invalidation, not worker snapshot authority.
static bool scopedProducerDependencies074B(const Feature& feature){
    if(feature.type==FeatureType::ExtrudeSurface||feature.type==FeatureType::RevolveSurface||feature.type==FeatureType::Loft||feature.type==FeatureType::Sweep||feature.type==FeatureType::SurfaceFill||feature.type==FeatureType::SheetMetal)return true;
    if(feature.type==FeatureType::SurfaceEdit){const auto* op=feature.nativeSpec.find("op");if(!op||op->t!=arkjson::Value::Str)return false;static const std::set<std::string> operations{"extract_face","trim_plane","trim_wire","trim_tool","mirror","ruled","deform_poles","repair","untrim","extend","mutual_trim","match_boundary","curve_network","multi_trim","extend_trimmed"};return operations.count(op->str)!=0;}
    if(feature.type!=FeatureType::NativeSolid)return false;
    auto operation=feature.get("op");if(operation.empty())if(const auto* op=feature.nativeSpec.find("op"))operation=op->asStr();
    return operation=="extrude"||operation=="fillet"||operation=="chamfer"||operation=="hole"||operation=="mirror"||operation=="split_plane";
}
struct ScopedExtrusionSources073B {
    bool audited=false,occurrences=false;
    std::set<u64> features;
    std::set<std::string> named;
};

// 084A: a native extrusion of one saved sketch reads, through
// solidFeatureRequest/regionProfileFromSketch, only that solved sketch, the
// datum chain of its plane and the parameter values. Those are fixed before
// the history pass when the closure contains no feature, occurrence,
// projection or geometry-supported datum: unprojected sketches are solved once
// before the first feature, and datums without support are pure parameter
// frames. Such an extrusion has no input body. It may therefore run on a pool
// snapshot that carries exact copies of that closure. Every other named
// consumer keeps the ordered owner barrier. Publication order is unchanged.
static bool staticSketchExtrusion084A(const Document& document,const Feature& feature,const AuthoringSources& sources){
    using V=arkjson::Value;
    if(document.historyTip||!document.assemblyLoadSelection.isNull())return false;
    if(feature.type!=FeatureType::NativeSolid||feature.suppressed||!feature.inputs.empty())return false;
    auto operation=feature.get("op");if(operation.empty())if(const auto* op=feature.nativeSpec.find("op");op&&op->t==V::Str)operation=op->str;
    if(operation!="extrude")return false;
    // The exact combined-Boolean path reads preceding bodies and occurrences.
    for(const char* key:{"instances","boolean_mode","result_mode","source_face","limit_face","profile"})if(feature.nativeSpec.find(key))return false;
    const auto sketchName=feature.get("sketch");
    if(sketchName.empty()||!sources.features.empty()||sources.occurrences||!sources.visiting.empty())return false;
    size_t sketchKeys=0;
    for(const auto& key:sources.done){
        if(key.rfind("sketch:",0)==0){if(key.substr(7)!=sketchName)return false;++sketchKeys;continue;}
        if(key.rfind("datum:",0)!=0)return false;
        const auto name=key.substr(6);size_t found=0;
        for(const auto& plane:document.planes)if(plane.name==name){++found;if(!plane.support.isNull())return false;}
        if(found!=1)return false;
    }
    if(sketchKeys!=1)return false;
    size_t found=0;
    for(const auto& sketch:document.sketches)if(sketch.name==sketchName){
        ++found;if(!sketch.error.empty())return false;
        for(const auto& entity:sketch.sk.ents)if(entity.kind==SketchEnt::Project)return false;
    }
    return found==1;
}

std::unordered_set<u64> assemblyFeatureDependencies(const Document& document,const Feature& feature){
    AuthoringSources sources(document);sources.collect(feature);return {sources.features.begin(),sources.features.end()};
}

void validateFeatureHistoryOrder(const Document& document){
    std::unordered_map<u64,size_t> indices;for(size_t i=0;i<document.features.size();++i)indices[document.features[i].id]=i;
    for(size_t i=0;i<document.features.size();++i)if(!document.features[i].suppressed){
        AuthoringSources sources(document);sources.collect(document.features[i]);
        for(u64 source:sources.features){const auto found=indices.find(source);if(found==indices.end()||found->second>=i)
            throw std::runtime_error("Forward or cyclic associative feature dependency: "+document.features[i].name+" -> "+std::to_string(source));}
    }
}

static bool deferredSources(const Document& document,const AuthoringSources& sources){
    if(!document.historyTip&&document.assemblyLoadSelection.isNull())return false;
    const auto loaded=assemblyLoadedFeatures(document);
    for(u64 source:sources.features)if(!featureWithinHistory(document,source)||!loaded.count(source))return true;
    return false;
}
static bool deferredSketch(const Document& document,const NamedSketch& sketch){
    if(!document.historyTip&&document.assemblyLoadSelection.isNull())return false;
    try{AuthoringSources sources(document);sources.sketch(sketch.name);return deferredSources(document,sources);}catch(...){return false;}
}
static bool deferredDatum(const Document& document,const std::string& name){
    if(!document.historyTip&&document.assemblyLoadSelection.isNull())return false;
    try{AuthoringSources sources(document);sources.datum(name);return deferredSources(document,sources);}catch(...){return false;}
}

// A published feature body cannot change again within this recompute pass.
// Once a projection's complete source closure has been published and solved,
// repeating its native projection after unrelated history rows is redundant.
// This state is deliberately pass-local: every edit, undo and reopen starts
// fresh. Simple occurrence projections also require every mate endpoint body;
// patterns and drag-chain followers retain the conservative path.
class DrivenSketchRefresh {
    struct Row {size_t index;bool audited=false,complete=false;std::set<u64> features;std::set<std::string> sketches;};
    Document& document;
    const ExprEnv env;
    std::vector<Row> rows;
    std::set<std::string> completed;
public:
    explicit DrivenSketchRefresh(Document& doc):document(doc),env(doc.buildEnv()){
        document.recomputeProjectionBuilds=0;document.recomputeProjectionReused=0;
        for(size_t i=0;i<doc.sketches.size();++i){
            const auto& sketch=doc.sketches[i];bool projects=false;
            for(const auto& entity:sketch.sk.ents)projects|=entity.kind==SketchEnt::Project;
            if(!projects)continue;
            Row row;row.index=i;
            try{
                AuthoringSources sources(doc);sources.sketch(sketch.name);
                row.audited=!sources.occurrences||addSimpleAssemblyPoseSources073B(doc,sources);row.features=std::move(sources.features);
                for(const auto& key:sources.done)if(key.rfind("sketch:",0)==0&&key.substr(7)!=sketch.name){
                    const auto name=key.substr(7);const auto* source=doc.findSketch(name);
                    if(source)for(const auto& entity:source->sk.ents)if(entity.kind==SketchEnt::Project){row.sketches.insert(name);break;}
                }
            }catch(...){/* Failed/unknown closure must keep retrying and report its native error. */}
            rows.push_back(std::move(row));
        }
    }
    void refresh(bool require){
        for(auto& row:rows){
            auto& sketch=document.sketches[row.index];
            if(row.complete){++document.recomputeProjectionReused;continue;}
            if(deferredSketch(document,sketch)){sketch.error.clear();sketch.residual=0;continue;}
            ++document.recomputeProjectionBuilds;
            DrivenSketchStatus status=bakeSketchProjects(document,sketch);
            if(!status.error.empty()){sketch.error=status.error;sketch.residual=INFINITY;continue;}
            if(status.waiting){
                if(require){sketch.error="Project source is not evaluated yet";sketch.residual=INFINITY;}
                continue;
            }
            evaluateSketch(sketch,env);
            if(!row.audited||!sketch.error.empty())continue;
            bool stable=true;
            for(u64 id:row.features){bool published=false;for(const auto& result:document.lastResults)if(result.id==id){published=result.ok;break;}stable&=published;}
            for(const auto& name:row.sketches)stable&=completed.count(name)!=0;
            if(stable){row.complete=true;completed.insert(sketch.name);}
        }
    }
};

const std::vector<FeatureResult>& Document::recompute() {
    schedulerDiagnostics070A={};
    resetEvaluationDiagnostics074B(*this,"recompute_started");
    if(historyTip||!assemblyLoadSelection.isNull())clearNativeBodyCache074B();
    NativeDocumentResultScope nativeResults(pendingNativeGeometry);
    f64 t0=nowMs();
    refreshSkeleton(*this);
    verifyAssemblyExternalReferences(*this);
    if(historyTip&&!find(historyTip))throw std::runtime_error("Feature history tip was not found");
    const auto loadedFeatures=assemblyLoadedFeatures(*this);
    const auto consumedDisplays=consumedFeatureInputs(*this);
    std::vector<bool> activeFeatures;bool withinHistory=true;
    for(const auto& feature:features){activeFeatures.push_back(withinHistory&&loadedFeatures.count(feature.id));if(feature.id==historyTip)withinHistory=false;}
    // Cache custody is process-local and never serialized. Audited literal/input
    // consumers use explicit sources; unaudited/named consumers retain history.
    arkjson::Value authored;if(!arkjson::parse(documentToJson(*this,false,false),authored))throw std::runtime_error("Cannot serialize evaluation dependencies");
    // Cache only the named authoring context actually reachable from a feature.
    // Substring matching intentionally over-approximates references (never drops
    // an ambiguous dependency). Projected/support geometry keeps a full context.
    bool geometricSupports=false,instanceProjection=false;
    for(const auto& p:planes)geometricSupports|=p.support.t==arkjson::Value::Obj;
    for(const auto& sk:sketches)for(const auto& e:sk.sk.ents)if(e.kind==SketchEnt::Project){geometricSupports=true;instanceProjection|=e.sourceInstance!=0;}
    for(const auto& f:features)instanceProjection|=f.type==FeatureType::Curve&&f.nativeSpec.find("source_instance")!=nullptr;
    auto occurrenceBoundCable=[](const Feature& feature){
        if(feature.type!=FeatureType::CableRoute)return false;
        std::function<bool(const arkjson::Value&)> contains=[&](const arkjson::Value& v){if(v.t==arkjson::Value::Obj){if(v.find("node"))return true;for(const auto& item:v.obj)if(contains(item.second))return true;}if(v.t==arkjson::Value::Arr)for(const auto& child:v.arr)if(contains(child))return true;return false;};return contains(feature.nativeSpec);
    };
    auto scopedContext=[&](const Feature& feature,const std::string& own){
        std::string context;std::set<std::string> included;bool changed=true;
        while(changed){changed=false;for(const char* kind:{"sketches","planes"})if(const auto* rows=authored.find(kind))for(const auto& row:rows->arr){
            const auto* name=row.find("name");if(!name||name->str.empty())continue;const std::string key=std::string(kind)+":"+name->str;const auto quoted=arkjson::Value::makeStr(name->str).dump();const auto reference=quoted.substr(1,quoted.size()-2);
            if(!included.count(key)&&(geometricSupports||own.find(reference)!=std::string::npos||context.find(reference)!=std::string::npos)){included.insert(key);context+=row.dump();changed=true;}
        }}
        // Frame mass/stock reports consume material data; ordinary solid geometry
        // does not depend on appearance, BOM or unrelated material declarations.
        if(feature.type==FeatureType::ConstructionFrame)if(const auto* m=authored.find("materials"))context+=m->dump();
        if(instanceProjection||occurrenceBoundCable(feature))for(const char* kind:{"assembly","mates","drag_chains"/*092A: they pose link occurrences*/})if(const auto* v=authored.find(kind))context+=v->dump();
        return context;
    };
    std::unordered_map<u64,EvaluationCacheEntry> nextCache;
    std::unordered_map<u64,std::string> keys;
    std::string upstream;
    size_t featureIndex=0;recomputeReused=0;recomputeEvaluated=0;
    lastResults.clear();
    evalBodies.clear();
    refreshParams();
    std::string manufacturingError;
    if(!validateManufacturingRoutes(*this,manufacturingError))parameterError=manufacturingError;
    if(parameterError.empty())try{validateNativeComponentCustody(*this);}catch(const std::exception& error){parameterError=error.what();}
    ExprEnv env=buildEnv();
    for(auto& ns:sketches){
        for(auto& entity:ns.sk.ents)if(entity.kind==SketchEnt::Project){entity.projectionBrep.clear();entity.projectionSamples.clear();entity.projectionLength=0;entity.dof.clear();entity.expressions.clear();entity.segments.clear();}
        if(deferredSketch(*this,ns)){ns.error.clear();ns.residual=0;continue;}
        evaluateSketch(ns,env);
    }
    std::vector<Body> work;
    evaluatingBodies=&work;
    struct EvaluationScope {Document& doc;~EvaluationScope(){doc.evaluatingBodies=nullptr;}} evaluationScope{*this};
    // Sketch-only associations can resolve before the first feature. Feature-backed
    // sources remain waiting until their producer crosses the publication boundary.
    DrivenSketchRefresh drivenSketches(*this);drivenSketches.refresh(false);
    std::vector<bool> explicitInputs;for(const auto& f:features)explicitInputs.push_back(explicitDependencies(f));
    const auto hardware=probeResourceHardware071D();const auto resourceOverrides=resourceOverrides071D();

    parallelFeatures=0;peakParallelFeatures=0;dependencyEdges=0;parallelContextFeaturesCopied=0;
    std::unordered_map<u64,size_t> indices;for(size_t i=0;i<features.size();++i)indices[features[i].id]=i;
    std::vector<std::vector<size_t>> dependencies(features.size());
    std::vector<std::string> authoringDependencyErrors(features.size());
    std::vector<bool> placementSensitive(features.size(),true);
    std::vector<ScopedExtrusionSources073B> scopedSources(features.size());
    // 084A: pool-eligible saved-sketch extrusions and the exact named closure
    // their worker snapshot copies. Their cache keys are unchanged.
    std::vector<bool> staticExtrusions(features.size(),false);std::vector<std::set<std::string>> staticClosures(features.size());
    for(size_t i=0;i<features.size();++i){
        if(activeFeatures[i]&&!features[i].suppressed)try{
            AuthoringSources sources(*this);sources.collect(features[i]);if(sources.named)explicitInputs[i]=false;
            // Native solids read occurrence poses through native.instances or
            // projected resources. A local saved sketch does not read assembly
            // placement. Keep the serial/upstream barrier and named-resource
            // keys, but do not regenerate that solid for a rigid mate movement.
            // Other feature families and geometric supports remain conservative.
            if(features[i].type==FeatureType::NativeSolid&&!sources.occurrences&&!instanceProjection&&!geometricSupports)placementSensitive[i]=false;
            for(u64 source:sources.features)if(std::find(features[i].inputs.begin(),features[i].inputs.end(),source)==features[i].inputs.end())explicitInputs[i]=false;
            for(u64 source:sources.features){const auto found=indices.find(source);if(found==indices.end()||found->second>=i)throw std::runtime_error("Forward or cyclic associative feature dependency: "+features[i].name+" -> "+std::to_string(source));}
            if(!explicitInputs[i]&&staticSketchExtrusion084A(*this,features[i],sources)){staticExtrusions[i]=true;staticClosures[i]=sources.done;}
            if(scopedProducerDependencies074B(features[i])){
                bool audited=!sources.occurrences||addSimpleAssemblyPoseSources073B(*this,sources);
                // A future endpoint with an origin-only mate can be legitimate;
                // it cannot enter this earlier feature's generation key yet.
                // Fall back instead of introducing a new authoring rejection.
                if(audited)for(u64 source:sources.features){const auto found=indices.find(source);if(found==indices.end()||found->second>=i){audited=false;break;}}
                if(audited){auto& scope=scopedSources[i];scope.audited=true;scope.occurrences=sources.occurrences;scope.features=std::move(sources.features);scope.named=std::move(sources.done);}
            }
        }catch(const std::exception& error){authoringDependencyErrors[i]=error.what();explicitInputs[i]=false;staticExtrusions[i]=false;staticClosures[i].clear();}
        for(u64 input:features[i].inputs){auto found=indices.find(input);if(found==indices.end()||found->second>=i){explicitInputs[i]=false;continue;}dependencies[i].push_back(found->second);}
        // A static extrusion has no input body and no history-order read.
        if(!explicitInputs[i]&&!staticExtrusions[i]){dependencies[i].clear();for(size_t j=0;j<i;++j)dependencies[i].push_back(j);}
        dependencyEdges+=dependencies[i].size();
    }
    auto poolEligible=[&](size_t i){return explicitInputs[i]||staticExtrusions[i];};
    schedulerDiagnostics070A.staticSketchExtrusions084A=std::count(staticExtrusions.begin(),staticExtrusions.end(),true);
    std::vector<EvaluationFingerprints> plannedFingerprints(features.size());
    std::vector<std::vector<std::string>> plannedReasons(features.size());
    // Each definition is independent. Emit the same ordered JSON used by cache
    // keys without cloning a feature's native recipe or its mesh arrays.
    const auto& authoredFeatures=authored.find("features")->arr;
    std::vector<std::string> definitions(features.size());
    parallel_for(0,static_cast<i64>(features.size()),32,[&](i64 begin,i64 end){
        for(i64 row=begin;row<end;++row){
            const auto index=static_cast<size_t>(row);
            if(!activeFeatures[index])continue;
            auto& out=definitions[index];
            out.push_back('{');
            for(const auto& [name,value]:authoredFeatures[index].obj){
                if(name=="appearance" || name=="part")continue;
                if(out.size()>1)out.push_back(',');
                arkjson::Value::quote(out,name);
                out.push_back(':');
                // 089E: an immutable scan payload is keyed by its declared digest
                // and channel sizes, which evaluation verifies against the bytes.
                // Parameter-name scans never walk megabytes of base64 text.
                if(name=="scan"&&features[index].type==FeatureType::ScanMesh)scanPackageSummary(value).write(out);
                else value.write(out);
            }
            out.push_back('}');
        }
    });
    std::string tessellationTokens;
    for(double n:{tessOpt.tol,tessOpt.maxEdge,tessOpt.minAngleDeg,static_cast<double>(tessOpt.maxLevels)})
        tessellationTokens+=':'+arkjson::Value::makeNum(n).dump();
    const auto tessellationDigest=iterationSha256(tessellationTokens);
    std::vector<std::string> parameterTokensByIndex;
    parameterTokensByIndex.reserve(params.size());
    for(const auto& param:params)
        parameterTokensByIndex.push_back(param.name+"="+arkjson::Value::makeNum(param.value).dump());
    auto keyFor=[&](size_t index){
        const auto& f=features[index];
        // A feature that survived semantic source discovery cannot read named
        // sketches/datums/occurrences. Unrelated global projected geometry must
        // not add those resources to this feature's otherwise explicit key.
        const auto& scope=scopedSources[index];const auto own=std::move(definitions[index]);std::string context;
        if(scope.audited){
            for(const auto& kind:std::initializer_list<std::pair<const char*,const char*>>{{"sketches","sketch:"},{"planes","datum:"}})if(const auto* rows=authored.find(kind.first))for(const auto& row:rows->arr){const auto* name=row.find("name");if(name&&scope.named.count(std::string(kind.second)+name->str))context+=row.dump();}
            // World-projected profiles retain all authored assembly/mate context.
            // A projection elsewhere in the drawing cannot contaminate a local
            // profile's key. Unknown producer families retain the old fallback.
            if(scope.occurrences)for(const char* kind:{"assembly","mates","drag_chains"})if(const auto* value=authored.find(kind))context+=value->dump();
        }else if(!explicitInputs[index])context=scopedContext(f,own);
        std::string dependenciesText=own+context,key=(scope.audited?"scoped-producer-074b:":"")+dependenciesText,parameterTokens,dependencyTokens,extraContext;
        for(size_t p=0;p<params.size();++p){
            const auto& param=params[p];
            if(param.name.empty())continue;size_t pos=0;bool used=false;
            while((pos=dependenciesText.find(param.name,pos))!=std::string::npos){auto ident=[](char c){return std::isalnum((unsigned char)c)||c=='_';};if((pos==0||!ident(dependenciesText[pos-1]))&&(pos+param.name.size()==dependenciesText.size()||!ident(dependenciesText[pos+param.name.size()]))){used=true;break;}pos+=param.name.size();}
            // Authored sheet programs receive the complete environment in their
            // producer request/report. Keep that contract conservative while
            // removing unrelated geometry and sketch dependencies.
            if(used||(f.type==FeatureType::SheetMetal&&f.nativeSpec.find("base"))){const auto& token=parameterTokensByIndex[p];key+=token;parameterTokens+=token;}
        }
        if(scope.audited){for(u64 input:scope.features){key+=keys[input];dependencyTokens+=keys[input];}}
        else {if(!explicitInputs[index]){key+=upstream;dependencyTokens+=upstream;if(placementSensitive[index])for(const char* name:{"assembly","mates","drag_chains"})if(auto value=authored.find(name)){const auto token=value->dump();key+=token;extraContext+=token;}if(geometricSupports)for(const auto& token:parameterTokensByIndex){key+=token;parameterTokens+=token;}}for(u64 input:f.inputs){key+=keys[input];dependencyTokens+=keys[input];}}
        key+=tessellationTokens;
        const auto previous=evaluationCache.find(f.id);auto& reasons=plannedReasons[index];
        if(previous!=evaluationCache.end()&&previous->second.key==key){reasons.push_back("cache_reused");return key;}
        auto& parts=plannedFingerprints[index];parts.definition=iterationSha256(own);parts.context=iterationSha256(context+extraContext);parts.parameters=iterationSha256(parameterTokens);parts.dependencies=iterationSha256(dependencyTokens);parts.tessellation=tessellationDigest;
        if(previous==evaluationCache.end())reasons.push_back("first_evaluation");
        else{const auto& old=previous->second.fingerprints;if(old.definition.empty())reasons.push_back("cache_key_changed");else{
            if(parts.definition!=old.definition)reasons.push_back("definition_changed");if(parts.context!=old.context)reasons.push_back("named_context_changed");if(parts.parameters!=old.parameters)reasons.push_back("parameter_changed");if(parts.dependencies!=old.dependencies)reasons.push_back("dependency_changed");if(parts.tessellation!=old.tessellation)reasons.push_back("tessellation_changed");if(reasons.empty())reasons.push_back("cache_key_changed");}}
        return key;
    };
    std::vector<std::string> plannedKeys(features.size());std::vector<u64> plannedGenerations(features.size());
    for(size_t i=0;i<features.size();++i){if(!activeFeatures[i])continue;plannedKeys[i]=keyFor(i);auto old=evaluationCache.find(features[i].id);plannedGenerations[i]=old!=evaluationCache.end()&&old->second.key==plannedKeys[i]?old->second.generation:++evaluationGeneration;if(!features[i].suppressed){keys[features[i].id]=std::to_string(features[i].id)+":"+std::to_string(plannedGenerations[i])+";";upstream+=keys[features[i].id];}}
    // Size the active worker allowance from real dirty audited work, not the
    // number of cached or inactive rows retained in document history.
    size_t eligible=0,parallelWidth=0;std::vector<bool> dirtyGeometry(features.size(),false);std::vector<size_t> dirtyLevel(features.size(),0),levelWidths;
    if(parameterError.empty())for(size_t i=0;i<features.size();++i){
        const auto previous=evaluationCache.find(features[i].id);
        if(!activeFeatures[i]||features[i].suppressed||(previous!=evaluationCache.end()&&previous->second.key==plannedKeys[i]))continue;
        if(!authoringDependencyErrors[i].empty()||!featureParameterError(features[i],env).empty())continue;
        dirtyGeometry[i]=true;if(poolEligible(i))++eligible;
        for(size_t dependency:dependencies[i])if(dirtyGeometry[dependency])dirtyLevel[i]=std::max(dirtyLevel[i],dirtyLevel[dependency]+1);
        if(levelWidths.size()<=dirtyLevel[i])levelWidths.resize(dirtyLevel[i]+1);
        parallelWidth=std::max(parallelWidth,++levelWidths[dirtyLevel[i]]);
    }
    // A linear-time conservative layer-width estimate preserves native CPU
    // allowance for a few deep chains, while allowing later fan-outs to use
    // more workers. It is not an optimal maximum-antichain calculation.
    // A published mate source cannot change later in this recompute. Basic
    // pattern transforms read only the fixed parameter environment. Other
    // occurrence-dependent producers retain their existing ordered path.
    std::set<u64> cableSupports;
    std::vector<size_t> cableCandidates;
    std::vector<bool> dirtyCables(features.size(),false);
    // Linear/circular slots, skipped indices and carry frames read only the
    // immutable assembly recipe. Source-driven patterns can read changing bodies.
    const bool bodyDrivenPattern=std::any_of(assembly.begin(),assembly.end(),[](const auto& node){
        return node.pattern.active&&((node.pattern.type!="linear"&&node.pattern.type!="circular")||!node.pattern.source.isNull());
    });
    const bool hasFollowers=!dragChains.isNull()&&(dragChains.t!=arkjson::Value::Arr||!dragChains.arr.empty());
    const bool simpleCableRig=!hasFollowers&&!bodyDrivenPattern;
    if(!simpleCableRig)OpenPhase084A(hasFollowers?"recompute.cable_gate_drag_chain":"recompute.cable_gate_pattern_source").stop();
    if(simpleCableRig){
        // The general cache key deliberately over-approximates node references.
        // The sweep shortcut requires an actual coordinate/obstacle binding.
        auto hasBoundCoordinate=[](const Feature& feature){
            if(feature.type!=FeatureType::CableRoute)return false;
            const auto& spec=feature.nativeSpec;
            for(const char* key:{"start","end"})if(const auto* value=spec.find(key);value&&value->find("node"))return true;
            for(const char* key:{"waypoints","obstacles"})if(const auto* list=spec.find(key);list&&list->t==arkjson::Value::Arr)
                for(const auto& item:list->arr)if(item.find("node"))return true;
            return false;
        };
        std::unordered_map<u64,u64> nodeFeatures;
        for(const auto& node:assembly)nodeFeatures.emplace(node.id,node.feature);
        bool supported=true;
        auto needSupport=[&](u64 id,const std::string& reference){
            const auto found=nodeFeatures.find(id);
            if(found==nodeFeatures.end()||!found->second)supported=false;
            else if(!builtinAssemblyReferenceFrame(reference))cableSupports.insert(found->second);
        };
        for(const auto& mate:mates){needSupport(mate.a,mate.reference_a);needSupport(mate.b,mate.reference_b);}
        if(supported)for(size_t i=0;i<features.size();++i){
            const auto previous=evaluationCache.find(features[i].id);
            if(dirtyGeometry[i]&&hasBoundCoordinate(features[i])&&previous!=evaluationCache.end()&&previous->second.body&&
               std::all_of(cableSupports.begin(),cableSupports.end(),[&](u64 id){auto it=indices.find(id);return it!=indices.end()&&it->second<i;})){
                dirtyCables[i]=true;cableCandidates.push_back(i);
            }
        }
        eligible+=cableCandidates.size();
        parallelWidth=std::max(parallelWidth,cableCandidates.size());
    }
    const auto resourcePolicy=selectResourcePolicy071D(hardware,resourceOverrides,eligible,0,parallelWidth);
    schedulerDiagnostics070A.resourcePolicy=resourcePolicy;schedulerDiagnostics070A.minimumPayloadLimitBytes=resourcePolicy.payloadLimitBytes;
    featureWorkers=resourcePolicy.featureWorkers;nativeThreadsPerWorker=resourcePolicy.nativeThreadsPerWorker;
    NativeBudgetScope ownerBudget(nativeThreadsPerWorker);
    upstream.clear();
    struct Evaluation {Body body;FeatureResult result;};
    struct Activity {std::atomic<unsigned> active{0},peak{0};void enter(){unsigned n=++active,old=peak.load();while(n>old&&!peak.compare_exchange_weak(old,n)){};}void leave(){--active;}};
    auto activity=std::make_shared<Activity>();
    std::vector<std::future<Evaluation>> jobs(features.size());std::vector<bool> published(features.size(),false);size_t outstanding=0,outstandingBytes=0;std::vector<size_t> jobBytes(features.size(),0);
    auto ownerNativeAllowance=[&](){const unsigned allowance=outstanding==0?resourcePolicy.ownerNativeThreads:nativeThreadsPerWorker;schedulerDiagnostics070A.peakOwnerNativeThreads=std::max(schedulerDiagnostics070A.peakOwnerNativeThreads,allowance);return allowance;};
    std::vector<std::unique_ptr<Evaluation>> completed(features.size());
    // Charge copied ownership and bounded request working copies, not every
    // unrelated feature/image in the document for every scheduled operation.
    const auto authoredBytes=[&](const char* name){const auto* value=authored.find(name);return value?valueMemory(*value):size_t(0);};
    const size_t environmentBytes=2*authoredBytes("params");
    const size_t materialBytes=2*authoredBytes("materials");
    std::vector<size_t> snapshotBytes(features.size(),0);
    auto snapshotCharge=[&](size_t i){
        if(snapshotBytes[i])return snapshotBytes[i];
        size_t bytes=sizeof(Document)+sizeof(Evaluation)+environmentBytes+sizeof(Feature)+2*valueMemory(authored.find("features")->arr[i]);
        if(!isMeshModelFeature(features[i].type)){
            std::set<size_t> ancestors;std::function<void(size_t)> include=[&](size_t index){if(!ancestors.insert(index).second)return;for(u64 id:features[index].inputs){const auto source=indices.find(id);if(source!=indices.end())include(source->second);}};include(i);
            bytes+=materialBytes;for(size_t index:ancestors)bytes+=sizeof(Feature)+2*valueMemory(authored.find("features")->arr[index]);
        }
        // 084A: copied solved sketch and datum rows of a static extrusion.
        if(staticExtrusions[i])for(const auto& kind:std::initializer_list<std::pair<const char*,const char*>>{{"sketches","sketch:"},{"planes","datum:"}})if(const auto* rows=authored.find(kind.first))for(const auto& row:rows->arr){const auto* name=row.find("name");if(name&&name->t==arkjson::Value::Str&&staticClosures[i].count(std::string(kind.second)+name->str))bytes+=(kind.first[0]=='s'?sizeof(NamedSketch):sizeof(DatumPlane))+2*valueMemory(row);}
        snapshotBytes[i]=bytes;return bytes;
    };
    const size_t payloadBudget=static_cast<size_t>(std::min<std::uint64_t>(resourcePolicy.payloadLimitBytes,std::numeric_limits<size_t>::max()));
    struct Drain {std::vector<std::future<Evaluation>>& jobs;~Drain(){for(auto& job:jobs)if(job.valid())job.wait();}} drain{jobs};
    // Only dirty audited operations enter the frontier. Ready cache entries are
    // inputs immediately, as before; a newly evaluated input releases its actual
    // consumers once, on completion or ordered publication. Cached history rows
    // no longer scan every later feature looking for hypothetical work.
    std::set<size_t> readyWorkers,runningJobs;
    std::vector<bool> availableInputs(features.size(),false);
    std::vector<size_t> missingInputs(features.size(),0),workIndices(features.size(),features.size());
    std::vector<std::vector<size_t>> waitingConsumers(features.size());
    for(size_t i=0;i<features.size();++i){
        const auto cached=evaluationCache.find(features[i].id);
        availableInputs[i]=activeFeatures[i]&&!features[i].suppressed&&authoringDependencyErrors[i].empty()&&cached!=evaluationCache.end()&&cached->second.key==plannedKeys[i];
    }
    if(featureWorkers>=2&&parameterError.empty())for(size_t i=0;i<features.size();++i){
        if(!activeFeatures[i]||features[i].suppressed||!poolEligible(i)||availableInputs[i]||!authoringDependencyErrors[i].empty()||!featureParameterError(features[i],env).empty())continue;
        ++schedulerDiagnostics070A.dirtyCandidates;
        for(size_t dependency:dependencies[i])if(!availableInputs[dependency]){++missingInputs[i];waitingConsumers[dependency].push_back(i);}
        if(!missingInputs[i])readyWorkers.insert(i);
    }
    auto releaseInput=[&](size_t index){
        if(availableInputs[index])return;availableInputs[index]=true;
        for(size_t consumer:waitingConsumers[index]){
            ++schedulerDiagnostics070A.dependencyWakeups;
            if(--missingInputs[consumer]==0&&!published[consumer])readyWorkers.insert(consumer);
        }
    };
    auto harvest=[&](){
        for(auto it=runningJobs.begin();it!=runningJobs.end();){const size_t i=*it;++schedulerDiagnostics070A.harvestChecks;
            if(jobs[i].wait_for(std::chrono::milliseconds(0))!=std::future_status::ready){++it;continue;}
            completed[i]=std::make_unique<Evaluation>(jobs[i].get());
            const auto& body=completed[i]->body;size_t retained=sizeof(Evaluation)+body.faces.size()*sizeof(Face)+valueMemory(body.nativeData);
            retained+=body.baked.allocationAllowance(&body.nativeData);
            const size_t charge=std::max(jobBytes[i],retained);outstandingBytes+=charge-jobBytes[i];jobBytes[i]=charge;
            schedulerDiagnostics070A.peakAdmittedPayloadBytes=std::max<std::uint64_t>(schedulerDiagnostics070A.peakAdmittedPayloadBytes,outstandingBytes);
            it=runningJobs.erase(it);
            if(completed[i]->result.ok&&(!body.faces.empty()||body.baked))releaseInput(i);
            // Finished outputs keep their measured charge until publication.
            // 084A: they no longer keep a running worker slot. The snapshot
            // admission allowance (outstandingBytes against the live payload
            // limit) is what bounds a queue of completed, unpublished geometry;
            // previously the slot also capped look-ahead at featureWorkers rows.
        }
        schedulerDiagnostics070A.peakUnpublishedResults084A=std::max(schedulerDiagnostics070A.peakUnpublishedResults084A,outstanding-runningJobs.size());
    };
    auto inputBody=[&](u64 id)->const Body*{
        ++schedulerDiagnostics070A.inputLookups;
        auto found=indices.find(id);if(found==indices.end()||!activeFeatures[found->second]||features[found->second].suppressed)return nullptr;size_t index=found->second;
        if(workIndices[index]!=features.size())return &work[workIndices[index]];
        if(completed[index])return completed[index]->result.ok?&completed[index]->body:nullptr;
        auto cached=evaluationCache.find(id);if(cached!=evaluationCache.end()&&cached->second.key==plannedKeys[index])return cached->second.body.get();return nullptr;
    };
    // An unpublished feature whose audited explicit inputs are all evaluated
    // may run on the pool. bytes receives its input charge for the budget.
    auto workerReady=[&](size_t i,size_t& bytes,bool& retry){
        ++schedulerDiagnostics070A.readinessChecks;retry=false;
        if(!activeFeatures[i])return false;
        // Only owned, audited explicit-input jobs and static saved-sketch
        // extrusions cross owner-only rows. Other named sketch/datum/occurrence
        // consumers stay on the owner thread.
        if(!poolEligible(i)||jobs[i].valid()||completed[i]||published[i])return false;
        bool ready=true;for(size_t dependency:dependencies[i])ready&=inputBody(features[dependency].id)!=nullptr;if(!ready)return false;
        for(u64 id:features[i].inputs){
            const Body* body=inputBody(id);if(!body)return false;
            // Mesh workers copy an already evaluated triangle payload. Keep
            // lazy analytic tessellation on the owner thread until audited.
            if(isMeshModelFeature(features[i].type)){ready&=body->baked&&body->baked.triangleCount();continue;}
            if(!body->nativeData.find("brep_base64")){auto source=indices.find(id);if(source==indices.end())ready=false;else{auto type=features[source->second].type;ready&=type==FeatureType::Box||type==FeatureType::Cylinder||type==FeatureType::Sphere||type==FeatureType::Cone||type==FeatureType::Torus;}}
        }
        if(!ready)return false;
        const auto& key=plannedKeys[i];auto cached=evaluationCache.find(features[i].id);if(cached!=evaluationCache.end()&&cached->second.key==key)return false;
        bytes=snapshotCharge(i);for(u64 id:features[i].inputs){const auto* body=inputBody(id);bytes+=sizeof(Body)+body->faces.size()*sizeof(Face)+body->profile.segs.size()*sizeof(ProfileSeg);for(const auto& face:body->faces){bytes+=face.role.size()+face.loops.size()*sizeof(TrimLoop);for(const auto& loop:face.loops)bytes+=loop.uv.size()*sizeof(Vec2);}for(const auto& hole:body->prismHoles)bytes+=sizeof(hole)+hole.size()*sizeof(Vec2);
            // NativePayload/MeshSnapshot copies share immutable storage. Native
            // requests still materialize B-rep/topology strings/trees, and mesh
            // operators allocate output channels; retain working-copy charges.
            if(isMeshModelFeature(features[i].type)){if(body->baked)bytes+=2*body->baked.allocationAllowance(&body->nativeData);}
            else for(const char* key:{"brep_base64","topology"})if(const auto* value=body->nativeData.find(key))bytes+=3*valueMemory(*value);
        }
        if(bytes>payloadBudget)return false;
        // A running operation is not cancelled to reclaim memory. Tighten new
        // snapshot admission when live available RAM falls; the per-pass worker
        // allowance stays fixed until the next recompute boundary.
        const auto livePolicy=selectResourcePolicy071D(probeResourceHardware071D(),resourceOverrides,eligible,0,parallelWidth);
        const auto liveLimit=static_cast<size_t>(std::min<std::uint64_t>(payloadBudget,livePolicy.payloadLimitBytes));
        schedulerDiagnostics070A.minimumPayloadLimitBytes=std::min<std::uint64_t>(schedulerDiagnostics070A.minimumPayloadLimitBytes,liveLimit);
        if(bytes>liveLimit){retry=true;return false;}
        retry=outstandingBytes>liveLimit-bytes;return !retry;
    };
    auto launch=[&](size_t i,size_t bytes,const std::shared_ptr<std::packaged_task<Evaluation()>>& task){
        auto future=task->get_future();
        ThreadPool::get().submit([task]{(*task)();});
        jobs[i]=std::move(future);++outstanding;++parallelFeatures;jobBytes[i]=bytes;outstandingBytes+=bytes;
        readyWorkers.erase(i);runningJobs.insert(i);
        schedulerDiagnostics070A.peakRunningJobs=std::max(schedulerDiagnostics070A.peakRunningJobs,runningJobs.size());
        schedulerDiagnostics070A.peakAdmittedPayloadBytes=std::max<std::uint64_t>(schedulerDiagnostics070A.peakAdmittedPayloadBytes,outstandingBytes);
    };
    auto dispatch=[&](size_t i,size_t bytes){
        {
            // A task owns all mutable evaluation context. Shared cache bodies are
            // immutable; lazy native promotion changes only these input copies.
            Document snapshot;
            // Audited tasks cannot consume named sketches/datums/occurrences.
            // Retain the complete explicit ancestor recipes (native promotion
            // may inspect them), rather than copying every unrelated feature
            // once for each scheduled task. Preserve original history order.
            if(!isMeshModelFeature(features[i].type)){
                std::set<size_t> contextFeatures;
                std::function<void(size_t)> includeSource=[&](size_t index){if(!contextFeatures.insert(index).second)return;for(u64 id:features[index].inputs){auto source=indices.find(id);if(source!=indices.end())includeSource(source->second);}};
                includeSource(i);snapshot.features.reserve(contextFeatures.size());
                for(size_t index:contextFeatures)snapshot.features.push_back(features[index]);
                snapshot.params=params;snapshot.materials=materials;
                // 084A: exact copies of the solved sketch and its datum chain,
                // in document order; these rows cannot change during the pass.
                if(staticExtrusions[i]){
                    for(const auto& sketch:sketches)if(staticClosures[i].count("sketch:"+sketch.name))snapshot.sketches.push_back(sketch);
                    for(const auto& plane:planes)if(staticClosures[i].count("datum:"+plane.name))snapshot.planes.push_back(plane);
                }
            }
            // Mesh evaluation has no Document access: its exact authored mesh,
            // input payloads and captured expression environment are sufficient.
            // Do not clone a long ancestor recipe chain merely to move vertices.
            parallelContextFeaturesCopied+=snapshot.features.size();
            snapshot.tessOpt=tessOpt;
            std::vector<Body> inputs;for(u64 id:features[i].inputs)inputs.push_back(*inputBody(id));
            const Feature feature=features[i];const unsigned nativeBudget=nativeThreadsPerWorker;
            auto task=std::make_shared<std::packaged_task<Evaluation()>>([snapshot=std::move(snapshot),inputs=std::move(inputs),feature,env,nativeBudget,activity,deferDisplay=consumedDisplays.count(feature.id)!=0,pending=pendingNativeGeometry,requestControl=captureNativeRequestControl()]()mutable{
                NativeRequestControlScope requestScope(std::move(requestControl.cancelled),requestControl.limitMs);
                NativeFailureAdviceScope advice(requestControl.failureAdvice);
                NativeDocumentResultScope nativeResults(std::move(pending));
                NativeBudgetScope budget(nativeBudget);Evaluation value;value.result.id=feature.id;double started=nowMs();activity->enter();
                try{value.result.error=featureParameterError(feature,env);value.result.ok=value.result.error.empty();if(value.result.ok){snapshot.evaluatingBodies=&inputs;value.body=evalFeatureBody(feature,env,snapshot,inputs,value.result,snapshot.tessOpt,deferDisplay);value.body.id=feature.id;}}catch(const std::exception& e){value.result.ok=false;value.result.error=e.what();}
                activity->leave();value.result.ms=nowMs()-started;return value;
            });
            launch(i,bytes,task);
            if(staticExtrusions[i])++schedulerDiagnostics070A.staticSketchExtrusionJobs084A;
            schedulerDiagnostics070A.largestJobSnapshotBytes=std::max<std::uint64_t>(schedulerDiagnostics070A.largestJobSnapshotBytes,snapshotBytes[i]);
            for(u64 id:features[i].inputs){const auto* body=inputBody(id);schedulerDiagnostics070A.sharedInputBytesReferenced+=body->nativeData.allocatedBytes();schedulerDiagnostics070A.sharedInputBytesReferenced+=body->baked.allocationAllowance(&body->nativeData);}
        }
    };
    std::vector<AssemblyPlacement> cablePose;
    bool cablePoseReady=false;
    auto hasPublishedBody=[&](u64 id){
        const auto via=indices.find(id);
        return via!=indices.end()&&workIndices[via->second]<work.size();
    };
    auto startCableSweeps=[&](size_t current){
        if(!dirtyCables[current]||jobs[current].valid()||completed[current])return;
        if(!cablePoseReady){
            for(u64 support:cableSupports)if(!hasPublishedBody(support)){OpenPhase084A("recompute.cable_gate_unpublished_mate_source").stop();return;}
            OpenPhase084A phase("recompute.cable_pose");
            std::string poseError;
            if(!resolveAssembly(*this,cablePose,poseError))return; // preserve the normal ordered rejection
            cablePoseReady=true;
            ++schedulerDiagnostics070A.cablePoseSolves;
        }
        if(featureWorkers<2)return;
        const auto livePolicy=selectResourcePolicy071D(probeResourceHardware071D(),resourceOverrides,eligible,0,parallelWidth);
        const auto limit=std::min<std::uint64_t>(livePolicy.payloadLimitBytes,payloadBudget);
        const auto workerLimit=std::min(featureWorkers,livePolicy.featureWorkers);
        schedulerDiagnostics070A.minimumPayloadLimitBytes=std::min(schedulerDiagnostics070A.minimumPayloadLimitBytes,limit);
        for(size_t i:cableCandidates){
            if(runningJobs.size()>=workerLimit)break;
            if(i<current||jobs[i].valid()||completed[i]||
               !std::all_of(features[i].inputs.begin(),features[i].inputs.end(),hasPublishedBody))continue;
            const auto& prior=*evaluationCache.at(features[i].id).body;
            // Each worker owns a normalized request. Charge the previous producer output,
            // including its full JSON expansion, before admitting another independent sweep.
            const auto estimate=sizeof(Evaluation)+environmentBytes+2*valueMemory(authoredFeatures[i])+
                                prior.nativeData.maximumRetainedBytes()+prior.baked.allocationAllowance(&prior.nativeData);
            if(estimate>limit||outstandingBytes>limit-estimate)continue;
            Feature resolved=features[i];
            try{
                OpenPhase084A phase("recompute.bind_cable");
                resolved.nativeSpec=resolveCableBindings031B(features[i],env,*this,&cablePose);
            }catch(const std::exception&){continue;} // the owner handles the same error at its history row
            const auto charge=std::max<std::uint64_t>(estimate,environmentBytes+2*valueMemory(resolved.nativeSpec));
            if(charge>limit||outstandingBytes>limit-charge)continue;
            const auto nativeBudget=nativeThreadsPerWorker;
            auto calculation=std::make_shared<std::packaged_task<Evaluation()>>(
                [resolved=std::move(resolved),env,nativeBudget,activity,pending=pendingNativeGeometry,control=captureNativeRequestControl()]()mutable{
                    NativeRequestControlScope request(std::move(control.cancelled),control.limitMs);
                    NativeFailureAdviceScope advice(control.failureAdvice);
                    NativeDocumentResultScope nativeResults(std::move(pending));
                    NativeBudgetScope budget(nativeBudget);
                    Evaluation value;value.result.id=resolved.id;const auto started=nowMs();
                    activity->enter();
                    try{
                        OpenPhase084A timing("recompute.cable_sweep");
                        value.body=evaluateResolvedCableFeature(resolved,env);value.body.id=resolved.id;
                        value.result.ok=true;value.result.tris=value.body.baked.triangleCount();
                    }catch(const std::exception& error){value.result.ok=false;value.result.error=error.what();}
                    activity->leave();value.result.ms=nowMs()-started;return value;
                });
            launch(i,static_cast<size_t>(charge),calculation);
            ++schedulerDiagnostics070A.boundCableJobs;
        }
    };
    // While the owner waits for a pool job it evaluates nothing itself, so
    // every feature worker may be busy; otherwise one slot stays the owner's.
    auto schedule=[&](size_t current,bool ownerWaiting){
        if(featureWorkers<2||!parameterError.empty())return;
        harvest();
        for(auto it=readyWorkers.upper_bound(current);it!=readyWorkers.end()&&runningJobs.size()<(ownerWaiting?featureWorkers:featureWorkers-1);){
            const size_t i=*it++;size_t bytes=0;bool retry=false;
            if(workerReady(i,bytes,retry))dispatch(i,bytes);
            else if(!retry)readyWorkers.erase(i); // owner-only input or oversized snapshot, never silently dropped
            // 084A: admission is full; earlier rows keep priority and later
            // ready rows are not rechecked on every poll until memory frees.
            else break;
        }
    };
    for(auto&f:features){
        const size_t index=featureIndex++;
        if(!activeFeatures[index]){FeatureResult inactive;inactive.id=f.id;lastResults.push_back(inactive);continue;}
        schedule(index,false);std::string cacheKey=plannedKeys[index];
        FeatureResult fr; fr.id=f.id;
        const auto previousCache=evaluationCache.find(f.id);const bool cachedFeature=previousCache!=evaluationCache.end()&&previousCache->second.key==cacheKey;
        evaluationProgress(f.id,f.name,index,features.size(),false,cachedFeature);
        f64 tf=nowMs();
        if(f.suppressed){
            fr.ok=true;fr.ms=nowMs()-tf;lastResults.push_back(fr);drivenSketches.refresh(false);continue;
        }
        bool blocked=false;
        for(u64 input:f.inputs){if(const Feature* source=find(input);source&&source->suppressed){fr.ok=false;fr.error="source feature is suppressed";blocked=true;break;}}
        if(blocked){fr.ms=nowMs()-tf;lastResults.push_back(std::move(fr));drivenSketches.refresh(false);continue;}
        fr.error=!authoringDependencyErrors[index].empty()?authoringDependencyErrors[index]:parameterError.empty()?featureParameterError(f,env):parameterError;
        fr.ok=fr.error.empty();
        if(fr.ok)startCableSweeps(index);
        // An audited feature of the owner's own runs on the pool as well, and
        // the owner keeps dispatching later ready features whenever a job
        // finishes instead of blocking all scheduling while it evaluates.
        // Publication below still follows document order.
        if(fr.ok&&!cachedFeature&&featureWorkers>=2&&parameterError.empty()&&!completed[index]&&!jobs[index].valid()&&runningJobs.size()<featureWorkers&&(!runningJobs.empty()||readyWorkers.upper_bound(index)!=readyWorkers.end())){size_t bytes=0;bool retry=false;if(workerReady(index,bytes,retry))dispatch(index,bytes);}
        while(fr.ok&&!completed[index]&&jobs[index].valid()&&jobs[index].wait_for(std::chrono::milliseconds(2))!=std::future_status::ready)schedule(index,true);
        Body b;bool measuredByWorker=false;
        try{if(fr.ok){auto cached=evaluationCache.find(f.id);if(cached!=evaluationCache.end()&&cached->second.key==cacheKey){b=*cached->second.body;fr.tris=cached->second.tris;++recomputeReused;}else if(completed[index]){b=std::move(completed[index]->body);fr=std::move(completed[index]->result);measuredByWorker=true;completed[index].reset();--outstanding;outstandingBytes-=jobBytes[index];++recomputeEvaluated;}else if(jobs[index].valid()){auto value=jobs[index].get();runningJobs.erase(index);--outstanding;outstandingBytes-=jobBytes[index];b=std::move(value.body);fr=std::move(value.result);measuredByWorker=true;++recomputeEvaluated;}else{OuterParallelScope nested(outstanding>0);NativeBudgetScope budget(ownerNativeAllowance());activity->enter();try{
            if(dirtyCables[index]&&cablePoseReady){
                Feature resolved=f;resolved.nativeSpec=resolveCableBindings031B(f,env,*this,&cablePose);
                b=evaluateResolvedCableFeature(resolved,env);fr.tris=b.baked.triangleCount();
            }else b=evalFeatureBody(f,env,*this,work,fr,tessOpt,consumedDisplays.count(f.id)!=0);
        }catch(...){activity->leave();throw;}activity->leave();++recomputeEvaluated;}}}
        catch(const std::exception& e){fr.ok=false;fr.error=e.what();}
        // A completed worker retains its actual evaluation duration; publication
        // wait time alone can be near zero even for an expensive operation.
        if(!measuredByWorker)fr.ms=nowMs()-tf;
        if(fr.ok && b.faces.empty() && !b.baked){
            fr.ok=false; fr.error="feature produced empty body";
        }
        if(fr.ok){
            b.id=f.id;
            const u64 generation=plannedGenerations[index];
            if(cachedFeature)nextCache[f.id]=previousCache->second;
            else nextCache[f.id]={std::move(cacheKey),std::make_shared<const Body>(b),generation,fr.tris,std::move(plannedFingerprints[index])};
            keys[f.id]=std::to_string(f.id)+":"+std::to_string(generation)+";";upstream+=keys[f.id];
            workIndices[index]=work.size();work.push_back(std::move(b));releaseInput(index);
        } else {
            b=Body{};
        }
        published[index]=true;readyWorkers.erase(index);lastResults.push_back(std::move(fr));
        evaluationProgress(f.id,f.name,index,features.size(),true,cachedFeature);
        drivenSketches.refresh(false);
    }
    drivenSketches.refresh(true);
    ExprEnv canvasEnv=buildEnv();
    for(const auto& canvas:canvases){
        bool known=canvas.plane=="XY"||canvas.plane=="XZ"||canvas.plane=="YZ";
        for(const auto& plane:planes) if(plane.name==canvas.plane) known=true;
        if(!known){if(parameterError.empty())parameterError="Canvas plane was not found";continue;}
        if(!deferredDatum(*this,canvas.plane))try{resolvePlane(*this,canvas.plane);}catch(const std::exception& e){if(parameterError.empty())parameterError=e.what();}
        auto lengthOk=[&](const std::string& expr){bool ok=false;double value=evalExpr(expr,canvasEnv,&ok);return ok&&value>0.&&value<=1e6;};
        if(!lengthOk(canvas.width)||!lengthOk(canvas.height)){if(parameterError.empty())parameterError="Canvas width and height must be positive millimetres";}
    }
    try{for(auto& plane:planes)if(!deferredDatum(*this,plane.name))resolvePlane(*this,plane.name);}
    catch(const std::exception& e){if(parameterError.empty())parameterError=e.what();}
    for(auto& ns:sketches)if(ns.error.empty()&&!deferredSketch(*this,ns)){
        try{resolvePlane(*this,ns.sk.plane);}catch(const std::exception& e){ns.error=e.what();ns.residual=INFINITY;}
    }
    evaluatingBodies=nullptr;
    evalBodies=std::move(work);
    for(auto& job:jobs)if(job.valid())job.wait();
    peakParallelFeatures=activity->peak.load();
    {using V=arkjson::Value;V rows=V::makeArr();size_t inactive=0,suppressed=0,failed=0;
        for(size_t i=0;i<features.size();++i){const auto& feature=features[i];const auto& scope=scopedSources[i];V row=V::makeObj(),reasons=V::makeArr(),inputs=V::makeArr(),names=V::makeArr();const auto old=evaluationCache.find(feature.id);const bool reused=old!=evaluationCache.end()&&old->second.key==plannedKeys[i];
            const char* status=!activeFeatures[i]?"inactive":feature.suppressed?"suppressed":!lastResults[i].ok?"failed":reused?"reused":"evaluated";inactive+=!activeFeatures[i];suppressed+=activeFeatures[i]&&feature.suppressed;failed+=activeFeatures[i]&&!feature.suppressed&&!lastResults[i].ok;
            row.set("id",V::makeNum(double(feature.id)));row.set("name",V::makeStr(feature.name));row.set("operation",V::makeStr(featureOperation(feature)));row.set("status",V::makeStr(status));for(const auto& reason:plannedReasons[i])reasons.arr.push_back(V::makeStr(reason));if(std::string(status)=="failed")reasons.arr.push_back(V::makeStr("validation_failed"));row.set("reasons",reasons);
            row.set("dependency_scope",V::makeStr(scope.audited?"semantic":explicitInputs[i]?"explicit":"conservative_history"));if(scope.audited){for(u64 input:scope.features)inputs.arr.push_back(V::makeNum(double(input)));for(const auto& name:scope.named)names.arr.push_back(V::makeStr(name));}else{for(u64 input:feature.inputs)inputs.arr.push_back(V::makeNum(double(input)));if(!explicitInputs[i])row.set("conservative_predecessors",V::makeNum(i));}row.set("dependency_ids",inputs);row.set("named_sources",names);rows.arr.push_back(std::move(row));}
        evaluationDiagnostics.set("mode",V::makeStr("recompute"));evaluationDiagnostics.set("features",std::move(rows));evaluationDiagnostics.set("evaluated",V::makeNum(recomputeEvaluated));evaluationDiagnostics.set("reused",V::makeNum(recomputeReused));evaluationDiagnostics.set("inactive",V::makeNum(inactive));evaluationDiagnostics.set("suppressed",V::makeNum(suppressed));evaluationDiagnostics.set("failed",V::makeNum(failed));evaluationDiagnostics.set("projection_builds",V::makeNum(recomputeProjectionBuilds));evaluationDiagnostics.set("projection_reused",V::makeNum(recomputeProjectionReused));}
    evaluationCache=std::move(nextCache);
    {using V=arkjson::Value;V payload=V::makeObj();payload.set("largest_snapshot_bytes",V::makeNum(double(schedulerDiagnostics070A.largestJobSnapshotBytes)));payload.set("peak_admitted_bytes",V::makeNum(double(schedulerDiagnostics070A.peakAdmittedPayloadBytes)));payload.set("shared_input_bytes_referenced",V::makeNum(double(schedulerDiagnostics070A.sharedInputBytesReferenced)));payload.set("scope",V::makeStr("Copied ancestor/source/environment ownership plus estimated request/output working copies; shared geometry remains shared; not a process RSS cap"));evaluationDiagnostics.set("payload_admission",std::move(payload));}
    // Unloaded definitions retain authored recipes, never derived native
    // buffers. These two auxiliary caches otherwise outlive evalBodies.
    for(auto it=referenceFrameCache.begin();it!=referenceFrameCache.end();)if(!evaluationCache.count(it->first))it=referenceFrameCache.erase(it);else ++it;
    for(auto it=centroidCache.begin();it!=centroidCache.end();)if(!evaluationCache.count(it->first))it=centroidCache.erase(it);else ++it;
    recomputeMs=nowMs()-t0;
    return lastResults;
}

} // namespace ark
