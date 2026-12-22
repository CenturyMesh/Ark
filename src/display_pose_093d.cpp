#include "display_pose_093d.hpp"
#include "ark/exploded_view.hpp"
#include "ark/history_authoring.hpp"
#include "ark/motion_cables.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace ark::display_pose {
using V=arkjson::Value;
namespace {void need(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}}
std::vector<AssemblyPlacement> rest(const Document& d){
    std::vector<AssemblyPlacement> placements;std::string error;
    if(!d.assembly.empty())need(resolveAssembly(d,placements,error),"VISUALIZE_INVALID: assembly solve failed: "+error);
    else{const auto consumed=consumedFeatureInputs(d);for(const auto& b:d.evalBodies)if(!consumed.count(b.id)){const auto* f=d.find(b.id);if(f&&!isCurveFeature(f->type))placements.push_back({0,b.id,f->name,Mat4{},true,0});}}
    return placements;
}
Motion::Motion(Document& d,const std::string& name):name_(name){
    const auto* motion=findMotion(d,name);need(motion,"MOTION_NOT_FOUND: "+name);std::string error;
    const auto* bake=motion->find("bake");need(bake&&bake->t==V::Obj,"MOTION_NOT_BAKED: motion "+name+" has no bake; run motion.bake first");
    AssemblyManipulationProgram program;need(buildAssemblyManipulation(d,program,error),"VISUALIZE_MOTION_STALE: assembly solve failed: "+error);
    std::string reasons;if(bake->find("source_digest")->str!=motionSourceDigest(d,program.baseline))reasons+="assembly_changed";if(bake->find("graph_digest")->str!=motionGraphDigest(*motion->find("graph")))reasons+=reasons.empty()?"graph_changed":", graph_changed";
    need(reasons.empty(),"VISUALIZE_MOTION_STALE: baked motion "+name+" is stale ("+reasons+"); run motion.bake again before rendering it");
    // 049A: frames are derived; a re-bake that does not reproduce the receipt is never rendered as the recorded motion.
    need(resolveBakedMotion(d,*motion,frames_,error,&source_),error);need(source_.verified,"VISUALIZE_MOTION_STALE: baked motion "+name+": "+source_.mismatch);
    need(frames_.frameCount>0,"VISUALIZE_MOTION_STALE: baked motion "+name+" has no frames");
    cables_=motionCableFeatures(d,frames_);
}
size_t Motion::frameAt(double seconds) const{return std::min(frames_.frameCount-1,(size_t)std::floor(std::min(seconds,frames_.duration)*frames_.fps+1e-6));}
void Motion::pose(std::vector<AssemblyPlacement>& placements,size_t frame) const{
    for(auto& p:placements)for(size_t i=0;i<frames_.nodes.size();++i)if(frames_.nodes[i]==p.node&&frames_.copies[i]==p.copy){p.world=frames_.poses[frame*frames_.nodes.size()+i];break;}
}
V Motion::explode(const Document& d,std::vector<AssemblyPlacement>& placements,size_t frame) const{
    V rows;std::vector<u64> ids;for(const auto& p:placements)ids.push_back(p.node);
    for(size_t c=0;c<frames_.explodeViews.size();++c){const auto& name=frames_.explodeViews[c];if(name.empty())continue;const double factor=std::clamp((double)frames_.coordinates[frame*frames_.channels.size()+c],0.,1.);
        const auto* view=findExplodedView(d,name);need(view,"EXPLODE_NOT_FOUND: "+name);ExplodedViewPlan plan;std::string error;need(compileExplodedView(d,*view,plan,error),error);const auto offsets=explodedOffsets(d,plan,ids,factor);
        for(size_t i=0;i<placements.size();++i)if(offsets[i].lensq()>0)placements[i].world=Mat4::translation(offsets[i])*placements[i].world;
        if(rows.isNull())rows=V::makeArr();V row=V::makeObj();row.set("channel",V::makeStr(frames_.channels[c]));row.set("explode_view",V::makeStr(name));row.set("factor",V::makeNum(factor));rows.arr.push_back(row);}
    return rows;
}
std::map<u64,Mesh> Motion::cables(const Document& d,const std::vector<AssemblyPlacement>& posed,V& evidence) const{
    std::map<u64,Mesh> meshes;if(cables_.empty())return meshes;
    V followed=V::makeArr(),failed=V::makeArr();
    for(u64 id:cables_){std::string reason;auto mesh=poseMovedCable(d,id,posed,reason);const auto* feature=d.find(id);const std::string label=feature&&!feature->name.empty()?feature->name:"#"+std::to_string(id);
        if(mesh){meshes.emplace(id,std::move(*mesh));followed.arr.push_back(V::makeStr(label));}
        else{V row=V::makeObj();row.set("cable",V::makeStr(label));row.set("reason",V::makeStr(reason));failed.arr.push_back(row);}}
    evidence=V::makeObj();evidence.set("follow_pose",followed);if(!failed.arr.empty()){evidence.set("not_routed_at_this_pose",failed);evidence.set("note",V::makeStr("These cables are drawn in their rest shape because no valid route exists between their ends at this pose."));}
    return meshes;
}
}
