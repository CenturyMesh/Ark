// 093D (D.02/D.04/C.06): what an agent sees of a design and what ARK checks
// before it calls the design finished.
#include "ark/agent.hpp"
#include "ark/appearance_024b.hpp"
#include "ark/assistant.hpp"
#include "ark/design_audit_093d.hpp"
#include "ark/mesh_collision.hpp"
#include "ark/native_features.hpp"
#include "ark/history_authoring.hpp"
#include "ark/onboarding.hpp"
#include "ark/serialize.hpp"
#include "../src/design_examples_093d.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
using namespace ark;using V=arkjson::Value;
namespace {
int checks=0;
void check(bool ok,const std::string& message){++checks;if(!ok)throw std::runtime_error(message);}
V json(const std::string& text){V v;if(!arkjson::parse(text,v))throw std::runtime_error("Invalid test JSON: "+text.substr(0,120));return v;}
const V& at(const V& v,const char* key){const V* p=v.find(key);if(!p)throw std::runtime_error(std::string("Missing ")+key+" in "+v.dump().substr(0,500));return *p;}
bool has(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
V reply(AgentSession& s,const char* tool,const std::string& args){return s.call(tool,json(args));}
V data(AgentSession& s,const char* tool,const std::string& args){const V r=reply(s,tool,args);if(at(r,"isError").b)throw std::runtime_error(std::string(tool)+": "+at(r,"structuredContent").dump().substr(0,600));return at(r,"structuredContent");}
std::string refused(AgentSession& s,const char* tool,const std::string& args){const V r=reply(s,tool,args);if(!at(r,"isError").b)throw std::runtime_error("Accepted: "+args);++checks;return at(at(r,"structuredContent"),"error").asStr();}
void refuses(AgentSession& s,const char* tool,const std::string& args,const std::string& reason){const auto text=refused(s,tool,args);if(!has(text,reason))throw std::runtime_error("Wrong refusal of "+args+": "+text);}
u64 commit(AgentSession& s,const std::string& commands){V args=V::makeObj();args.set("expected_revision",V::makeNum((double)s.revision));args.set("commands",json(commands));const V r=s.call("doc_apply",args);if(at(r,"isError").b)throw std::runtime_error("doc_apply: "+at(r,"structuredContent").dump().substr(0,900));return s.revision;}
struct Shot {int w=0,h=0;std::vector<unsigned char> rgba;V evidence;std::string base64;
    const unsigned char* px(int x,int y) const{return &rgba[((size_t)y*w+x)*4];}
    // Coloured (non background) extent of a rectangle, using a row and column scan.
    bool drawn(int x,int y) const{const auto* p=px(x,y);const int top=std::max({p[0],p[1],p[2]}),low=std::min({p[0],p[1],p[2]});return p[0]<195||top-low>40;}};
Shot shot(const V& r){Shot out;if(at(r,"isError").b)throw std::runtime_error(at(r,"structuredContent").dump().substr(0,500));const V* image=nullptr;for(const auto& part:at(r,"content").arr)if(at(part,"type").str=="image")image=&part;check(image!=nullptr,"the result carries pixels");
    V asset=V::makeObj();asset.set("name",V::makeStr("shot"));asset.set("mime_type",V::makeStr("image/png"));asset.set("data_base64",at(*image,"data"));const auto decoded=imageAssetFromJson(asset);out.w=(int)decoded.width;out.h=(int)decoded.height;out.rgba=decodeImageAssetRGBA(decoded);out.base64=at(*image,"data").str;out.evidence=at(at(r,"structuredContent"),"visual_evidence");return out;}
Shot look(AgentSession& s,const std::string& args){return shot(reply(s,"snapshot",args));}
size_t orange(const Shot& s){size_t n=0;for(size_t i=0;i<s.rgba.size();i+=4)n+=s.rgba[i]>205&&s.rgba[i]<235&&s.rgba[i+1]>90&&s.rgba[i+1]<130&&s.rgba[i+2]>60&&s.rgba[i+2]<100;return n;}

const char* const kStand=R"([{"op":"feature.add","type":"box","name":"Base","p":{"dx":120,"dy":60,"dz":20}},{"op":"feature.add","type":"box","name":"Post","p":{"dx":20,"dy":20,"dz":80}},{"op":"feature.add","type":"box","name":"Core","p":{"dx":10,"dy":10,"dz":10}},
 {"op":"assembly.add","name":"Base","feature":"Base","fixed":true},{"op":"assembly.add","name":"Post","feature":"Post","p":{"tx":10,"ty":20,"tz":20}},{"op":"assembly.add","name":"Core","feature":"Core","p":{"tx":50,"ty":25,"tz":5}}])";
void views(){
    AgentSession s;commit(s,kStand);const auto before=documentToJson(s.document);
    const Shot sheet=look(s,R"({"view":"sheet"})");check(sheet.w==1440&&sheet.h==900,"a sheet is one 1440x900 image");
    const auto& panels=at(sheet.evidence,"panels").arr;check(panels.size()==4&&at(panels[0],"view").str=="iso"&&at(panels[1],"view").str=="front"&&at(panels[2],"view").str=="right"&&at(panels[3],"view").str=="top","a sheet holds iso, front, right and top");
    const double scale=at(panels[1],"mm_per_px").num;for(size_t i=2;i<4;++i)check(at(panels[i],"mm_per_px").num==scale&&at(panels[i],"projection").str=="orthographic","orthographic views share one scale");
    // The front view measures: the base is 120 mm wide at the common scale.
    {const auto& rect=at(panels[1],"rect_px").arr;const int x0=(int)rect[0].num,y0=(int)rect[1].num,w=(int)rect[2].num,h=(int)rect[3].num;int left=w,right=0,top=h,bottom=0;for(int y=24;y<h;++y)for(int x=0;x<w;++x)if(sheet.drawn(x0+x,y0+y)){left=std::min(left,x);right=std::max(right,x);top=std::min(top,y);bottom=std::max(bottom,y);}
        check(std::fabs((right-left+1)*scale-120)<=2.5*scale&&std::fabs((bottom-top+1)*scale-100)<=2.5*scale,"the front view shows 120 x 100 mm at its stated scale: "+std::to_string((right-left+1)*scale)+" x "+std::to_string((bottom-top+1)*scale));}
    const auto& size=at(sheet.evidence,"display_size_mm").arr;check(std::fabs(size[0].num-120)<1e-3&&std::fabs(size[1].num-60)<1e-3&&std::fabs(size[2].num-100)<1e-3,"the sheet states the overall size");
    check(at(sheet.evidence,"not_visible_here").dump()=="[\"Core\"]"&&at(sheet.evidence,"not_visible_count").num==1,"a part hidden in every view is named");
    check(look(s,R"({"view":"sheet"})").base64==sheet.base64,"the same sheet has the same bytes");
    {const bool outer=setOuterParallelRegion(true);std::string single;try{single=look(s,R"({"view":"sheet"})").base64;}catch(...){setOuterParallelRegion(outer);throw;}setOuterParallelRegion(outer);check(single==sheet.base64,"row bands do not change the picture");}
    const Shot chosen=look(s,R"({"views":["back","left","bottom"]})");check(at(chosen.evidence,"panels").arr.size()==3&&at(at(chosen.evidence,"panels").arr[2],"view").str=="bottom","views picks other sides");
    // A section removes the half towards the viewer and shows the cut, and only the cut, in flat colour.
    const Shot whole=look(s,R"({"view":"front"})"),cut=look(s,R"({"view":"front","section":{"axis":"y","offset_mm":30}})");check(orange(whole)==0&&orange(cut)>20000,"cut material is drawn in its own colour: "+std::to_string(orange(cut)));
    {const double mm=at(at(cut.evidence,"view_state"),"mm_per_px").num;const double area=orange(cut)*mm*mm;check(std::fabs(area-(120*20+20*80))<.03*(120*20+20*80),"the cut face has the area of the section: "+std::to_string(area));}
    check(at(at(cut.evidence,"section"),"offset_mm").num==30&&!cut.evidence.find("not_visible_here"),"a section states its position and uncovers the inner part");
    check(at(at(look(s,R"({"section":{"axis":"x"}})").evidence,"section"),"offset_mm").num==60,"a section defaults to the middle");
    const Shot colors=look(s,R"({"view":"sheet","part_colors":true})");check(at(colors.evidence,"part_colors").arr.size()==3&&at(colors.evidence,"part_colors").arr[1].arr[0].str=="Post"&&!at(colors.evidence,"textures_and_stamps").b,"every part gets a named colour");
    check(look(s,R"({"node":"Post"})").evidence.find("not_visible_here")==nullptr&&at(look(s,R"({"id":"Core","view":"sheet"})").evidence,"feature_id").num==3,"one occurrence or one feature can be shown");
    const Shot custom=look(s,R"({"camera":{"direction":[0,-1,0.2],"up":[0,0,1],"target_mm":[60,30,10],"distance_mm":400}})");check(at(at(custom.evidence,"view_state"),"distance_mm").num==400&&at(at(custom.evidence,"view_state"),"target_mm").arr[0].num==60,"a custom camera keeps its target and distance");
    refuses(s,"snapshot",R"({"view":"side"})","sheet, iso, iso_back");refuses(s,"snapshot",R"({"view":"viewport"})","live Studio session");refuses(s,"snapshot",R"({"views":["iso"]})","2..6");refuses(s,"snapshot",R"({"views":["iso","iso"]})","distinct");
    refuses(s,"snapshot",R"({"section":{"axis":"x","offset_mm":500}})","x spans 0.00 to 120.0 mm");refuses(s,"snapshot",R"({"section":{"axis":"w"}})","axis x, y or z");refuses(s,"snapshot",R"({"view":"sheet","camera":{"direction":[1,0,0],"up":[0,0,1]}})","view custom");
    refuses(s,"snapshot",R"({"frames":3})","require motion");refuses(s,"snapshot",R"({"motion":"None"})","MOTION_NOT_FOUND");refuses(s,"snapshot",R"({"part_colors":1})","boolean");
    check(documentToJson(s.document)==before&&s.revision==1,"looking changes nothing");
    // Clear parts are drawn, so they are not missing; thirteen parts keep thirteen colours.
    {AgentSession glass;commit(glass,R"([{"op":"feature.add","type":"box","name":"Lid","p":{"dx":30,"dy":30,"dz":5},"appearance":{"opacity":0.4}},{"op":"feature.add","type":"box","name":"Body","p":{"dx":10,"dy":10,"dz":5}},{"op":"assembly.add","name":"Lid","feature":"Lid"},{"op":"assembly.add","name":"Body","feature":"Body","p":{"tx":40}}])");check(!look(glass,R"({"view":"sheet"})").evidence.find("not_visible_here"),"a translucent part counts as visible");}
    {AgentSession many;std::string commands=R"([{"op":"feature.add","type":"box","name":"Cube","p":{"dx":5,"dy":5,"dz":5}})";for(int i=0;i<13;++i)commands+=",{\"op\":\"assembly.add\",\"name\":\"C"+std::to_string(i)+"\",\"feature\":\"Cube\",\"p\":{\"tx\":"+std::to_string(8*i)+"}}";commit(many,commands+"]");std::set<std::string> used;const Shot named=look(many,R"({"part_colors":true})");for(const auto& row:at(named.evidence,"part_colors").arr)used.insert(row.arr[1].str);check(used.size()==13&&!named.evidence.find("part_colors_repeat_after"),"thirteen parts keep thirteen colours");}
    // An uncommitted candidate is seen the same way.
    const V preview=data(s,"doc_preview",R"({"expected_revision":1,"commands":[{"op":"assembly.edit","id":2,"p":{"tx":60}}]})");const Shot candidate=look(s,"{\"view\":\"sheet\",\"expected_revision\":1,\"candidate_id\":\""+at(preview,"candidate_id").str+"\"}");check(!at(candidate.evidence,"committed").b&&candidate.base64!=sheet.base64&&at(candidate.evidence,"panels").arr.size()==4,"a preview candidate has its own sheet");
}
const char* const kLift=R"([{"op":"feature.add","type":"box","name":"Rail","p":{"dx":20,"dy":20,"dz":300}},{"op":"feature.add","type":"box","name":"Carriage","p":{"dx":60,"dy":40,"dz":40}},{"op":"feature.add","type":"box","name":"Plug","p":{"dx":20,"dy":20,"dz":20}},
 {"op":"assembly.add","name":"Rail","feature":"Rail","fixed":true},{"op":"assembly.add","name":"Carriage","feature":"Carriage","p":{"tx":20,"ty":-10,"tz":40}},{"op":"assembly.add","name":"Plug","feature":"Plug","fixed":true,"p":{"tx":160}},
 {"op":"mate.add","type":"prismatic","a":"Rail","b":"Carriage","reference_a":"Z","reference_b":"Z","limits":{"min":0,"max":240}}])";
void motion(){
    AgentSession s;commit(s,kLift);
    commit(s,R"([{"op":"feature.add","type":"cable_route","name":"Lead","inputs":["Carriage","Plug"],"native":{"route_mode":"spline","radius":2.5,"bend_radius":8,"start":{"node":3,"offset":[10,10,20]},"waypoints":[[185,10,90]],"end":{"node":2,"offset":[60,20,20]}}},{"op":"assembly.add","name":"Lead","feature":"Lead","fixed":true},
      {"op":"motion.graph.set","name":"Lift","graph":{"channels":[{"name":"lift","mate":1,"curve":{"type":"ease","duration":2,"to":220}}]}},{"op":"motion.bake","name":"Lift","fps":10}])");
    const auto before=documentToJson(s.document);
    const Shot frames=look(s,R"({"motion":"Lift","frames":3,"view":"front"})");const auto& instants=at(at(frames.evidence,"motion"),"instants").arr;check(frames.w==1440&&at(frames.evidence,"panels").arr.size()==3&&instants.size()==3&&at(instants[0],"time_s").num==0&&at(instants[2],"time_s").num==2,"a motion is one image of its instants");
    for(const auto& instant:instants)check(at(at(instant,"cables"),"follow_pose").dump()=="[\"Lead\"]","the attached cable is routed at each instant");
    // At the end the carriage is 220 mm higher; the cable must reach its new end, not the rest end.
    // The joint aligns both Z axes, so the carriage spans x 0..60 and the cable leaves at x 60, 20 mm above its base.
    auto cableAt=[&](const Shot& view,double z){const auto& state=at(view.evidence,"view_state");const double mm=at(state,"mm_per_px").num,tx=at(state,"target_mm").arr[0].num,tz=at(state,"target_mm").arr[2].num;const int x=(int)std::lround(view.w/2.+(63-tx)/mm);int hits=0;for(int dy=-6;dy<=6;++dy){const int y=(int)std::lround(view.h/2.-(z-tz)/mm)+dy;if(x>=0&&x<view.w&&y>=0&&y<view.h&&view.drawn(x,y))++hits;}return hits;};
    const Shot rest=look(s,R"({"motion":"Lift","motion_time_s":0,"view":"front"})"),top=look(s,R"({"motion":"Lift","motion_time_s":2,"view":"front"})");
    std::vector<AssemblyPlacement> placed;std::string error;check(resolveAssembly(s.document,placed,error),error);double carriage=0;for(const auto& p:placed)if(p.name=="Carriage")carriage=p.world.m[14];
    check(cableAt(rest,carriage+20)>0,"the cable leaves the carriage at rest");check(cableAt(top,220+20)>0,"the cable leaves the raised carriage: "+std::to_string(carriage));
    const V render=reply(s,"visualize_render",R"({"motion":"Lift","motion_time_s":2,"view":"front","projection":"orthographic","samples":1})");check(at(at(at(shot(render).evidence,"motion"),"cables"),"follow_pose").arr.size()==1,"visualize_render moves the cable too");
    const Shot chosen=look(s,R"({"motion":"Lift","times_s":[0.5,1.5]})");check(at(chosen.evidence,"panels").arr.size()==2&&at(at(chosen.evidence,"panels").arr[1],"time_s").num==1.5,"times_s picks the instants");
    check(at(look(s,R"({"motion":"Lift","motion_time_s":1,"view":"sheet"})").evidence,"panels").arr.size()==4,"one instant can fill a sheet");
    // A motion that only drives an exploded view shows that movement.
    {AgentSession apart;commit(apart,R"([{"op":"feature.add","type":"box","name":"Base","p":{"dx":40,"dy":40,"dz":10}},{"op":"feature.add","type":"box","name":"Lid","p":{"dx":40,"dy":40,"dz":5}},{"op":"assembly.add","name":"Base","feature":"Base","fixed":true},{"op":"assembly.add","name":"Lid","feature":"Lid","p":{"tz":10}},{"op":"explode.set","name":"Open","steps":[{"instances":["Lid"],"direction":"+Z","distance":60}]},{"op":"motion.graph.set","name":"Apart","graph":{"channels":[{"name":"open","explode_view":"Open","curve":{"type":"linear","duration":1,"to":1}}]}},{"op":"motion.bake","name":"Apart","fps":10}])");
     const Shot two=look(apart,R"({"motion":"Apart","times_s":[0,1]})");const auto& steps=at(at(two.evidence,"motion"),"instants").arr;check(at(at(steps[0],"exploded").arr[0],"factor").num==0&&at(at(steps[1],"exploded").arr[0],"factor").num==1&&std::fabs(at(two.evidence,"display_size_mm").arr[2].num-75)<1e-3,"exploded-view channels move the parts: "+two.evidence.dump().substr(0,500));}
    refuses(s,"snapshot",R"({"motion":"Lift","view":"sheet"})","choose one view");refuses(s,"snapshot",R"({"motion":"Lift","frames":12})","2..9");refuses(s,"snapshot",R"({"motion":"Lift","frames":3,"times_s":[1]})","one of");refuses(s,"snapshot",R"({"motion":"Lift","id":1})","select node");
    check(documentToJson(s.document)==before,"showing a motion changes nothing");
    // A route that breaks its minimum bend radius part-way is named; the picture still appears.
    {AgentSession low;std::string lowered=kLift;lowered.replace(lowered.find("\"tz\":40}"),7,"\"tz\":220");commit(low,lowered);
     commit(low,R"([{"op":"feature.add","type":"cable_route","name":"Lead","inputs":["Carriage","Plug"],"native":{"route_mode":"spline","radius":2.5,"bend_radius":20,"start":{"node":3,"offset":[10,10,20]},"waypoints":[[185,10,90]],"end":{"node":2,"offset":[60,20,20]}}},{"op":"assembly.add","name":"Lead","feature":"Lead","fixed":true},{"op":"motion.graph.set","name":"Lower","graph":{"channels":[{"name":"lift","mate":1,"curve":{"type":"ease","duration":2,"to":0}}]}},{"op":"motion.bake","name":"Lower","fps":10}])");
     const Shot shown=look(low,R"({"motion":"Lower","frames":3})");const auto& rows=at(at(shown.evidence,"motion"),"instants").arr;const V* failed=at(rows[2],"cables").find("not_routed_at_this_pose");
     check(at(at(rows[0],"cables"),"follow_pose").arr.size()==1&&failed&&at(failed->arr[0],"cable").str=="Lead"&&has(at(failed->arr[0],"reason").str,"BEND"),"a cable that cannot be routed at an instant is named with its reason");}
    commit(s,R"([{"op":"assembly.edit","id":3,"p":{"tx":200}}])");refuses(s,"snapshot",R"({"motion":"Lift"})","VISUALIZE_MOTION_STALE");
    const V audit=data(s,"collision_inspect",R"({"scope":"design"})");bool stale=false;for(const auto& row:at(audit,"findings").arr)stale|=at(row,"kind").str=="stale_motion"&&at(row,"motion").str=="Lift";check(stale,"the design check names the out-of-date motion");
}
const V* finding(const V& audit,const char* kind,size_t index=0){for(const auto& row:at(audit,"findings").arr)if(at(row,"kind").str==kind&&!index--)return &row;return nullptr;}
void audit(){
    {   // Distances and depths of the screening itself, against plain boxes.
        AgentSession s;commit(s,R"([{"op":"feature.add","type":"box","name":"A","p":{"dx":10,"dy":10,"dz":10}}])");const Mesh box=s.document.evalBodies[0].tessellate(s.document.tessOpt);
        const PlacedTriangles a(box,Mat4::identity());auto moved=[&](double x,double y,double z){return PlacedTriangles(box,Mat4::translation({x,y,z}));};
        check(std::fabs(placedTriangleGap(a,moved(13,0,0),0)-3)<1e-9&&std::fabs(placedTriangleGap(a,moved(13,14,0),0)-5)<1e-9,"face and edge gaps are exact for boxes");
        check(placedTriangleGap(a,moved(10,0,0),0)<=1e-9&&placedTriangleGap(a,moved(5,5,5),0)==0,"touching and crossing parts have no gap");check(std::fabs(placedTriangleDepth(a,moved(7,0,0))-3)<2.01&&placedTriangleDepth(a,moved(10,0,0))<1e-6,"depth is a lower bound and zero in contact");
        Mesh small=box;for(auto& c:small.pos)c=c*.2f+4.f;check(placedTriangleGap(a,PlacedTriangles(small,Mat4::identity()),0)==0,"a part wholly inside another is not separate");
        // Two long bars crossing at mid length: no corner is near the other bar.
        const PlacedTriangles bar(box,[]{Mat4 m;m.m[0]=20;return m;}());Mat4 across;across.m[5]=20;across.m[12]=95;across.m[13]=-95;across.m[14]=12;check(std::fabs(placedTriangleGap(bar,PlacedTriangles(box,across),0)-2)<1e-9,"crossing bars are measured between their edges and faces");
    }
    AgentSession s;commit(s,R"([{"op":"feature.add","type":"native_solid","name":"Plate","native":{"op":"box"},"p":{"width":100,"depth":60,"height":10}},{"op":"feature.add","type":"native_solid","name":"Block","native":{"op":"box"},"p":{"width":20,"depth":20,"height":20}},{"op":"feature.add","type":"native_solid","name":"Spare","native":{"op":"box"},"p":{"width":5,"depth":5,"height":5}},
      {"op":"assembly.add","name":"Plate","feature":"Plate","fixed":true},{"op":"assembly.add","name":"Sunk","feature":"Block","p":{"tx":10,"ty":10,"tz":7}},{"op":"assembly.add","name":"Resting","feature":"Block","p":{"tx":50,"ty":10,"tz":10}},{"op":"assembly.add","name":"Floating","feature":"Block","p":{"tx":75,"ty":35,"tz":16.5}},{"op":"assembly.add","name":"Twin","feature":"Block","p":{"tx":50,"ty":10,"tz":10}}])");
    const auto before=documentToJson(s.document);V report=data(s,"collision_inspect",R"({"scope":"design","expected_revision":1})");
    const V* overlap=finding(report,"overlap");check(overlap&&std::fabs(at(*overlap,"common_volume_mm3").num-20*20*3)<1e-6&&std::fabs(at(*overlap,"share_of_smaller_part").num-.15)<1e-9&&at(*overlap,"authority").str=="exact_native_BRep"&&has(at(*overlap,"message").str,"Sunk"),"the sunk block overlaps by its exact volume: "+report.dump().substr(0,900));
    check(!finding(report,"overlap",1),"a block resting on the plate is not an overlap");
    const V* loose=finding(report,"loose");check(loose&&std::fabs(at(*loose,"gap_mm").num-6.5)<1e-5&&at(*loose,"names").dump()=="[\"Floating\"]"&&!finding(report,"loose",1),"the floating block is 6.5 mm away from its nearest part");
    const V* twin=finding(report,"duplicate");check(twin&&has(at(*twin,"message").str,"Resting")&&has(at(*twin,"message").str,"Twin"),"two parts at one place are named");
    const V* unplaced=finding(report,"not_placed");check(unplaced&&at(*unplaced,"name").str=="Spare","a body without an occurrence is named");check(!finding(report,"free")&&at(report,"status").str=="review"&&documentToJson(s.document)==before,"no joints, so no free part; the check changes nothing");
    check(!finding(data(s,"collision_inspect",R"({"scope":"design","contact_mm":7})"),"loose"),"contact_mm widens what counts as connected");
    refuses(s,"collision_inspect",R"({"scope":"design","expected_revision":9})","Revision conflict");refuses(s,"collision_inspect",R"({"scope":"all"})","pair or design");refuses(s,"collision_inspect","{}","requires a and b");check(at(data(s,"collision_inspect",R"({"scope":"pair","a":{"node":1},"b":{"node":2}})"),"interference").b,"a pair is still measured");
    // Corrected: nothing left. The same overlap of a repeated part is one finding.
    commit(s,R"([{"op":"assembly.edit","id":2,"p":{"tz":10}},{"op":"assembly.edit","id":4,"p":{"tz":10}},{"op":"assembly.remove","id":5},{"op":"feature.remove","id":3}])");report=data(s,"collision_inspect",R"({"scope":"design"})");check(at(report,"status").str=="nothing_found"&&at(report,"findings").arr.empty(),"a corrected design has no findings: "+report.dump().substr(0,600));
    commit(s,R"([{"op":"assembly.edit","id":2,"p":{"tz":9}},{"op":"assembly.edit","id":3,"p":{"tz":9}},{"op":"assembly.edit","id":4,"p":{"tz":9}}])");report=data(s,"collision_inspect",R"({"scope":"design"})");overlap=finding(report,"overlap");check(overlap&&at(*overlap,"places").num==3&&!finding(report,"overlap",1),"one repeated mistake is reported once: "+report.dump().substr(0,900));
    // A joint shows which parts were forgotten.
    commit(s,R"([{"op":"assembly.edit","id":2,"p":{"tz":10}},{"op":"assembly.edit","id":3,"p":{"tz":10}},{"op":"assembly.edit","id":4,"p":{"tz":10}},{"op":"mate.add","type":"revolute","a":"Plate","b":"Sunk","reference_a":"z_max","reference_b":"z_min"}])");
    report=data(s,"collision_inspect",R"({"scope":"design"})");const V* free=finding(report,"free");check(free&&at(*free,"part_count").num==2&&has(at(*free,"message").str,"Floating"),"parts left out of the joints are named: "+report.dump().substr(0,700));
    // Separate solids inside one feature: a body with a piece that floats.
    AgentSession one;commit(one,R"([{"op":"feature.add","type":"native_solid","name":"Leg","native":{"op":"box"},"p":{"width":5,"depth":5,"height":30}},{"op":"feature.add","type":"native_solid","name":"Legs","inputs":["Leg"],"native":{"op":"linear_pattern"},"p":{"count":2,"dx":40,"dy":0,"dz":0,"fuse":0}}])");
    report=data(one,"collision_inspect",R"({"scope":"design"})");loose=finding(report,"loose");check(loose&&std::fabs(at(*loose,"gap_mm").num-35)<1e-5&&has(at(*loose,"message").str,"solid"),"unconnected solids of one feature are found: "+report.dump().substr(0,600));
    commit(one,R"([{"op":"feature.add","type":"native_solid","name":"Top","native":{"op":"box"},"p":{"width":45,"depth":5,"height":4}},{"op":"feature.add","type":"native_solid","name":"Top placed","inputs":["Top"],"native":{"op":"transform"},"p":{"tz":30}}])");
    check(at(data(one,"collision_inspect",R"({"scope":"design"})"),"status").str=="nothing_found","a top resting on both legs connects them");
    // Shapes and closed walls: a hollow body is one piece, and a part may sit inside it.
    AgentSession hollow;commit(hollow,R"([{"op":"feature.add","type":"native_solid","name":"Block","native":{"op":"box"},"p":{"width":60,"depth":60,"height":60}},{"op":"feature.add","type":"native_solid","name":"Wall","inputs":["Block"],"native":{"op":"shell"},"p":{"thickness":-3}},{"op":"feature.add","type":"native_solid","name":"Weight","native":{"op":"box"},"p":{"width":20,"depth":20,"height":20}},{"op":"assembly.add","name":"Wall","feature":"Wall","fixed":true},{"op":"assembly.add","name":"Weight","feature":"Weight","p":{"tx":20,"ty":20,"tz":3}}])");
    check(at(data(hollow,"collision_inspect",R"({"scope":"design"})"),"status").str=="nothing_found","a weight resting inside a closed wall is neither loose nor overlapping");
    // A hidden housing still holds its board; a hidden part is never the subject.
    AgentSession inside;commit(inside,R"([{"op":"feature.add","type":"box","name":"Plate","p":{"dx":60,"dy":60,"dz":5}},{"op":"feature.add","type":"box","name":"Block","p":{"dx":20,"dy":20,"dz":10}},{"op":"assembly.add","name":"Foot","feature":"Block","fixed":true,"p":{"tz":-10}},{"op":"assembly.add","name":"Housing","feature":"Plate"},{"op":"assembly.add","name":"Board","feature":"Block","p":{"tx":40,"ty":40,"tz":5}},{"op":"assembly.add","name":"Stray","feature":"Block","p":{"tx":200}},{"op":"assembly.edit","id":2,"visible":false},{"op":"assembly.edit","id":4,"visible":false}])");
    report=data(inside,"collision_inspect",R"({"scope":"design"})");check(at(report,"findings").arr.empty()&&at(at(report,"coverage"),"hidden_parts").num==2&&at(report,"visible_parts").num==2,"hidden parts support others and are not reported: "+report.dump().substr(0,600));
    // A measured scan lies over the model it was made from; it is a reference, not a part.
    {AgentSession scan;commit(scan,R"([{"op":"feature.add","type":"box","name":"Scan","p":{"dx":20,"dy":20,"dz":20}},{"op":"feature.add","type":"box","name":"Model","p":{"dx":19,"dy":19,"dz":19}},{"op":"assembly.add","name":"Scan","feature":"Scan"},{"op":"assembly.add","name":"Model","feature":"Model"}])");check(finding(designAudit(scan.document,1,V::makeObj()),"overlap")!=nullptr,"two parts in one place overlap");
     scan.document.find(1)->type=FeatureType::ScanMesh;report=designAudit(scan.document,1,V::makeObj());check(at(report,"findings").arr.empty()&&at(report,"visible_parts").num==1,"a scan is left out: "+report.dump().substr(0,400));}
    // Beyond its bounds the check says so instead of taking minutes.
    {AgentSession crowd;std::string commands=R"([{"op":"feature.add","type":"box","name":"Cube","p":{"dx":5,"dy":5,"dz":5}})";for(int i=0;i<14;++i)commands+=",{\"op\":\"assembly.add\",\"name\":\"Row"+std::to_string(i)+"\",\"feature\":\"Cube\",\"p\":{\"ty\":"+std::to_string(9*i)+"},\"pattern\":{\"type\":\"linear\",\"count\":32,\"dx\":9}}";commit(crowd,commands+"]");report=data(crowd,"collision_inspect",R"({"scope":"design"})");check(at(report,"status").str=="incomplete"&&has(at(at(report,"coverage"),"not_screened").str,"more than 400 parts"),"an oversized design is reported as not screened: "+report.dump().substr(0,400));}
    AgentSession empty;check(at(data(empty,"collision_inspect",R"({"scope":"design"})"),"status").str=="nothing_found","an empty document has nothing to report");
}
void finish(){
    AgentSession s;V none=V::makeObj(),ask=json(R"({"image_input":true})");
    check(!at(s.designCompletionCheck(none),"needed").b,"no task, no design check");s.beginBomTask();check(at(s.designCompletionCheck(ask),"allowed").b,"an untouched drawing completes");
    commit(s,R"([{"op":"feature.add","type":"box","name":"A","p":{"dx":10,"dy":10,"dz":10}}])");check(at(s.designCompletionCheck(none),"needed").b,"a new shape needs a look");
    V verdict=s.designCompletionCheck(ask);check(!at(verdict,"allowed").b&&has(at(verdict,"error").str,"You have not seen this geometry")&&at(verdict,"kind").str=="design","an unseen shape asks for one look");
    check(at(s.designCompletionCheck(ask),"allowed").b,"the same shape is asked about once");
    // Seeing it settles the matter; a partial view does not.
    commit(s,R"([{"op":"feature.edit","id":1,"p":{"dx":12}}])");look(s,R"({"id":1})");check(!at(s.designCompletionCheck(ask),"allowed").b,"one selected feature is not the whole design");
    commit(s,R"([{"op":"feature.edit","id":1,"p":{"dx":13}}])");look(s,R"({"view":"sheet"})");check(at(s.designCompletionCheck(ask),"allowed").b,"a sheet of the current shape is enough");
    commit(s,R"([{"op":"feature.edit","id":1,"appearance":{"base_color":[1,0,0]}}])");check(at(s.designCompletionCheck(ask),"allowed").b,"a new colour is not a new shape");
    {const V preview=data(s,"doc_preview","{\"expected_revision\":"+std::to_string(s.revision)+",\"commands\":[{\"op\":\"feature.edit\",\"id\":1,\"p\":{\"dx\":14}}]}");const auto id=at(preview,"candidate_id").str;look(s,"{\"view\":\"sheet\",\"expected_revision\":"+std::to_string(s.revision)+",\"candidate_id\":\""+id+"\"}");
     data(s,"doc_apply","{\"expected_revision\":"+std::to_string(s.revision)+",\"candidate_id\":\""+id+"\"}");check(at(s.designCompletionCheck(ask),"allowed").b,"pixels of the applied preview count");}
    // A name is not a shape, and neither is the B-rep an export derives from a legacy body.
    {AgentSession keep;commit(keep,R"([{"op":"feature.add","type":"box","name":"Old","p":{"dx":10,"dy":10,"dz":10}},{"op":"feature.add","type":"tube","name":"Pipe","p":{"od":20,"wall":2,"tail":80}}])");const auto shape=designShapeSignature(keep.document);keep.beginBomTask();
     commit(keep,R"([{"op":"feature.edit","id":1,"name":"Housing"}])");check(designShapeSignature(keep.document)==shape&&at(keep.designCompletionCheck(ask),"allowed").b,"renaming does not ask for a look");
     const auto pipe=[&]()->const Body&{for(const auto& body:keep.document.evalBodies)if(body.id==2)return body;throw std::runtime_error("the tube has a body");};check(!pipe().nativeData.find("brep_base64"),"a legacy tube starts without an exact body");
     ensureNativeBody(keep.document,2,keep.document.evalBodies);const V* exact=pipe().nativeData.find("report");check(exact!=nullptr,"the exact tube is measured");
     const auto& box=at(*exact,"bounds_mm").arr;for(const auto& [axis,size]:{std::pair{0,80.},std::pair{1,20.},std::pair{2,20.}})check(std::abs(box[(size_t)axis+3].num-box[(size_t)axis].num-size)<1e-3,"the tube is 80 mm long and 20 mm wide: "+at(*exact,"bounds_mm").dump());
     check(designShapeSignature(keep.document)==shape,"an exact body derived for an export is the same shape");}
    // A task that starts by opening a new drawing keeps its check.
    {AgentSession fresh;commit(fresh,R"([{"op":"feature.add","type":"box","name":"Before","p":{"dx":10,"dy":10,"dz":10}}])");fresh.beginBomTask();data(fresh,"doc_new",R"({"expected_revision":1})");check(at(fresh.designCompletionCheck(ask),"allowed").b,"an empty new drawing has nothing to look at");commit(fresh,R"([{"op":"feature.add","type":"box","name":"Lamp","p":{"dx":10,"dy":10,"dz":30}}])");check(!at(fresh.designCompletionCheck(ask),"allowed").b,"work after doc_new is still checked");}
    // Looking and keeping an intended finding ends the matter.
    {AgentSession kept;kept.beginBomTask();commit(kept,R"([{"op":"feature.add","type":"box","name":"A","p":{"dx":10,"dy":10,"dz":10}},{"op":"feature.add","type":"box","name":"B","p":{"dx":10,"dy":10,"dz":10}},{"op":"assembly.add","name":"A","feature":"A","fixed":true},{"op":"assembly.add","name":"B","feature":"B","p":{"tx":30}}])");V both=json(R"({"image_input":true})");both.set("audit",data(kept,"collision_inspect",R"({"scope":"design"})"));check(!at(kept.designCompletionCheck(both),"allowed").b,"unseen and with a finding");look(kept,R"({"view":"sheet"})");const V settled=kept.designCompletionCheck(both);check(at(settled,"allowed").b&&has(at(settled,"summary").str,"left as it is"),"the same finding is not raised again after looking");}
    // Without image input only findings can hold the reply.
    AgentSession blind;blind.beginBomTask();commit(blind,R"([{"op":"feature.add","type":"box","name":"A","p":{"dx":10,"dy":10,"dz":10}},{"op":"feature.add","type":"box","name":"B","p":{"dx":10,"dy":10,"dz":10}},{"op":"assembly.add","name":"A","feature":"A","fixed":true},{"op":"assembly.add","name":"B","feature":"B","p":{"tx":30}}])");
    check(at(blind.designCompletionCheck(json(R"({"image_input":false})")),"allowed").b,"a model without image input is not asked to look");
    V request=json(R"({"image_input":false})");request.set("audit",data(blind,"collision_inspect",R"({"scope":"design"})"));verdict=blind.designCompletionCheck(request);check(!at(verdict,"allowed").b&&has(at(verdict,"error").str,"B touches no other part")&&!has(at(verdict,"error").str,"snapshot"),"findings are passed on: "+at(verdict,"error").asStr());
    verdict=blind.designCompletionCheck(request);check(at(verdict,"allowed").b&&has(at(verdict,"summary").str,"Design check, left as it is: B touches"),"what stays open is said to the user");
    {V old=request;V audit=at(request,"audit");audit.set("revision",V::makeNum(99));old.set("audit",audit);AgentSession other;other.beginBomTask();commit(other,R"([{"op":"feature.add","type":"box","name":"A","p":{"dx":10,"dy":10,"dz":10}}])");check(at(other.designCompletionCheck(old),"allowed").b,"findings of another revision are ignored");}
    // At most three reminders in one task, whatever changes.
    {AgentSession many;many.beginBomTask();int asked=0;for(int i=0;i<6;++i){commit(many,"[{\"op\":\"feature.add\",\"type\":\"box\",\"name\":\"P"+std::to_string(i)+"\",\"p\":{\"dx\":10,\"dy\":10,\"dz\":"+std::to_string(10+i)+"}}]");asked+=!at(many.designCompletionCheck(ask),"allowed").b;}check(asked==3,"the check never becomes a loop: "+std::to_string(asked));many.beginBomTask();check(at(many.designCompletionCheck(ask),"allowed").b,"a new task starts from the current shape");}
    // The whole gate inside an agent run: one round to look, then the reply.
    AgentSession live;live.beginBomTask();std::vector<std::string> order;auto host=[&](const std::string& name,const V& args)->V{order.push_back(name);
        if(name=="__ark_design_completion")return live.designCompletionCheck(args);if(name=="__ark_bom_completion")return live.bomCompletionCheck(true,true);if(name=="__ark_design_audit")return live.call("collision_inspect",json(R"({"scope":"design"})"));return live.call(name,args);};
    AssistantConfig config;config.model="offline-093d";AssistantRetryHooks hooks;hooks.completionCheck=[&]{return designCompletionGate(host,true);};int round=0;bool pixels=false,asked=false;std::vector<std::string> statuses;
    auto calls=[&round](const char* name,const std::string& arguments){V r=json(R"({"status":"completed","output":[{"type":"function_call","call_id":"c","name":"","arguments":""}],"usage":{"input_tokens":1,"output_tokens":1,"total_tokens":2}})");V output=at(r,"output"),item=output.arr[0];item.set("call_id",V::makeStr("c-"+std::to_string(round)));item.set("name",V::makeStr(name));item.set("arguments",V::makeStr(arguments));output.arr[0]=item;r.set("output",output);return r;};
    auto says=[](const char* text){V r=json(R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":""}]}],"usage":{"input_tokens":1,"output_tokens":1,"total_tokens":2}})");V output=at(r,"output"),message=output.arr[0],content=at(message,"content"),part=content.arr[0];part.set("text",V::makeStr(text));content.arr[0]=part;message.set("content",content);output.arr[0]=message;r.set("output",output);return r;};
    const auto run=runAssistant(config,V::makeStr("Two blocks."),AgentSession::tools(),[&](const auto& name,const V& args){return host(name,args);},[&](const AssistantEvent& event){if(event.kind==AssistantEvent::Status)statuses.push_back(event.text);},nullptr,[&](const auto&,const V& body,const auto*)->V{
        const auto text=body.dump();switch(++round){
        case 1:return calls("doc_apply",R"({"expected_revision":0,"commands":[{"op":"feature.add","type":"box","name":"A","p":{"dx":10,"dy":10,"dz":10}},{"op":"feature.add","type":"box","name":"B","p":{"dx":10,"dy":10,"dz":10}},{"op":"assembly.add","name":"A","feature":"A","fixed":true},{"op":"assembly.add","name":"B","feature":"B","p":{"tx":30}}]})");
        case 2:return says("Done.");
        case 3:asked=has(text,"You have not seen this geometry")&&has(text,"B touches no other part");return calls("snapshot",R"({"view":"sheet"})");
        case 4:pixels=has(text,"input_image")&&has(text,"data:image/png;base64,");return calls("doc_apply",R"({"expected_revision":1,"commands":[{"op":"assembly.edit","id":2,"p":{"tx":10}}]})");
        case 5:return calls("snapshot",R"({"view":"sheet"})");
        default:return says("Both blocks touch.");}},{},{},hooks);
    check(asked&&pixels&&round==6&&run.text=="Both blocks touch.","the agent looks, corrects and then finishes: rounds "+std::to_string(round)+", "+run.text);
    check(std::find(statuses.begin(),statuses.end(),"Checking the finished design")!=statuses.end(),"the user sees why the reply waits");
    check(order.back()=="__ark_bom_completion"&&std::count(order.begin(),order.end(),"__ark_design_audit")==2,"the BOM is checked last, after the design settled");
    // A failed audit never blocks.
    {AgentSession quiet;quiet.beginBomTask();commit(quiet,R"([{"op":"feature.add","type":"box","name":"A","p":{"dx":10,"dy":10,"dz":10}}])");const V gate=designCompletionGate([&](const std::string& name,const V& args)->V{if(name=="__ark_design_audit")return json(R"({"isError":true,"structuredContent":{"error":"unavailable"}})");return name=="__ark_design_completion"?quiet.designCompletionCheck(args):quiet.bomCompletionCheck(true,true);},false);check(at(gate,"allowed").b,"an unavailable check does not hold the reply");}
}
void media(){
    const auto folder=std::filesystem::temp_directory_path()/("ark-media-093d-"+std::to_string(std::hash<std::string>{}(std::filesystem::current_path().string()+std::to_string((long long)&checks))));std::filesystem::create_directories(folder);struct Clean {std::filesystem::path at;~Clean(){std::error_code e;std::filesystem::remove_all(at,e);}} clean{folder};
    AgentSession s;auto path=[&](const char* name){V v=V::makeStr((folder/name).generic_string());return v.dump();};
    const V png=reply(s,"image_asset","{\"action\":\"compose\",\"expected_revision\":0,\"format\":\"png\",\"width\":200,\"height\":100,\"background\":\"#0000FF\",\"layers\":[{\"type\":\"rect\",\"x\":0,\"y\":0,\"width\":100,\"height\":100,\"color\":\"#FF0000\"}],\"path\":"+path("logo.png")+"}");
    const Shot picture=shot(png);check(picture.w==200&&picture.h==100&&picture.px(20,50)[0]>240&&picture.px(180,50)[2]>240,"a composed image is shown as it is");check(at(picture.evidence,"view").str=="image_asset"&&at(picture.evidence,"authority").str=="display_media"&&s.revision==0,"the picture is labelled as media, not as the design");
    const V gif=reply(s,"image_asset","{\"action\":\"compose\",\"expected_revision\":0,\"format\":\"gif\",\"width\":96,\"height\":48,\"fps\":10,\"duration_s\":1,\"background\":\"#000000\",\"layers\":[{\"type\":\"rect\",\"x\":\"u*80\",\"y\":10,\"width\":16,\"height\":28,\"color\":\"#00FF00\"}],\"path\":"+path("loop.gif")+"}");
    const Shot strip=shot(gif);check(strip.w>3*96&&strip.h>2*48,"a clip is shown as instants");auto green=[&](int column){int x=0,n=0;for(int px=column*(strip.w-8)/3+8;px<(column+1)*(strip.w-8)/3;++px){const auto* p=strip.px(px,8+14+24);if(p[1]>200&&p[0]<60){x+=px-column*(strip.w-8)/3;++n;}}return n?x/n:0;};check(green(0)<green(1)&&green(1)<green(2),"the instants show the movement");
    const V imported=reply(s,"image_asset","{\"action\":\"import\",\"expected_revision\":0,\"name\":\"Logo\",\"path\":"+path("logo.png")+"}");check(shot(imported).w==200&&s.document.imageAssets.size()==1,"an import shows what was embedded");check(shot(reply(s,"image_asset",R"({"action":"inspect","name":"Logo"})")).w==200,"an embedded image can be looked at again");
    {const V all=reply(s,"image_asset",R"({"action":"inspect"})");check(at(all,"content").arr.size()==1,"a plain list has no picture");}
    // The model receives the pixels, as with a snapshot.
    AssistantConfig config;config.model="offline-093d-media";int round=0;bool seen=false;const auto run=runAssistant(config,V::makeStr("Show the logo."),AgentSession::tools(),[&](const auto& name,const V& args){return s.call(name,args);},{},nullptr,[&](const auto&,const V& body,const auto*)->V{
        if(++round==1)return json(R"({"status":"completed","output":[{"type":"function_call","call_id":"one","name":"image_asset","arguments":"{\"action\":\"inspect\",\"name\":\"Logo\"}"}],"usage":{"input_tokens":1,"output_tokens":1,"total_tokens":2}})");
        seen=has(body.dump(),"input_image")&&!has(body.dump(),"\"type\":\"image\"");return json(R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Seen."}]}],"usage":{"input_tokens":1,"output_tokens":1,"total_tokens":2}})");});
    check(seen&&run.text=="Seen.","an agent sees the image it asked for");
}
void examples(){
    AgentSession s;const auto& all=designExamples();check(all.size()>=5,"the finished examples are part of the program");std::set<std::string> names;
    for(const auto& example:all){check(names.insert(example.name).second&&example.shows.size()>=3,"each example has a name and says what it shows");
        AgentSession built;V args=V::makeObj();args.set("expected_revision",V::makeNum(0));args.set("commands",example.commands);const V applied=built.call("doc_apply",args);check(!at(applied,"isError").b,example.name+" builds: "+at(applied,"structuredContent").dump().substr(0,400));
        const V report=data(built,"collision_inspect",R"({"scope":"design"})");check(at(report,"status").str=="nothing_found",example.name+" is a clean example: "+at(report,"findings").dump().substr(0,600));
        for(const auto& body:built.document.evalBodies){const auto* native=body.nativeData.find("report");if(native&&!consumedFeatureInputs(built.document).count(body.id))check(at(*native,"brep_valid").b&&at(*native,"solids").num==1,example.name+": every placed part is one valid solid");}
        check(!built.document.assembly.empty()||all.size()>0,"");}
    const V shown=reply(s,"agent_onboard",R"({"topic":"examples","example":"hinged_case"})");const Shot picture=shot(shown);check(picture.w==1440&&at(picture.evidence,"view").str=="example"&&has(at(picture.evidence,"subject").str,"not the user's design")&&at(at(shown,"structuredContent"),"commands").arr.size()>20&&s.revision==0&&s.document.features.empty(),"an example returns its commands and picture without touching the document");
    check(at(reply(s,"agent_onboard",R"({"topic":"examples","example":"hinged_case","picture":false})"),"content").arr.size()==1,"the picture can be left out");
    auto closest=[&](const char* query){V args=json(R"({"topic":"examples"})");args.set("query",V::makeStr(query));const V found=at(s.call("agent_onboard",args),"structuredContent");return at(found,"closest").arr.empty()?std::string("none"):at(at(found,"closest").arr[0],"example").str;};
    check(closest("box with a lid that opens")=="hinged_case"&&closest("shampoo bottle")=="lofted_bottle"&&closest("volume dial")=="control_knob"&&closest("handheld enclosure with keys")=="handheld_remote"&&closest("wall mount with ribs")=="ribbed_bracket"&&closest("zeppelin")=="none","words lead to the closest example");
    {const V batch=data(s,"query_batch",R"({"queries":[{"tool":"agent_onboard","args":{"topic":"examples","detail":"guide","example":"control_knob"}}]})");check(!has(batch.dump(),"iVBOR")&&has(batch.dump(),"picture_omitted")&&has(batch.dump(),"Knob profile"),"a batch row returns the commands without pixels");}
    refuses(s,"agent_onboard",R"({"topic":"examples","example":"nope"})","available: control_knob");refuses(s,"agent_onboard",R"({"topic":"examples","example":"hinged_case","query":"x"})","not both");
    const V form=data(s,"agent_onboard",R"({"topic":"form","detail":"guide"})");check(at(form,"detail").str=="guide"&&at(form,"available_examples").arr.size()==all.size()&&has(at(form,"look").dump(),"view:sheet"),"the form guide names the examples and says how to look");
    check(has(agentAuthoringOnboardingPack(),"Give the outer form one logic"),"agents start with the form guide");check(!s.designCompletionCheck(json(R"({"image_input":true})")).find("error"),"reading an example is not a design change");
}
}
int main(int argc,char** argv){
    const std::string group=argc>1?argv[1]:"all";
    try{
        if(group=="all"||group=="views")views();
        if(group=="all"||group=="motion")motion();
        if(group=="all"||group=="audit")audit();
        if(group=="all"||group=="finish")finish();
        if(group=="all"||group=="media")media();
        if(group=="all"||group=="examples")examples();
        std::cout<<"design-view-093d "<<group<<" "<<checks<<" checks passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<"FAILED after "<<checks<<" checks: "<<e.what()<<'\n';return 1;}
}
