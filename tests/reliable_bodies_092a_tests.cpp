// 092A (A.02/A.04/B.03/D.02): hollow walls and offsets of fully rounded bodies,
// fillet rejections that explain themselves, undo that reuses evaluated bodies,
// feature names in every inspection tool and an honest capability search.
// Kernel checks run in-process, so a crash in them fails the whole test.
#include "ark/occt_solid.hpp"
#include "ark/occt_modeling.hpp"
#include "ark/agent.hpp"
#include "ark/serialize.hpp"
#include "../src/occt/common.hpp"
#include <BRepCheck_Analyzer.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

using arkjson::Value;using namespace ark;namespace native=ark::occt;
namespace {
using V=Value;
const double pi=std::acos(-1.0);
int checks=0;
V json(const std::string& text){V v;if(!arkjson::parse(text,v))throw std::runtime_error("Invalid test JSON: "+text);return v;}
void check(bool ok,const std::string& message){++checks;if(!ok)throw std::runtime_error(message);}
void relative(double a,double b,double bound,const std::string& message){++checks;if(!(std::abs(a-b)<=std::abs(b)*bound))throw std::runtime_error(message+": got "+std::to_string(a)+", expected "+std::to_string(b));}
const V& at(const V& v,const char* key){const V* p=v.find(key);if(!p)throw std::runtime_error(std::string("Missing ")+key+" in "+v.dump().substr(0,400));return *p;}
bool has(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
double volume(const V& r){return at(at(r,"report"),"volume_mm3").num;}
V solid(const V& q){return native::modelSolidNative(q);}
V solid(const char* text){return solid(json(text));}
V on(const char* op,const V& source,const char* fields="{}"){V q=V::makeObj();q.set("op",V::makeStr(op));q.set("input_brep",at(source,"brep_base64"));q.set("input_topology",at(source,"topology"));for(const auto& kv:json(fields).obj)q.set(kv.first,kv.second);return q;}
V joined(const V& a,const V& b){V q=on("union",a);q.set("tool_brep",at(b,"brep_base64"));q.set("tool_topology",at(b,"topology"));return solid(q);}
std::string rejection(const std::function<V()>& call){++checks;try{(void)call();}catch(const std::exception& e){return e.what();}throw std::runtime_error("Accepted an invalid request");}
void rejects(const std::function<V()>& call,const std::string& expected){const auto text=rejection(call);if(!has(text,expected))throw std::runtime_error("Wrong rejection (expected '"+expected+"'): "+text);}
TopoDS_Shape shape(const V& result){return native::readBrep(at(result,"brep_base64").str);}
const V* ref(const V& result,const std::string& name){for(const auto& r:at(at(result,"topology"),"references").arr)if(at(r,"name").str==name)return &r;return nullptr;}

// Exact volumes of a box and a cylinder with every edge rounded by r.
double roundedBox(double a,double b,double c,double r){const double x=a-2*r,y=b-2*r,z=c-2*r;return x*y*z+2*r*(x*y+y*z+z*x)+pi*r*r*(x+y+z)+4./3.*pi*r*r*r;}
double roundedCylinder(double radius,double height,double r){const double core=radius-r;return pi*radius*radius*(height-2*r)+2*pi*(core*core*r+core*pi*r*r/2+2*r*r*r/3);}
// The two boundaries of a closed wall: their distance is the wall thickness.
double wallThickness(const V& result){
    const auto shells=native::shapes(shape(result),TopAbs_SHELL);if(shells.size()!=2)throw std::runtime_error("A closed wall needs an outer and an inner boundary");
    BRepExtrema_DistShapeShape distance(shells[0],shells[1]);if(!distance.IsDone())throw std::runtime_error("Wall distance failed");return distance.Value();
}
double planeX(const V& result,const std::string& name){const auto* r=ref(result,name);if(!r||at(*r,"status").str!="bound")throw std::runtime_error("Face is not bound: "+name);return at(at(*r,"descriptor"),"origin").arr[0].num;}
bool inside(const V& result,double x,double y,double z){BRepClass3d_SolidClassifier probe(shape(result),gp_Pnt(x,y,z),1e-6);return probe.State()==TopAbs_IN;}
V circleBody(double radius,double height){return solid(json("{\"op\":\"cylinder\",\"radius\":"+std::to_string(radius)+",\"height\":"+std::to_string(height)+"}"));}
V rounded(const V& body,double radius){return solid(on("fillet",body,("{\"selection\":\"sharp\",\"radius\":"+std::to_string(radius)+"}").c_str()));}
std::string flatEnd(const V& result,double z){for(const auto& r:at(at(result,"topology"),"references").arr){if(at(r,"kind").str!="face"||at(r,"status").str!="bound"||has(at(r,"name").str,"@ark."))continue;const V* d=r.find("descriptor");const V* n=d?d->find("normal"):nullptr;if(n&&n->arr[2].num*z>.999)return at(r,"name").str;}throw std::runtime_error("No flat end");}

void walls(){
    std::cerr<<"092A walls"<<std::endl;
    const auto box=solid(R"({"op":"box","width":120,"depth":70,"height":38})");
    // A shell without openings used to return the solid core as if it were the wall.
    relative(volume(solid(on("shell",box,R"({"thickness":-2})"))),120.*70*38-116.*66*34,1e-9,"closed inward wall of a sharp box");
    relative(volume(solid(on("shell",box,R"({"thickness":-2,"faces":["z_max"]})"))),120.*70*38-116.*66*36,1e-9,"the direct open construction is unchanged");
    check(!at(solid(on("shell",box,R"({"thickness":-2,"faces":["z_max"]})")),"report").find("shell"),"an unchanged construction keeps its report");
    for(double radius:{3.,6.,14.,18.}){
        const auto body=rounded(box,radius);const auto label=" at radius "+std::to_string(radius);relative(volume(body),roundedBox(120,70,38,radius),1e-9,"rounded box"+label);
        for(double wall:{1.5,2.5}){
            const std::string size=std::to_string(wall);const double cavity=roundedBox(120-2*wall,70-2*wall,38-2*wall,radius-wall);
            const auto closed=solid(on("shell",body,("{\"thickness\":-"+size+"}").c_str()));
            relative(volume(closed),volume(body)-cavity,1e-8,"closed wall"+label);relative(wallThickness(closed),wall,1e-6,"constant wall"+label);
            relative(volume(solid(on("offset",body,("{\"distance\":-"+size+"}").c_str()))),cavity,1e-8,"inward offset"+label);
            relative(volume(solid(on("offset",body,("{\"distance\":"+size+"}").c_str()))),roundedBox(120+2*wall,70+2*wall,38+2*wall,radius+wall),1e-8,"outward offset"+label);
            const auto open=solid(on("shell",body,("{\"thickness\":-"+size+",\"faces\":[\"z_min\"]}").c_str()));
            const double flat=(120-2*radius)*(70-2*radius);
            relative(volume(open),volume(body)-cavity-flat*wall,1e-8,"wall open at a tangent face"+label);
            check(native::shapes(shape(open),TopAbs_SHELL).size()==1&&BRepCheck_Analyzer(shape(open)).IsValid(),"an opening joins both boundaries"+label);
            check(at(at(at(open,"report"),"shell"),"construction").str=="offset_cut","the report names the construction");
            // The flat inner face has the outline of the flat outer one, so the opening consumes the outer face completely.
            const auto* opened=ref(open,"z_min");check(opened&&at(*opened,"status").str=="deleted","the opened flat face is gone, and says so");
            check(std::abs(planeX(open,"x_max")-(120-wall))<1e-6,"a face name follows the new wall, as in the direct construction");
        }
    }
    const auto outward=solid(on("shell",rounded(box,6),R"({"thickness":2})"));
    relative(volume(outward),roundedBox(124,74,42,8)-roundedBox(120,70,38,6),1e-8,"closed outward wall");
    check(at(at(at(outward,"report"),"shell"),"construction").str=="offset_wall","a closed wall needs no Boolean");
    check(std::abs(planeX(outward,"x_max")-122)<1e-6&&at(at(*ref(outward,"x_max"),"descriptor"),"normal").arr[0].num>.999,"an outward wall names its new outer side");
    // The construction may change with an upstream edit; the named side must not.
    const auto direct=solid(on("shell",solid(on("fillet",box,R"({"edges":["edge.z.xmin.ymin","edge.z.xmax.ymin","edge.z.xmin.ymax","edge.z.xmax.ymax"],"radius":6})")),R"({"thickness":-2,"faces":["z_max"]})"));
    const auto proved=solid(on("shell",rounded(box,6),R"({"thickness":-2,"faces":["z_max"]})"));
    check(!at(direct,"report").find("shell")&&at(proved,"report").find("shell"),"the two bodies use different constructions");
    for(const char* name:{"x_min","x_max"})relative(planeX(direct,name)+1,planeX(proved,name)+1,1e-9,std::string("both constructions name the same side: ")+name);
    // A tangent opening beside two sharp ones that meet at a corner: no bar may stay there.
    const auto tray=solid(on("fillet",box,R"({"edges":["edge.x.ymin.zmin","edge.x.ymax.zmin","edge.y.xmin.zmin","edge.y.xmax.zmin"],"radius":6})"));
    const auto sleeve=solid(on("shell",tray,R"({"thickness":-2,"faces":["z_min","z_max"]})"));
    check(at(at(at(sleeve,"report"),"shell"),"construction").str=="direct_cut","a sharp opening is built directly and the tangent one is cut");
    check(!inside(sleeve,60,35,1)&&!inside(sleeve,60,35,37)&&inside(sleeve,60,1,20)&&inside(sleeve,1,35,20),"both ends are open and the walls stand");
    // OCCT returns the untouched source here, which used to be published as a shelled body.
    const auto side=solid(on("shell",tray,R"({"thickness":-2,"faces":["x_max"]})"));check(inside(side,60,1,20)&&!inside(side,60,35,20)&&!inside(side,119,35,20),"a side opening beside a rounded edge hollows the body");
    // Openings that meet at a corner: walls on two sides, a floor, and no bar of material left between them.
    const auto two=solid(on("shell",tray,R"({"thickness":-2,"faces":["z_max","x_max"]})"));
    check(!inside(two,119,35,37)&&!inside(two,119,35,20)&&!inside(two,60,35,37)&&inside(two,60,35,1)&&inside(two,60,1,20)&&inside(two,1,35,20)&&inside(two,119,1,37),"the corner between two openings is open and the walls stand");
    const auto three=solid(on("shell",tray,R"({"thickness":-2,"faces":["z_min","z_max","x_max"]})"));
    check(!inside(three,119,35,37)&&!inside(three,60,35,1)&&inside(three,60,1,20)&&inside(three,1,35,20),"a third, tangent opening joins them");
    relative(volume(two)-volume(three),108.*58*2,1e-8,"the third opening removes exactly the flat floor");
    const auto capped=solid(on("shell",tray,R"({"thickness":2,"faces":["z_max","x_max"]})"));check(!inside(capped,121,35,39)&&!inside(capped,121,35,20)&&inside(capped,60,-1,20)&&inside(capped,-1,35,20),"an outward wall opens its rounded corner as well");
    const auto corner=solid(on("shell",box,R"({"thickness":-2,"faces":["z_max","x_max"]})"));
    check(!inside(corner,119,35,37)&&inside(corner,60,1,20),"adjacent openings of a sharp body open their corner");
    const auto outwardOpen=solid(on("shell",rounded(box,6),R"({"thickness":2,"faces":["z_max"]})"));
    relative(volume(outwardOpen),roundedBox(124,74,42,8)-roundedBox(120,70,38,6)-108.*58*2,1e-8,"outward wall open at a tangent face");
    const auto both=solid(on("shell",rounded(box,6),R"({"thickness":-2,"faces":["z_min","z_max"]})"));
    relative(volume(both),roundedBox(120,70,38,6)-roundedBox(116,66,34,4)-2*108.*58*2,1e-8,"two tangent openings");

    const auto drum=rounded(circleBody(45,38),14);relative(volume(drum),roundedCylinder(45,38,14),1e-9,"rounded cylinder");
    relative(volume(solid(on("shell",drum,R"({"thickness":-2})"))),volume(drum)-roundedCylinder(43,34,12),1e-7,"closed wall of a rounded cylinder");
    const std::string end=flatEnd(drum,-1);const auto cup=solid(on("shell",drum,("{\"thickness\":-2,\"faces\":[\""+end+"\"]}").c_str()));
    relative(volume(cup),volume(drum)-roundedCylinder(43,34,12)-pi*31*31*2,1e-7,"rounded cylinder open at one end");
}
void freeform(){
    std::cerr<<"092A free-form walls"<<std::endl;
    // A free-form outline: no closed-form volume, so check the wall itself.
    V profile=json(R"({"frame":[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1],"entities":[]})"),entities=V::makeArr();
    const double anchors[8][2]={{-75,0},{-55,38},{0,45},{55,38},{75,0},{55,-38},{0,-45},{-55,-38}};
    for(int i=0;i<8;++i){const auto* p0=anchors[(i+7)%8];const auto* p1=anchors[i];const auto* p2=anchors[(i+1)%8];const auto* p3=anchors[(i+2)%8];V e=V::makeObj(),controls=V::makeArr();e.set("kind",V::makeStr("bezier"));e.set("name",V::makeStr("o"+std::to_string(i)));
        const double c[4][2]={{p1[0],p1[1]},{p1[0]+(p2[0]-p0[0])/6,p1[1]+(p2[1]-p0[1])/6},{p2[0]-(p3[0]-p1[0])/6,p2[1]-(p3[1]-p1[1])/6},{p2[0],p2[1]}};
        for(const auto& q:c){V point=V::makeArr();point.arr={V::makeNum(q[0]),V::makeNum(q[1])};controls.arr.push_back(point);}e.set("points",controls);entities.arr.push_back(e);}
    profile.set("entities",entities);V request=json(R"({"op":"extrude","depth":38})");request.set("profile",profile);
    const auto pod=rounded(solid(request),6);
    const auto podWall=solid(on("shell",pod,R"({"thickness":-2})"));relative(wallThickness(podWall),2,5e-4,"free-form closed wall");relative(at(at(at(podWall,"report"),"shell"),"least_wall_mm").num,wallThickness(podWall),1e-9,"the report states the measured wall");
    const auto podOpen=solid(on("shell",pod,("{\"thickness\":-2,\"faces\":[\""+flatEnd(pod,-1)+"\"]}").c_str()));
    // Equal requests publish equal bytes, whatever the allocator did in between.
    std::vector<std::string> noise;
    for(int run=1;run<4;++run){for(int i=0;i<run*97;++i)noise.emplace_back(64+i*7,'x');
        check(at(solid(on("shell",pod,R"({"thickness":-2})")),"brep_base64").str==at(podWall,"brep_base64").str,"a closed free-form wall repeats byte for byte");
        check(at(solid(on("shell",pod,("{\"thickness\":-2,\"faces\":[\""+flatEnd(pod,-1)+"\"]}").c_str())),"brep_base64").str==at(podOpen,"brep_base64").str,"an open free-form wall repeats byte for byte");}
    check(volume(podOpen)<volume(podWall)&&native::shapes(shape(podOpen),TopAbs_SHELL).size()==1,"free-form body opens at its flat end");
}
void refusedWalls(){
    std::cerr<<"092A refused walls"<<std::endl;
    const auto body=rounded(solid(R"({"op":"box","width":120,"depth":70,"height":38})"),3);
    // The wall is thicker than the edge radius: the inner boundary would fold.
    for(const char* fields:{R"({"thickness":-4})",R"({"thickness":-4,"faces":["z_min"]})",R"({"thickness":-25})"}){const auto text=rejection([&]{return solid(on("shell",body,fields));});check(has(text,"an edge radius is smaller than the distance"),"a refused wall says why: "+text);}
    (void)rejection([&]{return solid(on("offset",body,R"({"distance":-25})"));});
    // A wall only slightly thicker than the radius is refused as well, not absorbed by the measuring tolerance.
    const auto slight=rejection([&]{return solid(on("shell",body,R"({"thickness":-3.05})"));});check(has(slight,"an edge radius is smaller than the distance"),"a slight fold is refused: "+slight);
    // Two inner faces lying on each other are not a cavity.
    const auto slab=joined(solid(R"({"op":"box","width":40,"depth":40,"height":20})"),solid(on("transform",solid(R"({"op":"box","width":60,"depth":40,"height":4})"),R"({"frame":[1,0,0,0,0,1,0,0,0,0,1,0,30,0,0,1]})")));
    const auto flap=rejection([&]{return solid(on("shell",slab,R"({"thickness":-2})"));});check(has(flap,"Shell wall offset"),"a zero-thickness cavity is refused: "+flap);
    // A document saved by an earlier version holds the solid core as a valid result.
    const auto plain=solid(R"({"op":"box","width":60,"depth":40,"height":30})");V saved=solid(on("offset",plain,R"({"distance":-2})")),request=json(R"({"operation":"model_solid"})");request.set("request",on("shell",plain,R"({"thickness":-2})"));
    rejects([&]{return native::restoreNativeResult(request,saved);},"normal derivation replay");
    V kept=json(R"({"operation":"model_solid"})");kept.set("request",on("shell",plain,R"({"thickness":-2,"faces":["z_max"]})"));
    rejects([&]{return native::restoreNativeResult(kept,plain);},"not a wall of its source");
    relative(volume(native::restoreNativeResult(kept,solid(at(kept,"request")))),60*40*30-56*36*28,1e-9,"an open shell still restores");
    const auto unknown=rejection([&]{return solid(on("shell",body,R"({"thickness":-1,"faces":["top"]})"));});
    check(has(unknown,"Unknown semantic face name \"top\"")&&has(unknown,"z_max")&&has(unknown,"x_min"),"an unknown face lists the names that exist: "+unknown);
    const auto edge=rejection([&]{return solid(on("fillet",solid(R"({"op":"box","width":10,"depth":10,"height":10})"),R"({"edges":["edge.0"],"radius":1})"));});
    check(has(edge,"Unknown semantic edge name \"edge.0\"")&&has(edge,"edge.x.ymin.zmin"),"an unknown edge lists the names that exist: "+edge);
    const auto gone=rejection([&]{return solid(on("fillet",body,R"({"edges":["edge.x.ymin.zmin"],"radius":1})"));});
    check(has(gone,"not a bound edge")&&has(gone,"edge.x.ymin.zmin"),"a consumed edge is named with its status: "+gone);
}
void rejectedFillets(){
    std::cerr<<"092A rejected fillets"<<std::endl;
    // The diagnostics of this rejection used to read a contour OCCT does not list and end the worker.
    const auto corner=joined(solid(R"({"op":"box","width":60,"depth":60,"height":20})"),circleBody(18,50));
    for(int radius:{3,4,5})rejects([&]{return solid(on("fillet",corner,("{\"selection\":\"sharp\",\"radius\":"+std::to_string(radius)+"}").c_str()));},"Native fillet failed");
    const auto drum=circleBody(45,38);
    check(!has(rejection([&]{return solid(on("fillet",drum,R"({"selection":"sharp","radius":21})"));}),"builds on these edges"),"no search unless the caller asks for advice");
    struct Advice {Advice(){native::setFailureAdvice092(true);}~Advice(){native::setFailureAdvice092(false);}} advice;
    const auto text=rejection([&]{return solid(on("fillet",drum,R"({"selection":"sharp","radius":21})"));});const std::string marker="; radius ";const auto start=text.find(marker);
    check(start!=std::string::npos&&has(text,"not applied"),"a rejected radius names one that builds: "+text);
    const double suggested=std::stod(text.substr(start+marker.size()));check(suggested>12&&suggested<19.0001,"the suggestion is close to the geometric limit of 19 mm: "+text);
    check(volume(rounded(drum,suggested))>0,"the suggested radius does build");
    const auto bevel=rejection([&]{return solid(on("chamfer",solid(R"({"op":"box","width":20,"depth":20,"height":10})"),R"({"selection":"all","distance":9})"));});
    check(has(bevel,"; distance ")&&has(bevel,"not applied"),"a rejected chamfer names a distance that builds: "+bevel);
}
V payload(const V& response){return at(response,"structuredContent");}
V call(AgentSession& s,const char* tool,const V& args,bool ok=true){const auto r=s.call(tool,args);const bool failed=at(r,"isError").b;if(failed==ok)throw std::runtime_error(std::string(tool)+(ok?" failed: ":" was accepted: ")+payload(r).dump().substr(0,700));++checks;return payload(r);}
V apply(AgentSession& s,const char* commands,bool ok=true){V args=V::makeObj();args.set("expected_revision",V::makeNum((double)s.revision));args.set("commands",json(commands));return call(s,"doc_apply",args,ok);}
std::map<u64,std::string> geometry(const Document& d){std::map<u64,std::string> out;for(const auto& body:d.evalBodies)if(const auto* brep=body.nativeData.find("brep_base64"))out[body.id]=brep->str;return out;}

void session(){
    std::cerr<<"092A session"<<std::endl;
    AgentSession s;apply(s,R"([{"op":"param.set","name":"wall","expr":"2"},
      {"op":"feature.add","type":"native_solid","name":"Block","native":{"op":"box"},"p":{"width":120,"depth":70,"height":38}},
      {"op":"feature.add","type":"native_solid","name":"Round","inputs":["Block"],"native":{"op":"fillet","selection":"all"},"p":{"radius":6}},
      {"op":"feature.add","type":"native_solid","name":"Case","inputs":["Round"],"native":{"op":"shell","faces":["z_min"]},"p":{"thickness":"-wall"}},
      {"op":"feature.add","type":"native_solid","name":"Pin","native":{"op":"cylinder"},"p":{"radius":3,"height":12}}])");
    for(const auto& r:s.document.lastResults)check(r.ok,"case feature "+r.error);
    const auto original=geometry(s.document);
    apply(s,R"([{"op":"param.set","name":"wall","expr":"3"}])");const auto thicker=geometry(s.document);check(original!=thicker,"the wall parameter changes the case");
    auto undo=call(s,"doc_undo",V::makeObj());
    check(at(undo,"features_evaluated").num==1&&at(undo,"features_reused").num==3,"undo evaluates only the changed feature: "+undo.dump().substr(0,300));
    check(geometry(s.document)==original,"undo restores the exact geometry");
    auto redo=call(s,"doc_redo",V::makeObj());check(at(redo,"features_evaluated").num==1&&geometry(s.document)==thicker,"redo evaluates only the changed feature");
    // The reused state must equal a cold evaluation of the same authoring.
    Document cold;std::string error;check(documentFromJson(documentToJson(s.document,false,false),cold,&error),"reload: "+error);cold.recompute();check(geometry(cold)==thicker,"reused bodies match a cold rebuild");
    // Undo of a new feature, then another feature in its place.
    apply(s,R"([{"op":"feature.add","type":"native_solid","name":"Extra","native":{"op":"box"},"p":{"width":4,"depth":4,"height":4}}])");call(s,"doc_undo",V::makeObj());
    apply(s,R"([{"op":"feature.add","type":"native_solid","name":"Extra","native":{"op":"box"},"p":{"width":9,"depth":4,"height":4}}])");
    V probe=V::makeObj();probe.set("id",V::makeStr("Extra"));probe.set("detail",V::makeStr("properties"));check(has(call(s,"native_inspect",probe).dump(),"\"volume_mm3\":144"),"a new feature is not served an undone body");
    const auto history=call(s,"history_info",V::makeObj());const auto& nodes=at(history,"nodes").arr;V restore=V::makeObj();restore.set("id",at(nodes.back(),"id"));restore.set("expected_revision",V::makeNum((double)s.revision));
    const auto restored=call(s,"iteration_restore",restore);check(at(restored,"features_evaluated").num+at(restored,"features_reused").num==at(restored,"feature_count").num,"restore accounts for every feature");
    {Document again;check(documentFromJson(documentToJson(s.document,false,false),again,&error),"restored reload: "+error);again.recompute();check(geometry(again)==geometry(s.document),"a restored iteration matches a cold rebuild");}

    AgentSession t;apply(t,R"([{"op":"feature.add","type":"native_solid","name":"Plate","native":{"op":"box"},"p":{"width":40,"depth":30,"height":5}}])");
    for(const char* tool:{"reference_inspect","mesh_inspect","mesh_get"}){V byId=V::makeObj(),byName=V::makeObj();byId.set("id",V::makeNum(1));byName.set("id",V::makeStr("Plate"));check(call(t,tool,byId).dump()==call(t,tool,byName).dump(),std::string(tool)+" accepts a feature name");}
    const auto file=std::filesystem::temp_directory_path()/("ark-092a-"+std::to_string((unsigned long long)std::hash<std::string>{}(std::to_string(reinterpret_cast<std::uintptr_t>(&t))))+".step");
    V step=V::makeObj();step.set("id",V::makeStr("Plate"));step.set("path",V::makeStr(file.string()));call(t,"export_step",step);check(std::filesystem::exists(file),"export_step writes by name");std::filesystem::remove(file);
    V wrong=V::makeObj();wrong.set("id",V::makeStr("Plat"));const auto missing=call(t,"snapshot",wrong,false);check(has(at(missing,"error").str,"existing feature names: Plate"),"an unknown name lists the existing ones");
    V picture=V::makeObj();picture.set("id",V::makeStr("Plate"));check(at(call(t,"snapshot",picture),"id").num==1,"snapshot accepts a feature name");
    // A name that exists only in a prepared candidate resolves there.
    V draft=json(R"({"commands":[{"op":"feature.add","type":"native_solid","name":"Draft","native":{"op":"box"},"p":{"width":5,"depth":5,"height":5}}]})");draft.set("expected_revision",V::makeNum((double)t.revision));
    const auto preview=call(t,"doc_preview",draft);V view=json(R"({"id":"Draft"})");view.set("candidate_id",at(preview,"candidate_id"));view.set("expected_revision",V::makeNum((double)t.revision));check(at(call(t,"snapshot",view),"id").num==2,"a candidate snapshot accepts the new name");
    V late=json(R"({"id":"Nothing"})");late.set("expected_revision",V::makeNum((double)t.revision+5));check(has(at(call(t,"snapshot",late,false),"error").str,"Revision conflict"),"a stale caller hears about the revision first");
    // A rejected radius through the agent route carries the suggestion.
    const auto refused=apply(t,R"([{"op":"feature.add","type":"native_solid","name":"TooRound","inputs":["Plate"],"native":{"op":"fillet","selection":"all"},"p":{"radius":4}}])",false);
    check(has(at(refused,"error").str,"not applied"),"doc_apply names a radius that builds: "+at(refused,"error").str);
}
void search(){
    std::cerr<<"092A capability search"<<std::endl;
    AgentSession s;auto find=[&](const char* query){V args=json(R"({"topic":"commands"})");args.set("query",V::makeStr(query));return call(s,"agent_onboard",args);};
    auto state=[&](const char* query,const char* id){const V found=find(query);for(const auto& row:at(found,"commands").arr)if(at(row,"id").str==id)return at(row,"state").str;return std::string();};
    check(state("lattice","can:lattice")=="absent","lattice: "+find("lattice").dump().substr(0,1500));check(state("gyroid infill","can:lattice")=="absent","a missing generator is reported as absent");
    check(state("emboss text logo","can:text")=="partial"&&state("thread helical","can:thread")=="partial","partial support is stated");
    check(state("fillet","can:fillet")=="available"&&state("turntable","can:camera_path")=="absent"&&state("keyframe","can:animation")=="available","usual names lead to the operation");
    auto first=[&](const char* query){const V found=find(query);const auto& rows=at(found,"commands").arr;return rows.empty()?std::string("nothing"):at(rows.front(),"id").str;};
    check(first("union")=="can:boolean"&&first("fuse")=="can:boolean"&&first("cut")!="can:section"&&first("export")!="can:gltf","an absent or side topic never leads the real operation: "+first("union")+" "+first("fuse")+" "+first("cut")+" "+first("export"));
    const auto loose=find("chocolate fillet");check(at(loose,"match").str=="some_words"&&!at(loose,"commands").arr.empty(),"a partly matching query still helps");
    const auto none=find("zzqqxx");check(at(none,"match").str=="none"&&at(none,"commands").arr.empty()&&!at(none,"hint").str.empty(),"an unmatched query says so");
    check(!find("sculpt brush").find("match"),"a full match has no notice");
    const auto topics=at(call(s,"agent_onboard",json(R"({"topic":"overview"})")),"available_topics").dump();
    for(const char* id:{"fillet","boolean","extrude","hole","chamfer","shell","offset","draft","mirror","pattern","loft_sweep","sculpt","thread","text","knurl","lattice","implicit","gear_teeth","animation","camera_path","video","render","section","interference","wall_check","subd","gltf","inverse_kinematics"}){
        V args=json(R"({"topic":"commands"})");args.set("command",V::makeStr(std::string("can:")+id));const auto entry=at(call(s,"agent_onboard",args),"command");
        check(has(topics,"\""+at(at(at(entry,"documentation"),"arguments"),"topic").str+"\""),std::string("documented topic exists for ")+id);}
}
}
int main(int argc,char** argv){
    const std::string group=argc>1?argv[1]:"all";
    try{
        if(group=="all"||group=="walls")walls();
        if(group=="all"||group=="freeform")freeform();
        if(group=="all"||group=="refusals"){refusedWalls();rejectedFillets();}
        if(group=="all"||group=="session"){session();search();}
        std::cout<<"reliable-bodies-092a "<<group<<" "<<checks<<" checks passed\n";return 0;
    }catch(const Standard_Failure& e){std::cerr<<"FAILED after "<<checks<<" checks: "<<e.what()<<'\n';return 1;}
    catch(const std::exception& e){std::cerr<<"FAILED after "<<checks<<" checks: "<<e.what()<<'\n';return 1;}
}
