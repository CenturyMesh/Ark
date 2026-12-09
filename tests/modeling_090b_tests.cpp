// 090B (B.02/B.03): new exact solid, surface and curve operations. Kernel calls
// run in-process (ark-occt); the session test runs the host wiring through the
// native worker, then saves and reopens the document.
#include "ark/occt_solid.hpp"
#include "ark/occt_modeling.hpp"
#include "ark/agent.hpp"
#include "ark/serialize.hpp"
#include "../src/occt/common.hpp"
#include <BRepAdaptor_Surface.hxx>
#include <TopoDS.hxx>
#include <cmath>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

using arkjson::Value;using namespace ark;namespace native=ark::occt;
namespace {
using V=Value;
const double pi=std::acos(-1.0);
int checks=0;
V json(const char* text){V v;if(!arkjson::parse(text,v))throw std::runtime_error(std::string("Invalid test JSON: ")+text);return v;}
void check(bool ok,const std::string& message){++checks;if(!ok)throw std::runtime_error(message);}
void close(double a,double b,double tolerance,const std::string& message){++checks;if(!(std::abs(a-b)<=tolerance))throw std::runtime_error(message+": got "+std::to_string(a)+", expected "+std::to_string(b));}
void relative(double a,double b,double bound,const std::string& message){close(a,b,std::abs(b)*bound,message);}
const V& at(const V& v,const char* key){const V* p=v.find(key);if(!p)throw std::runtime_error(std::string("Missing ")+key+" in "+v.dump().substr(0,400));return *p;}
double volume(const V& r){return at(at(r,"report"),"volume_mm3").num;}
double area(const V& r){return at(at(r,"report"),"area_mm2").num;}
double length(const V& r){return at(at(r,"report"),"length_mm").num;}
const V& receipt(const V& r){return at(at(r,"report"),"modeling_090b");}
V solid(V q){return native::modelSolidNative(q);}
V solid(const char* text){return solid(json(text));}
V model(V q){return native::modelSurfaceNative(q);}
V model(const char* text){return model(json(text));}
V with(V q,const char* fields){const auto extra=json(fields);for(const auto& kv:extra.obj)q.set(kv.first,kv.second);return q;}
V on(const char* op,const V& source,const char* fields="{}"){V q=V::makeObj();q.set("op",V::makeStr(op));q.set("input_brep",at(source,"brep_base64"));q.set("input_topology",at(source,"topology"));return with(q,fields);}
void tool(V& q,const V& source){q.set("tool_brep",at(source,"brep_base64"));q.set("tool_topology",at(source,"topology"));}
V surfaceOn(const char* op,const V& source,const char* fields="{}"){V q=V::makeObj();q.set("op",V::makeStr(op));q.set("input_brep",at(source,"brep_base64"));return with(q,fields);}
const V* ref(const V& result,const std::string& name){for(const auto& r:at(at(result,"topology"),"references").arr)if(at(r,"name").str==name)return &r;return nullptr;}
bool bound(const V& result,const std::string& name){const V* r=ref(result,name);return r&&at(*r,"status").str=="bound";}
void rejects(const std::function<V()>& call,const std::string& expected){
    ++checks;try{(void)call();}catch(const std::exception& e){if(std::string(e.what()).find(expected)==std::string::npos)throw std::runtime_error("Wrong rejection (expected '"+expected+"'): "+e.what());return;}
    throw std::runtime_error("Accepted an invalid request; expected rejection: "+expected);
}
std::string firstNonPlanarFace(const V& result){for(const auto& r:at(at(result,"topology"),"references").arr){if(at(r,"kind").str!="face"||at(r,"status").str!="bound")continue;const V* d=r.find("descriptor");if(d&&d->find("surface_type"))return at(r,"name").str;}throw std::runtime_error("No curved face reference");}
const char* identity="[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]";
V circleProfile(double radius){V p=json(R"({"entities":[{"kind":"circle","center":[0,0],"name":"rim"}]})");p.set("frame",json(identity));V e=p.find("entities")->arr[0];e.set("radius",V::makeNum(radius));V list=V::makeArr();list.arr.push_back(e);p.set("entities",list);return p;}

void primitives(){
    std::cerr<<"090B primitives"<<std::endl;
    const auto wedge=solid(R"({"op":"wedge","width":40,"depth":20,"height":10,"top_width":10})");
    close(volume(wedge),5000,1e-6,"wedge exact volume");for(const char* name:{"z_min","z_max","x_min","x_max","y_min","y_max"})check(bound(wedge,name),std::string("wedge face ")+name);
    relative(at(receipt(wedge),"expected_volume_mm3").num,5000,1e-12,"wedge receipt");
    const auto ridge=solid(R"({"op":"wedge","width":40,"depth":20,"height":10})");close(volume(ridge),4000,1e-6,"ridge wedge volume");check(!ref(ridge,"z_max")&&at(at(ridge,"report"),"faces").num==5,"ridge wedge has five faces and no top");
    rejects([]{return solid(R"({"op":"wedge","width":40,"depth":20,"height":10,"top_width":40})");},"top_width");
    rejects([]{return solid(R"({"op":"wedge","width":40,"depth":20,"height":10,"slope":3})");},"Unknown wedge field: slope");
    const auto frustum=solid(R"({"op":"frustum","width":40,"depth":30,"height":10,"top_width":20,"top_depth":10})");close(volume(frustum),10./6.*(1200+60*40+200),1e-6,"frustum prismatoid volume");
    const auto sheared=solid(R"({"op":"frustum","width":40,"depth":30,"height":10,"top_width":20,"top_depth":10,"top_dx":5,"top_dy":-3})");close(volume(sheared),10./6.*(1200+60*40+200),1e-6,"sheared frustum keeps section areas");
    for(const char* name:{"z_min","z_max","x_min","x_max","y_min","y_max"})check(bound(sheared,name),std::string("frustum face ")+name);
    const auto pyramid=solid(R"({"op":"frustum","width":40,"depth":30,"height":12,"top_width":0,"top_depth":0})");close(volume(pyramid),4800,1e-6,"pyramid volume");check(at(at(pyramid,"report"),"faces").num==5&&at(receipt(pyramid),"apex").b,"pyramid apex");
    rejects([]{return solid(R"({"op":"frustum","width":40,"depth":30,"height":12,"top_width":-1,"top_depth":0})");},"nonnegative");
    const auto hex=solid(R"({"op":"polygon_prism","sides":6,"across_flats":20,"height":5})");close(volume(hex),1000*std::sqrt(3.),1e-6,"hexagonal prism volume");check(at(at(hex,"report"),"faces").num==8&&bound(hex,"side.5")&&bound(hex,"cap.end"),"hex prism names");
    rejects([]{return solid(R"({"op":"polygon_prism","sides":6,"radius":10,"across_flats":20,"height":5})");},"exactly one");
    rejects([]{return solid(R"({"op":"polygon_prism","sides":2,"radius":10,"height":5})");},"sides");
}
void taper(){
    std::cerr<<"090B taper_extrude"<<std::endl;
    V q=json(R"({"op":"taper_extrude","depth":10,"angle":10})");q.set("profile",circleProfile(10));const auto cone=solid(q);
    const double r1=10-10*std::tan(10*pi/180);relative(volume(cone),pi*10/3.*(100+10*r1+r1*r1),1e-7,"tapered circle is an exact cone frustum");check(bound(cone,"cap.start")&&bound(cone,"cap.end")&&bound(cone,"side.rim"),"taper names caps and side");
    V square=json(R"({"op":"taper_extrude","depth":10,"angle":5,"profile":{"entities":[{"kind":"polyline","name":"edge","points":[[-10,-10],[10,-10],[10,10],[-10,10],[-10,-10]]}]}})");
    const auto pyramidal=solid(square);const double a1=20-20*std::tan(5*pi/180);relative(volume(pyramidal),10/3.*(400+a1*a1+20*a1),1e-7,"tapered square frustum volume");check(bound(pyramidal,"side.edge.0")&&bound(pyramidal,"side.edge.3"),"taper side names follow profile edges");
    square.set("angle",V::makeNum(-5));const double a2=20+20*std::tan(5*pi/180);relative(volume(solid(square)),10/3.*(400+a2*a2+20*a2),1e-7,"negative taper widens");
    square.set("angle",V::makeNum(0));rejects([&]{return solid(square);},"nonzero");
    q.set("angle",V::makeNum(50));rejects([&]{return solid(q);},"cannot offset the profile by");
}
void pipes(){
    std::cerr<<"090B pipe, pipe_cut"<<std::endl;
    const auto line=model(R"({"op":"curve","start":[0,0,0],"segments":[{"kind":"line","to":[0,0,50]}]})");
    const auto rod=solid(on("pipe",line,R"({"radius":3})"));relative(volume(rod),450*pi,1e-6,"straight pipe volume");check(bound(rod,"cap.start")&&bound(rod,"cap.end")&&bound(rod,"side.outer"),"pipe names");
    const auto tube=solid(on("pipe",line,R"({"radius":3,"inner_radius":2})"));relative(volume(tube),250*pi,1e-6,"hollow pipe volume");check(bound(tube,"side.inner"),"hollow pipe bore name");
    rejects([&]{return solid(on("pipe",line,R"({"radius":3,"inner_radius":3})"));},"inner_radius");
    const auto helix=model(R"({"op":"helix","radius":20,"pitch":10,"turns":2})");
    const auto spring=solid(on("pipe",helix,R"({"radius":2})"));const double analytic=2*std::sqrt(std::pow(2*pi*20,2)+100);
    relative(volume(spring),4*pi*analytic,2e-4,"helical spring follows the tube formula");check(at(receipt(spring),"tube_formula_relative_deviation").num<=1e-4,"spring receipt deviation");
    rejects([&]{return solid(on("pipe",helix,R"({"radius":25})"));},"bend radius");
    const auto block=solid(R"({"op":"box","width":40,"depth":40,"height":20})");const auto path=model(R"({"op":"curve","start":[-1,20,20],"segments":[{"kind":"line","to":[41,20,20]}]})");
    auto channel=on("pipe_cut",block,R"({"radius":3})");tool(channel,path);const auto grooved=solid(channel);relative(volume(grooved),32000-180*pi,1e-6,"half-round channel volume");
    check(at(receipt(grooved),"reference_namespace").str=="channel","channel namespace");
}
void capped(){
    std::cerr<<"090B cap_surface"<<std::endl;
    V q=json(R"({"op":"extrude_surface","distance":10,"solid":false})");q.set("profile",circleProfile(5));const auto wall=model(q);
    const auto can=solid(on("cap_surface",wall));relative(volume(can),250*pi,1e-7,"capped open cylinder volume");check(at(receipt(can),"caps").num==2&&bound(can,"cap.0")&&bound(can,"cap.1"),"two planar caps named");
    // Equal x and y centroids: z decides, so cap.0 is the z=0 cap.
    close(at(at(*ref(can,"cap.0"),"descriptor"),"origin").arr[2].num,0,1e-9,"cap.0 is the lower cap");close(at(at(*ref(can,"cap.1"),"descriptor"),"origin").arr[2].num,10,1e-9,"cap.1 is the upper cap");
    check(at(receipt(can),"area_conservation_checked").b&&at(receipt(can),"max_cap_planarity_deviation_mm").num<=1e-7,"cap receipt measures closure and planarity");
    rejects([]{return solid(on("cap_surface",solid(R"({"op":"box","width":5,"depth":5,"height":5})")));},"open surface");
    const auto warped=model(R"({"op":"surface_nurbs","poles":[[[0,0,0],[0,10,2],[0,20,0],[0,30,1]],[[10,0,1],[10,10,4],[10,20,3],[10,30,0]],[[20,0,0],[20,10,2],[20,20,5],[20,30,2]],[[30,0,2],[30,10,0],[30,20,1],[30,30,0]]]})");
    rejects([&]{return solid(on("cap_surface",warped));},"not planar");
}
void edits(){
    std::cerr<<"090B scale, scale_xyz, push_pull"<<std::endl;
    const auto box=solid(R"({"op":"box","width":10,"depth":20,"height":30})");
    const auto doubled=solid(on("scale",box,R"({"factor":2})"));close(volume(doubled),48000,1e-4,"uniform scale cubes the volume");check(bound(doubled,"z_max")&&bound(doubled,"edge.x.ymin.zmin"),"uniform scale keeps semantic names");close(at(at(doubled,"report"),"bounds_mm").arr[5].num,60,1e-7,"scale about origin");
    const auto centered=solid(on("scale",box,R"({"factor":0.5,"cx":5,"cy":10,"cz":15})"));close(at(at(centered,"report"),"bounds_mm").arr[0].num,2.5,1e-7,"scale about an explicit centre");
    rejects([&]{return solid(on("scale",box,R"({"factor":1})"));},"differ from 1");
    // A planar axis reference stores its origin; scaling must move it.
    const auto rect=solid(R"({"op":"rect_tube","width":20,"height":10,"wall":2,"segments":[{"kind":"line","length":50}]})");const auto& originBefore=at(at(*ref(rect,"axis"),"descriptor"),"origin").arr;
    const auto grown=solid(on("scale",rect,R"({"factor":2,"cx":5,"cy":5,"cz":5})"));const auto& originAfter=at(at(*ref(grown,"axis"),"descriptor"),"origin").arr;
    for(size_t i=0;i<3;++i)close(originAfter[i].num,5+2*(originBefore[i].num-5),1e-9,"scaled axis reference origin");
    const auto cylinder=solid(R"({"op":"cylinder","radius":5,"height":10})");
    const auto ellipse=solid(on("scale_xyz",cylinder,R"({"sx":2,"sy":3,"sz":0.5})"));relative(volume(ellipse),750*pi,1e-7,"non-uniform scale multiplies volume by sx*sy*sz");check(bound(ellipse,"side")&&bound(ellipse,"cap.end"),"non-uniform scale keeps semantic names");check(at(receipt(ellipse),"faces_converted_to_exact_bspline").b,"non-uniform scale disclosed B-spline conversion");
    rejects([&]{return solid(on("scale_xyz",cylinder,R"({"sx":2,"sy":2,"sz":2})"));},"use op scale");
    const auto cube=solid(R"({"op":"box","width":10,"depth":10,"height":10})");
    const auto taller=solid(on("push_pull",cube,R"({"face":"z_max","distance":5})"));close(volume(taller),1500,1e-6,"push_pull adds face area x distance");check(bound(taller,"push_pull.cap"),"push_pull cap named");
    const auto shorter=solid(on("push_pull",cube,R"({"face":"z_max","distance":-4})"));close(volume(shorter),600,1e-6,"push_pull pocket removes face area x distance");
    rejects([&]{return solid(on("push_pull",cube,R"({"face":"z_max","distance":-12})"));},"push_pull");
    rejects([&]{return solid(on("push_pull",cylinder,R"({"face":"side","distance":2})"));},"planar");
    const auto longer=solid(on("push_pull",cylinder,R"({"face":"cap.end","distance":5})"));relative(volume(longer),375*pi,1e-7,"push_pull of a cylinder cap moves it along the axis");
    // A frustum top has inclined neighbours: extruding would leave a rim or a block, not a moved face.
    const auto frustum=solid(R"({"op":"frustum","width":40,"depth":30,"height":10,"top_width":20,"top_depth":10})");
    rejects([&]{return solid(on("push_pull",frustum,R"({"face":"z_max","distance":-2})"));},"continues straight along its normal");
    rejects([&]{return solid(on("push_pull",frustum,R"({"face":"z_max","distance":2})"));},"is an inclined or curved plane");
    rejects([&]{return solid(on("push_pull",cube,R"({"face":"missing","distance":2})"));},"missing");
}
void revolves(){
    std::cerr<<"090B revolve_cut, revolve_boss"<<std::endl;
    const auto shaft=solid(R"({"op":"cylinder","radius":10,"height":40})");
    const char* xz=R"({"frame":[1,0,0,0, 0,0,1,0, 0,-1,0,0, 0,0,0,1],"entities":[{"kind":"polyline","name":"ring","points":[[8,15],[12,15],[12,20],[8,20],[8,15]]}]})";
    auto groove=on("revolve_cut",shaft,R"({"axis":"Y","angle":360})");groove.set("profile",json(xz));const auto grooved=solid(groove);
    relative(volume(grooved),4000*pi-180*pi,1e-7,"O-ring groove removes the exact annulus");relative(at(receipt(grooved),"pappus_volume_mm3").num,400*pi,1e-7,"revolved tool Pappus check");check(at(receipt(grooved),"reference_namespace").str=="groove","groove namespace");
    V boss=on("revolve_boss",shaft,R"({"axis":"Y","angle":360})");V collar=json(xz);collar.set("entities",json(R"([{"kind":"polyline","name":"ring","points":[[9,15],[14,15],[14,20],[9,20],[9,15]]}])"));boss.set("profile",collar);
    relative(volume(solid(boss)),4000*pi+480*pi,1e-7,"revolved collar adds the exact annulus outside the shaft");
    V half=boss;half.set("angle",V::makeNum(180));relative(volume(solid(half)),4000*pi+240*pi,1e-7,"half revolution");
    V crossing=groove;V across=json(xz);across.set("entities",json(R"([{"kind":"polyline","name":"ring","points":[[-2,15],[2,15],[2,20],[-2,20],[-2,15]]}])"));crossing.set("profile",across);rejects([&]{return solid(crossing);},"crosses its axis");
    V normalAxis=groove;normalAxis.set("axis",V::makeStr("Z"));rejects([&]{return solid(normalAxis);},"sketch X or Y");
    V outside=boss;V distant=json(xz);distant.set("entities",json(R"([{"kind":"polyline","name":"ring","points":[[20,15],[24,15],[24,20],[20,20],[20,15]]}])"));outside.set("profile",distant);rejects([&]{return solid(outside);},"touch or overlap");
}
void topologyEdits(){
    std::cerr<<"090B unify_faces, defeature, fragments, grid_pattern"<<std::endl;
    const auto a=solid(R"({"op":"box","width":10,"depth":10,"height":10})");auto move=on("transform",a,R"({"frame":[1,0,0,0,0,1,0,0,0,0,1,0,10,0,0,1]})");const auto b=solid(move);
    auto join=on("union",a);tool(join,b);const auto joined=solid(join);check(at(at(joined,"report"),"faces").num==10,"fused boxes keep split coplanar faces");
    const auto unified=solid(on("unify_faces",joined));check(at(at(unified,"report"),"faces").num==6,"unify merges coplanar faces");close(volume(unified),2000,1e-6,"unify keeps the volume");check(at(receipt(unified),"faces_before").num==10&&at(receipt(unified),"faces_after").num==6,"unify receipt counts");
    rejects([&]{return solid(on("unify_faces",a));},"no faces sharing");
    const auto plate=solid(R"({"op":"box","width":30,"depth":20,"height":10})");
    const auto drilled=solid(on("hole",plate,R"({"cutter":{"kind":"circle","radius":3,"depth":12,"frame":[1,0,0,0,0,1,0,0,0,0,1,0,15,10,-1,1]}})"));relative(volume(drilled),6000-90*pi,1e-7,"drilled plate");
    V faces=V::makeArr();faces.arr.push_back(V::makeStr(firstNonPlanarFace(drilled)));auto removal=on("defeature",drilled);removal.set("faces",faces);const auto healed=solid(removal);
    close(volume(healed),6000,1e-6,"defeature removes the hole");check(at(at(healed,"report"),"faces").num==6&&bound(healed,"z_max"),"defeatured plate is the original block");
    rejects([&]{return solid(on("defeature",drilled,R"({"faces":["missing"]})"));},"missing");
    rejects([&]{return solid(on("defeature",drilled,R"({"faces":[]})"));},"1..64");
    const auto left=solid(R"({"op":"box","width":20,"depth":10,"height":10})");const auto right=solid(on("transform",left,R"({"frame":[1,0,0,0,0,1,0,0,0,0,1,0,10,0,0,1]})"));
    auto split=on("fragments",left);tool(split,right);const auto cells=solid(split);
    check(at(at(cells,"report"),"solids").num==3,"two overlapping boxes give three cells");close(volume(cells),3000,1e-6,"cells conserve union volume");
    const auto& rows=at(receipt(cells),"cells").arr;check(rows.size()==3&&at(rows[1],"in_input").b&&at(rows[1],"in_tool").b&&!at(rows[0],"in_tool").b&&!at(rows[2],"in_input").b,"cells ordered along X with membership");
    const auto away=solid(on("transform",left,R"({"frame":[1,0,0,0,0,1,0,0,0,0,1,0,40,0,0,1]})"));auto disjoint=on("fragments",left);tool(disjoint,away);rejects([&]{return solid(disjoint);},"overlapping");
    // Cells stacked along Y share centroid x: the tolerant order falls through to y.
    const auto front=solid(R"({"op":"box","width":10,"depth":20,"height":10})");const auto back=solid(on("transform",front,R"({"frame":[1,0,0,0,0,1,0,0,0,0,1,0,0,10,0,1]})"));
    auto stacked=on("fragments",front);tool(stacked,back);const auto stackedCells=solid(stacked);const auto& yCells=at(receipt(stackedCells),"cells").arr;
    check(yCells.size()==3&&at(yCells[0],"in_input").b&&!at(yCells[0],"in_tool").b&&at(yCells[1],"in_input").b&&at(yCells[1],"in_tool").b&&!at(yCells[2],"in_input").b,"cells with equal x centroids are ordered by y");
    close(at(yCells[0],"center_mm").arr[1].num,5,1e-9,"first stacked cell centroid");close(at(yCells[2],"center_mm").arr[1].num,25,1e-9,"last stacked cell centroid");
    const auto seed=solid(R"({"op":"box","width":5,"depth":5,"height":5})");
    const auto grid=solid(on("grid_pattern",seed,R"({"count":3,"dx":10,"count2":2,"dy2":10})"));check(at(at(grid,"report"),"solids").num==6,"3x2 grid");close(volume(grid),750,1e-6,"grid volume");
    check(at(receipt(grid),"instances_disjoint").b,"grid receipt measures disjoint neighbours: "+receipt(grid).dump());close(at(receipt(grid),"expected_total_volume_mm3").num,750,1e-6,"grid receipt expects n x instance volume");
    const auto packed=solid(on("grid_pattern",seed,R"({"count":2,"dx":4,"count2":2,"dy2":4,"fuse":1})"));close(volume(packed),9*9*5,1e-6,"fused overlapping grid is one union");
    check(at(at(packed,"report"),"solids").num==1&&!at(receipt(packed),"instances_disjoint").b,"fused grid reports its overlap");close(at(receipt(packed),"fused_overlap_removed_mm3").num,500-405,1e-6,"fused grid overlap");
    rejects([&]{return solid(on("grid_pattern",seed,R"({"count":3,"dx":10,"count2":2,"dx2":20})"));},"parallel");
    rejects([&]{return solid(on("grid_pattern",seed,R"({"count":9,"dx":10,"count2":9,"dy2":10})"));},"64 instances");
}
void surfaces(){
    std::cerr<<"090B surface interpolate, to_bspline, refine, split"<<std::endl;
    V grid=V::makeArr();for(int i=0;i<5;++i){V row=V::makeArr();for(int j=0;j<5;++j){const double x=-20+10*i,y=-20+10*j;V p=V::makeArr();for(double c:{x,y,.02*(x*x+y*y)})p.arr.push_back(V::makeNum(c));row.arr.push_back(p);}grid.arr.push_back(row);}
    V q=json(R"({"op":"surface_interpolate"})");q.set("points",grid);const auto fitted=model(q);const auto& fit=at(fitted,"report");
    check(at(fit,"observed_max_point_deviation_mm").num<=1e-6&&at(fit,"u_degree").num==3&&bound(fitted,"surface"),"cubic surface passes through every grid point");
    V coarse=q;coarse.set("points",json(R"([[[0,0,0],[0,1,0],[0,2,0],[0,3,0]],[[1,0,0],[1,1,0],[1,2,0],[1,3,0]],[[2,0,0],[2,1,0],[2,2,0],[2,3,0]]])"));rejects([&]{return model(coarse);},"4..32 rows");
    V ragged=q;V rows=grid;rows.arr[2].arr.pop_back();ragged.set("points",rows);rejects([&]{return model(ragged);},"ragged");
    V tolerant=q;tolerant.set("tolerance",V::makeNum(1e-6));rejects([&]{return model(tolerant);},"Unknown surface field: tolerance");
    const auto cylinder=solid(R"({"op":"cylinder","radius":5,"height":10})");V extract=surfaceOn("surface_extract_face",cylinder,R"({"reference":"side"})");extract.set("topology",at(cylinder,"topology"));const auto side=model(extract);
    const auto spline=model(surfaceOn("surface_to_bspline",side));relative(area(spline),100*pi,1e-9,"exact NURBS conversion keeps the cylinder area");
    check(at(at(spline,"report"),"rational").b&&at(at(spline,"report"),"observed_max_deviation_mm").num<=1e-6,"cylinder converts to a rational B-spline on the same support");
    rejects([&]{return model(surfaceOn("surface_to_bspline",spline));},"already");
    V box=solid(R"({"op":"box","width":20,"depth":10,"height":5})");V selected=surfaceOn("surface_to_bspline",box,R"({"reference":"z_max"})");selected.set("topology",at(box,"topology"));relative(area(model(selected)),200,1e-9,"named face of a solid converts");
    const auto net=model(R"({"op":"surface_nurbs","poles":[[[-30,-30,0],[-30,-10,0],[-30,10,0],[-30,30,0]],[[-10,-30,0],[-10,-10,5],[-10,10,5],[-10,30,0]],[[10,-30,0],[10,-10,5],[10,10,5],[10,30,0]],[[30,-30,0],[30,-10,0],[30,10,0],[30,30,0]]]})");
    const auto refined=model(surfaceOn("surface_refine",net,R"({"u_degree":4,"u_knots":2,"v_knots":1})"));const auto& r=at(refined,"report");
    check(at(r,"u_poles").num==7&&at(r,"v_poles").num==5&&at(r,"u_degree").num==4&&at(r,"observed_max_deviation_mm").num<=1e-8,"refinement adds poles without moving the surface");relative(area(refined),area(net),1e-9,"refinement keeps area");
    rejects([&]{return model(surfaceOn("surface_refine",net,R"({})"));},"higher u_degree");
    rejects([&]{return model(surfaceOn("surface_refine",side,R"({"u_knots":1})"));},"to_bspline");
    // Five cubic u poles already carry the knot u=0.5, so one uniform knot changes nothing.
    const auto knotted=model(R"({"op":"surface_nurbs","poles":[[[0,0,0],[0,10,1],[0,20,1],[0,30,0]],[[10,0,1],[10,10,3],[10,20,3],[10,30,1]],[[20,0,1],[20,10,4],[20,20,4],[20,30,1]],[[30,0,1],[30,10,3],[30,20,3],[30,30,1]],[[40,0,0],[40,10,1],[40,20,1],[40,30,0]]]})");
    rejects([&]{return model(surfaceOn("surface_refine",knotted,R"({"u_knots":1})"));},"refine changed nothing");
    check(at(at(model(surfaceOn("surface_refine",knotted,R"({"u_knots":3})")),"report"),"u_knots_inserted").num==2,"existing knots are skipped and counted honestly");
    V top=surfaceOn("surface_extract_face",box,R"({"reference":"z_max"})");top.set("topology",at(box,"topology"));const auto lid=model(top);
    const auto cutLine=model(R"({"op":"curve","start":[8,-1,5],"segments":[{"kind":"line","to":[8,11,5]}]})");
    V split=surfaceOn("surface_split",lid,R"({"tool_kind":"curve"})");split.set("tool_brep",at(cutLine,"brep_base64"));const auto regions=model(split);const auto& listed=at(at(regions,"report"),"regions").arr;
    check(listed.size()==2&&bound(regions,"region.0")&&bound(regions,"region.1"),"split keeps both named regions");close(at(listed[0],"area_mm2").num,80,1e-6,"first region area");close(at(listed[1],"area_mm2").num,120,1e-6,"second region area");
    V wrongKind=split;wrongKind.set("tool_kind",V::makeStr("plane"));rejects([&]{return model(wrongKind);},"tool_kind");
    // A cut parallel to X: both regions have centroid x=10; region.0 must be the y<3 strip every time.
    const auto strip=model(R"({"op":"curve","start":[-1,3,5],"segments":[{"kind":"line","to":[21,3,5]}]})");V lengthwise=split;lengthwise.set("tool_brep",at(strip,"brep_base64"));
    const auto stripResult=model(lengthwise);const auto& strips=at(at(stripResult,"report"),"regions").arr;close(at(strips[0],"area_mm2").num,60,1e-6,"region.0 is the y<3 strip");close(at(strips[1],"area_mm2").num,140,1e-6,"region.1 is the y>3 strip");
    // Surface splitter given as a shell (open cylinder wall): the disc and the rest share their centroid, so area decides.
    V wallQuery=json(R"({"op":"extrude_surface","distance":10,"solid":false,"profile":{"entities":[{"kind":"circle","center":[10,5],"radius":3,"name":"rim"}]}})");const auto wall=model(wallQuery);
    V byShell=surfaceOn("surface_split",lid,R"({"tool_kind":"surface"})");byShell.set("tool_brep",at(wall,"brep_base64"));const auto discResult=model(byShell);const auto& discs=at(at(discResult,"report"),"regions").arr;
    check(discs.size()==2,"shell splitter yields two regions");close(at(discs[0],"area_mm2").num,9*pi,1e-6,"region.0 is the smaller disc at the same centroid");close(at(discs[1],"area_mm2").num,200-9*pi,1e-6,"region.1 is the rest");
    // Solid splitter given as a boolean result (a compound holding one solid).
    const auto block=solid(R"({"op":"box","width":9,"depth":12,"height":10})");const auto placed=solid(on("transform",block,R"({"frame":[1,0,0,0,0,1,0,0,0,0,1,0,-1,-1,0,1]})"));const auto raised=solid(on("push_pull",placed,R"({"face":"z_max","distance":1})"));
    check(native::readBrep(at(raised,"brep_base64").str).ShapeType()==TopAbs_COMPOUND,"boolean result arrives as a compound");
    V bySolid=surfaceOn("surface_split",lid,R"({"tool_kind":"solid"})");bySolid.set("tool_brep",at(raised,"brep_base64"));const auto halfResult=model(bySolid);const auto& halves=at(at(halfResult,"report"),"regions").arr;
    check(halves.size()==2,"compound solid splitter yields two regions");close(at(halves[0],"area_mm2").num,80,1e-6,"solid splitter region.0");close(at(halves[1],"area_mm2").num,120,1e-6,"solid splitter region.1");
    V wrongSolid=bySolid;wrongSolid.set("tool_brep",at(wall,"brep_base64"));rejects([&]{return model(wrongSolid);},"exactly one positive-volume solid");
}
void curves(){
    std::cerr<<"090B iso, edge, boundary, intersect, project_normal, offset curves"<<std::endl;
    const auto cylinder=solid(R"({"op":"cylinder","radius":5,"height":10})");V extract=surfaceOn("surface_extract_face",cylinder,R"({"reference":"side"})");extract.set("topology",at(cylinder,"topology"));const auto side=model(extract);
    close(length(model(surfaceOn("curve_iso",side,R"({"direction":"u","fraction":0.5})"))),10,1e-6,"u iso-curve of a cylinder is a ruling");
    close(length(model(surfaceOn("curve_iso",side,R"({"direction":"v","fraction":0.5})"))),10*pi,1e-6,"v iso-curve of a cylinder is a circle");
    rejects([&]{return model(surfaceOn("curve_iso",side,R"({"direction":"w","fraction":0.5})"));},"u or v");
    rejects([&]{return model(surfaceOn("curve_iso",side,R"({"direction":"u","fraction":1.5})"));},"[0, 1]");
    const auto box=solid(R"({"op":"box","width":10,"depth":20,"height":30})");
    V chain=surfaceOn("curve_edges",box,R"({"edges":["edge.x.ymin.zmin","edge.y.xmax.zmin"]})");chain.set("topology",at(box,"topology"));close(length(model(chain)),30,1e-6,"edge chain length");
    V broken=chain;broken.set("edges",json(R"(["edge.x.ymin.zmin","edge.x.ymax.zmax"])"));rejects([&]{return model(broken);},"connected chain");
    V unknown=chain;unknown.set("edges",json(R"(["edge.q"])"));rejects([&]{return model(unknown);},"Unknown semantic edge");
    V top=surfaceOn("surface_extract_face",box,R"({"reference":"z_max"})");top.set("topology",at(box,"topology"));const auto lid=model(top);
    close(length(model(surfaceOn("curve_boundary",lid))),60,1e-6,"face boundary loop");
    V q=json(R"({"op":"extrude_surface","distance":10,"solid":false})");q.set("profile",[]{V p=json(R"({"entities":[{"kind":"circle","center":[0,0],"radius":5,"name":"rim"}]})");return p;}());const auto wall=model(q);
    rejects([&]{return model(surfaceOn("curve_boundary",wall));},"choose native.loop");
    // Both rims are 10*pi long: the centroid breaks the tie, so loop 0 is the z=0 rim.
    const auto lowRim=model(surfaceOn("curve_boundary",wall,R"({"loop":0})")),highRim=model(surfaceOn("curve_boundary",wall,R"({"loop":1})"));
    close(length(highRim),10*pi,1e-6,"selected open-cylinder rim");close(at(at(lowRim,"report"),"bounds_mm").arr[5].num,0,1e-6,"loop 0 is the lower rim");close(at(at(highRim,"report"),"bounds_mm").arr[2].num,10,1e-6,"loop 1 is the upper rim");
    rejects([&]{return model(surfaceOn("curve_boundary",box));},"open surface");
    const auto shaft=solid(R"({"op":"cylinder","radius":5,"height":20})");const auto plane=model(R"({"op":"surface_nurbs","u_degree":1,"v_degree":1,"poles":[[[-10,-10,10],[-10,10,10]],[[10,-10,10],[10,10,10]]]})");
    V section=surfaceOn("curve_intersect",shaft);section.set("target_brep",at(plane,"brep_base64"));const auto ring=model(section);relative(length(ring),10*pi,1e-5,"cylinder and plane meet in one circle");check(at(at(ring,"report"),"closed").b,"intersection circle is closed");
    const auto distant=model(R"({"op":"surface_nurbs","u_degree":1,"v_degree":1,"poles":[[[-10,-10,50],[-10,10,50]],[[10,-10,50],[10,10,50]]]})");V miss=section;miss.set("target_brep",at(distant,"brep_base64"));rejects([&]{return model(miss);},"do not intersect");
    const auto ground=model(R"({"op":"surface_nurbs","u_degree":1,"v_degree":1,"poles":[[[-10,-10,0],[-10,10,0]],[[10,-10,0],[10,10,0]]]})");const auto above=model(R"({"op":"curve","start":[-3,0,5],"segments":[{"kind":"line","to":[3,0,5]}]})");
    V projection=surfaceOn("curve_project_normal",above);projection.set("target_brep",at(ground,"brep_base64"));const auto shadow=model(projection);
    close(length(shadow),6,1e-5,"normal projection onto a plane keeps a parallel line");
    const auto overhang=model(R"({"op":"curve","start":[-3,0,5],"segments":[{"kind":"line","to":[30,0,5]}]})");V runOff=projection;runOff.set("input_brep",at(overhang,"brep_base64"));rejects([&]{return model(runOff);},"runs off the target surface");const auto& box2=at(at(shadow,"report"),"bounds_mm").arr;close(box2[2].num,0,1e-6,"projected curve lies on the plane");close(box2[5].num,0,1e-6,"projected curve lies on the plane");
    const auto square=model(R"({"op":"curve","start":[0,0,0],"segments":[{"kind":"line","to":[20,0,0]},{"kind":"line","to":[20,20,0]},{"kind":"line","to":[0,20,0]},{"kind":"line","to":[0,0,0]}]})");
    close(length(model(surfaceOn("curve_offset",square,R"({"distance":2,"join":"arc"})"))),80+4*pi,1e-6,"outward offset with arc corners");
    close(length(model(surfaceOn("curve_offset",square,R"({"distance":2,"join":"intersection"})"))),96,1e-6,"outward offset with sharp corners");
    close(length(model(surfaceOn("curve_offset",square,R"({"distance":-2})"))),64,1e-6,"inward offset");
    rejects([&]{return model(surfaceOn("curve_offset",model(R"({"op":"curve","start":[0,0,0],"segments":[{"kind":"line","to":[5,0,0]}]})"),R"({"distance":1})"));},"planar curve");
    rejects([&]{return model(surfaceOn("curve_offset",square,R"({"distance":2,"join":"round"})"));},"arc or intersection");
    check(at(at(model(surfaceOn("curve_offset",square,R"({"distance":2})")),"report"),"side").str=="outside"&&at(at(model(surfaceOn("curve_offset",square,R"({"distance":-2})")),"report"),"side").str=="inside","closed offset side is measured");
    // Open L, both travel directions and both signs: the reported side must match where the curve went.
    // Seen from +Z, the inside of the turn lies left of (0,0)->(10,0)->(10,10) and right of the reverse.
    const auto forward=model(R"({"op":"curve","start":[0,0,0],"segments":[{"kind":"line","to":[10,0,0]},{"kind":"line","to":[10,10,0]}]})");
    const auto backward=model(R"({"op":"curve","start":[10,10,0],"segments":[{"kind":"line","to":[10,0,0]},{"kind":"line","to":[0,0,0]}]})");
    for(const auto* source:{&forward,&backward})for(const char* fields:{R"({"distance":2})",R"({"distance":-2})"}){
        const auto offset=model(surfaceOn("curve_offset",*source,fields));const auto& report=at(offset,"report");const auto& box=at(report,"bounds_mm").arr;
        const bool inner=std::abs(box[1].num-2)<=1e-6&&std::abs(box[3].num-8)<=1e-6,outer=std::abs(box[1].num+2)<=1e-6&&std::abs(box[3].num-12)<=1e-6;check(inner!=outer,"open offset lies on one side of the L");
        const std::string side=at(report,"side").str;const bool left=side=="left_of_travel";check(side=="left_of_travel"||side=="right_of_travel","open offset side label");
        check(left==(source==&forward?inner:outer),"open offset side label matches the measured side for "+side);
        const auto& normal=at(report,"side_reference_normal").arr;close(normal[2].num,1,1e-12,"side reference normal faces +Z");
    }
}
V content(const V& result){if(const auto* error=result.find("isError");error&&error->b)throw std::runtime_error(result.dump().substr(0,1200));const auto& blocks=at(result,"content");if(blocks.arr.empty())throw std::runtime_error("No content");return json(at(blocks.arr[0],"text").str.c_str());}
V apply(AgentSession& s,const char* commands,bool accept=true){V args=V::makeObj();args.set("expected_revision",V::makeNum((double)s.revision));args.set("commands",json(commands));auto out=s.call("doc_apply",args);check(at(out,"isError").b!=accept,accept?out.dump().substr(0,1200):std::string("invalid 090B command was accepted"));return out;}
void session(){
    std::cerr<<"090B host wiring and persistence"<<std::endl;
    AgentSession s;s.suppressFailureCapture();s.suppressIterationHistory();
    apply(s,R"([{"op":"param.set","name":"Rise","expr":"10"},
        {"op":"feature.add","type":"native_solid","name":"Wedge","native":{"op":"wedge"},"p":{"width":"40","depth":"20","height":"Rise","top_width":"10"}},
        {"op":"feature.add","type":"native_solid","name":"Pulled","inputs":[1],"native":{"op":"push_pull","face":"y_max"},"p":{"distance":"5"}},
        {"op":"feature.add","type":"native_solid","name":"Shaft","native":{"op":"cylinder"},"p":{"radius":"10","height":"40"}},
        {"op":"sketch.set","name":"Groove","sketch":{"plane":"XZ","entities":[{"kind":"line","dof":[8,15,12,15]},{"kind":"line","dof":[12,15,12,20]},{"kind":"line","dof":[12,20,8,20]},{"kind":"line","dof":[8,20,8,15]}]}},
        {"op":"feature.add","type":"native_solid","name":"Grooved","inputs":[3],"native":{"op":"revolve_cut","axis":"Y"},"p":{"sketch":"Groove","angle":"360"}},
        {"op":"sketch.set","name":"Disc","sketch":{"plane":"XY","entities":[{"kind":"circle","name":"Rim","dof":[0,0,10]}]}},
        {"op":"feature.add","type":"native_solid","name":"Draft boss","native":{"op":"taper_extrude"},"p":{"sketch":"Disc","depth":"10","angle":"10"}},
        {"op":"feature.add","type":"curve","name":"Path","native":{"start":[0,0,0],"segments":[{"kind":"line","to":[0,0,50]}]}},
        {"op":"feature.add","type":"native_solid","name":"Tube","inputs":[6],"native":{"op":"pipe"},"p":{"radius":"3","inner_radius":"2"}},
        {"op":"feature.add","type":"curve","name":"Rim edge","inputs":[3],"native":{"op":"edge_curve","edges":["cap.end.rim"]}},
        {"op":"feature.add","type":"bspline_surface","name":"Fitted","native":{"op":"interpolate","points":[[[0,0,0],[0,10,1],[0,20,1],[0,30,0]],[[10,0,1],[10,10,3],[10,20,3],[10,30,1]],[[20,0,1],[20,10,3],[20,20,3],[20,30,1]],[[30,0,0],[30,10,1],[30,20,1],[30,30,0]]]}},
        {"op":"feature.add","type":"surface_edit","name":"Refined","inputs":[9],"native":{"op":"refine","u_knots":"2","v_degree":"4"}}])");
    auto inspect=[&](int id){V args=V::makeObj();args.set("id",V::makeNum(id));return content(s.call("native_inspect",args));};
    close(volume(inspect(1)),5000,1e-6,"session wedge");close(volume(inspect(2)),5000+250*5,1e-6,"session push_pull on the wedge back face");
    relative(volume(inspect(4)),3820*pi,1e-7,"session revolve_cut from a sketch on XZ");
    const double r1=10-10*std::tan(10*pi/180);relative(volume(inspect(5)),pi*10/3.*(100+10*r1+r1*r1),1e-7,"session taper_extrude from a sketch");
    relative(volume(inspect(7)),250*pi,1e-6,"session hollow pipe along a curve feature");close(length(inspect(8)),20*pi,1e-6,"session edge_curve of the shaft rim");
    {const auto refined=at(inspect(10),"report");check(at(refined,"u_poles_before").num==6&&at(refined,"u_knots_inserted").num==2&&at(refined,"u_poles").num==8&&at(refined,"v_degree").num==4&&at(refined,"observed_max_deviation_mm").num<=1e-8,"session refine of the interpolated surface: two inserted knots add two poles, the surface does not move");}
    apply(s,R"([{"op":"feature.add","type":"native_solid","name":"Left","native":{"op":"box"},"p":{"width":"20","depth":"10","height":"10"}},
        {"op":"feature.add","type":"native_solid","name":"Right base","native":{"op":"box"},"p":{"width":"20","depth":"10","height":"10"}},
        {"op":"feature.add","type":"native_solid","name":"Right","inputs":[12],"native":{"op":"transform"},"p":{"tx":"10"}},
        {"op":"feature.add","type":"native_solid","name":"Cells","inputs":[11,13],"native":{"op":"fragments"}},
        {"op":"feature.add","type":"curve","name":"Channel path","native":{"start":[-1,5,10],"segments":[{"kind":"line","to":[21,5,10]}]}},
        {"op":"feature.add","type":"native_solid","name":"Channelled","inputs":[11,15],"native":{"op":"pipe_cut"},"p":{"radius":"2"}},
        {"op":"feature.add","type":"surface_edit","name":"Lid","inputs":[11],"native":{"op":"extract_face","face":"z_max"}},
        {"op":"feature.add","type":"curve","name":"Split line","native":{"start":[8,-1,10],"segments":[{"kind":"line","to":[8,11,10]}]}},
        {"op":"feature.add","type":"surface_edit","name":"Lid regions","inputs":[17,18],"native":{"op":"split","tool_kind":"curve"}},
        {"op":"feature.add","type":"bspline_surface","name":"Mid plane","p":{"u_degree":"1","v_degree":"1"},"native":{"poles":[[[-10,-10,5],[-10,20,5]],[[30,-10,5],[30,20,5]]]}},
        {"op":"feature.add","type":"curve","name":"Section","inputs":[11,20],"native":{"op":"intersect"}},
        {"op":"feature.add","type":"curve","name":"Above","native":{"start":[0,0,8],"segments":[{"kind":"line","to":[6,0,8]}]}},
        {"op":"feature.add","type":"curve","name":"Shadow","inputs":[22,20],"native":{"op":"project_normal"}},
        {"op":"feature.add","type":"extrude_surface","name":"Wall","native":{"profile":{"entities":[{"kind":"circle","center":[0,0],"radius":5,"name":"rim"}]}},"p":{"distance":"10","solid":"0"}},
        {"op":"feature.add","type":"native_solid","name":"Can","inputs":[24],"native":{"op":"cap_surface"}},
        {"op":"feature.add","type":"surface_edit","name":"Top spline","inputs":[11],"native":{"op":"to_bspline","face":"z_max"}}])");
    check(at(at(inspect(14),"report"),"solids").num==3,"session fragments keep three cells");close(volume(inspect(14)),3000,1e-6,"session fragments conserve the union volume");
    relative(volume(inspect(16)),2000-40*pi,1e-6,"session pipe_cut channel along a curve feature");
    {const auto split=inspect(19);const auto& regions=at(at(split,"report"),"regions").arr;check(regions.size()==2,"session split keeps both regions");close(at(regions[0],"area_mm2").num,80,1e-6,"session split region.0");}
    close(length(inspect(21)),60,1e-5,"session intersect of a box and a mid plane");close(length(inspect(23)),6,1e-5,"session normal projection");
    relative(volume(inspect(25)),250*pi,1e-7,"session cap_surface of an open wall");relative(at(at(inspect(26),"report"),"area_mm2").num,200,1e-9,"session to_bspline of a named solid face");
    apply(s,R"([{"op":"param.set","name":"Rise","expr":"12"}])");close(volume(inspect(1)),6000,1e-6,"expression edit recomputes the wedge");close(volume(inspect(2)),6000+300*5,1e-6,"push_pull follows the edited wedge");
    const auto before=documentToJson(s.document,false,false);const auto revision=s.revision;
    apply(s,R"([{"op":"feature.edit","id":2,"p":{"distance":"-100"}}])",false);check(s.revision==revision&&documentToJson(s.document,false,false)==before,"invalid push_pull rejects atomically");
    apply(s,R"([{"op":"feature.add","type":"native_solid","name":"Bad","inputs":[3],"native":{"op":"scale","factor":2}}])",false);check(s.revision==revision,"native fields outside the selector list reject");
    apply(s,R"([{"op":"feature.add","type":"curve","name":"Bad curve","inputs":[3],"native":{"op":"edge_curve","edges":["cap.end.rim"]},"p":{"radius":"2"}}])",false);check(s.revision==revision,"curve ops keep arguments in native");
    const auto saved=documentToJson(s.document,false,false);const auto document=json(saved.c_str());check(at(document,"version").num==62,"090B operations select document version 62");
    Document restored;std::string error;check(documentFromJson(saved,restored,&error),error);restored.recompute();
    for(const auto& result:restored.lastResults)check(result.ok,"reopened 090B document recomputes every feature");
    check(restored.find(4)->nativeSpec.find("op")->str=="revolve_cut"&&restored.find(4)->p.at("sketch")=="Groove"&&restored.find(8)->inputs==std::vector<u64>({3}),"090B recipes persist as authored");
    check(restored.find(14)->inputs==std::vector<u64>({11,13})&&restored.find(19)->nativeSpec.find("tool_kind")->str=="curve"&&restored.find(26)->nativeSpec.find("face")->str=="z_max","two-input and named-face recipes persist");
    V old=document;old.set("version",V::makeNum(61));check(!documentFromJson(old.dump(),restored,&error),"version 61 cannot carry 090B operations");
}
}
int main(){
    try{primitives();taper();pipes();capped();edits();revolves();topologyEdits();surfaces();curves();session();
        std::cout<<"090B modeling: "<<checks<<" checks passed (16 native_solid ops, 4 surface ops, 6 curve ops)\n";return 0;}
    catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
