// 090B mesh sculpting and deformation: brushes, subdivision, deformers, mirror,
// relax, noise and solidify, with their rejections and the format-62 gate.
#include "ark/agent.hpp"
#include "ark/mesh_model.hpp"
#include "ark/mesh_analysis.hpp"
#include "ark/serialize.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using V=arkjson::Value;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
V parse(const char* source){V value;if(!arkjson::parse(source,value))throw std::runtime_error("Bad test JSON");return value;}
template<class F>void rejects(F action,const char* expected){try{action();}catch(const std::exception& e){if(std::string(e.what()).find(expected)!=std::string::npos)return;throw std::runtime_error(std::string("Unexpected rejection: ")+e.what());}throw std::runtime_error(std::string("Expected rejection: ")+expected);}
ark::Mesh mesh(std::initializer_list<ark::Vec3> points,std::initializer_list<ark::u32> indices){ark::Mesh result;for(auto p:points)result.addVertex(p);result.idx=indices;result.computeNormals();return result;}
ark::Mesh quad(double height=0){return mesh({{0,0,height},{2,0,height},{2,2,height},{0,2,height}},{0,1,2,0,2,3});}
ark::Mesh tetra(){return mesh({{0,0,0},{2,0,0},{0,2,0},{0,0,2}},{0,2,1,0,1,3,1,2,3,2,0,3});}
ark::Mesh openPyramid(){return mesh({{-1,-1,0},{1,-1,.2},{1,1,0},{-1,1,-.3},{0,0,-2}},{0,1,4,1,2,4,2,3,4,3,0,4});}
ark::Mesh grid(int n,bool bump=false){ark::Mesh m;for(int y=0;y<=n;++y)for(int x=0;x<=n;++x)m.addVertex({(double)x,(double)y,bump&&x==n/2&&y==n/2?1.:0.});for(int y=0;y<n;++y)for(int x=0;x<n;++x){const ark::u32 a=y*(n+1)+x,b=a+1,c=a+n+1,d=c+1;m.addTri3(a,b,c);m.addTri3(b,d,c);}m.computeNormals();return m;}
ark::Feature edit(const ark::Mesh& source,const char* op){ark::Feature f;f.id=2;f.type=ark::FeatureType::MeshEdit;f.name="mesh 090B";f.inputs={1};f.nativeSpec=V::makeObj();f.nativeSpec.set("op",V::makeStr(op));f.nativeSpec.set("source_topology",V::makeStr(ark::meshTopologyFingerprint(source)));return f;}
ark::Body evaluate(const ark::Mesh& source,const ark::Feature& editFeature,bool exact=false){ark::Feature f;f.type=ark::FeatureType::MeshBody;f.sourceData=ark::meshToPayload(source);ark::Body body=ark::evaluateMeshFeature(f,{}, {},{});body.id=1;if(exact)body.nativeData.set("brep_base64",V::makeStr("explicit_sampling_test_marker"));std::vector<ark::Body> preceding;preceding.push_back(std::move(body));return ark::evaluateMeshFeature(editFeature,{},preceding,{});}
V accepted(const V& response){if(const auto* error=response.find("isError"))if(error->b){const auto* data=response.find("structuredContent");throw std::runtime_error(data&&data->find("error")?data->find("error")->str:"Tool failed");}const auto* data=response.find("structuredContent");if(!data)throw std::runtime_error("Missing structuredContent");return *data;}
V addCommand(const ark::Mesh& m){V command=V::makeObj();command.set("op",V::makeStr("feature.add"));command.set("type",V::makeStr("mesh_body"));command.set("mesh",ark::meshToPayload(m));return command;}
V editCommand(const ark::Feature& feature){V command=V::makeObj();command.set("op",V::makeStr("feature.add"));command.set("type",V::makeStr("mesh_edit"));command.set("name",V::makeStr(feature.name));command.set("native",feature.nativeSpec);V inputs=V::makeArr();inputs.arr.push_back(V::makeNum(1));command.set("inputs",inputs);V p=V::makeObj();for(const auto& entry:feature.p)p.set(entry.first,V::makeStr(entry.second));command.set("p",p);return command;}
V apply(ark::AgentSession& session,std::initializer_list<V> commands){V args=V::makeObj(),batch=V::makeArr();for(auto command:commands)batch.arr.push_back(command);args.set("commands",batch);args.set("expected_revision",V::makeNum((double)session.revision));return accepted(session.call("doc_apply",args));}
double coord(const ark::Mesh& m,ark::u32 vertex,int axis){return m.pos[3*vertex+(size_t)axis];}
bool about(double a,double b,double eps=1e-4){return std::abs(a-b)<=eps;}
V stroke(const char* brush,ark::Vec3 center,double radius,double strength){V row=V::makeObj();row.set("brush",V::makeStr(brush));V c=V::makeArr();for(double value:{center.x,center.y,center.z})c.arr.push_back(V::makeNum(value));row.set("center",c);row.set("radius",V::makeNum(radius));row.set("strength",V::makeNum(strength));return row;}
V vec(ark::Vec3 v){V out=V::makeArr();for(double value:{v.x,v.y,v.z})out.arr.push_back(V::makeNum(value));return out;}
ark::Feature sculpt(const ark::Mesh& source,std::initializer_list<V> strokes){auto f=edit(source,"sculpt");V rows=V::makeArr();for(const auto& row:strokes)rows.arr.push_back(row);f.nativeSpec.set("strokes",rows);return f;}
// A body that holds a mesh directly: mesh_body payloads stop at 4096 triangles,
// while 090B sculpt edits take derived meshes of up to 262144.
ark::Body evaluateBaked(const ark::Mesh& source,const ark::Feature& editFeature){ark::Body body;body.id=1;body.baked=std::make_unique<ark::Mesh>(source);std::vector<ark::Body> preceding;preceding.push_back(std::move(body));return ark::evaluateMeshFeature(editFeature,{},preceding,{});}
template<class F>double millis(F&& action){const auto start=std::chrono::steady_clock::now();action();return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}
// A closed square column of side 1 along z from 0 to 4, in n segments.
ark::Mesh column(int n){
    ark::Mesh m;const double corner[4][2]={{-.5,-.5},{.5,-.5},{.5,.5},{-.5,.5}};
    for(int level=0;level<=n;++level)for(const auto& c:corner)m.addVertex({c[0],c[1],4.0*level/n});
    for(int level=0;level<n;++level)for(int k=0;k<4;++k){const ark::u32 a=level*4+k,b=level*4+(k+1)%4,c=a+4,d=b+4;m.addTri3(a,b,d);m.addTri3(a,d,c);}
    m.addTri3(0,2,1);m.addTri3(0,3,2);const ark::u32 top=(ark::u32)n*4;m.addTri3(top,top+1,top+2);m.addTri3(top,top+2,top+3);
    m.computeNormals();return m;
}

void sculpting(){
    const auto flat=grid(8);const ark::u32 middle=4*9+4,beside=4*9+5;
    // draw: the centre rises by the strength, a vertex a third of the radius away by (1-(1/3)^2)^2 of it, the rim not at all.
    auto f=sculpt(flat,{stroke("draw",{4,4,0},3,1)});auto body=evaluate(flat,f);const auto* result=body.baked.get();
    check(about(coord(*result,middle,2),1)&&about(coord(*result,beside,2),64.0/81.0)&&coord(*result,0,2)==0,"Draw brush follows the smooth falloff along the brush normal");
    check(body.nativeData.find("affected_vertices_per_stroke")->arr[0].num==25&&body.nativeData.find("topology_preserved")->b,"Stroke reports the vertices inside its sphere");
    check(about(body.nativeData.find("maximum_vertex_displacement_mm")->num,1)&&body.nativeData.find("self_intersections_checked")->b,"Sculpt reports its largest displacement and checks actual crossings");
    check(std::string(body.nativeData.find("topology_fingerprint")->str)==ark::meshTopologyFingerprint(flat),"Sculpting keeps the indexed topology");
    auto row=stroke("grab",{4,4,0},3,.5);row.set("direction",vec({0,0,2}));row.set("falloff",V::makeStr("linear"));
    body=evaluate(flat,sculpt(flat,{row}));check(about(coord(*body.baked,middle,2),1)&&about(coord(*body.baked,beside,2),2.0/3.0),"Grab moves by its direction times strength and a linear falloff");
    const auto solid=tetra();const double volume=ark::analyzeMesh(solid).signedVolume;
    body=evaluate(solid,sculpt(solid,{stroke("inflate",{0,0,2},.5,.4)}));const auto swollen=ark::analyzeMesh(*body.baked);
    check(swollen.closedOriented()&&swollen.signedVolume>volume&&body.nativeData.find("residual_boundary_edges")->num==0,"Inflate pushes a closed mesh outwards and keeps it closed");
    const auto bumped=grid(8,true);
    auto calm=stroke("smooth",{4,4,1},1.5,1);body=evaluate(bumped,sculpt(bumped,{calm}));check(about(coord(*body.baked,middle,2),0),"Smooth brush at full strength brings the centre onto its neighbours' mean");
    calm.set("iterations",V::makeNum(3));check(std::abs(coord(*evaluate(bumped,sculpt(bumped,{calm})).baked,middle,2))<.01,"Smooth brush iterates inside its sphere");
    body=evaluate(bumped,sculpt(bumped,{stroke("flatten",{4,4,.5},2.5,1)}));check(std::abs(coord(*body.baked,middle,2))<.5,"Flatten brush pulls a bump towards the brush plane");
    body=evaluate(flat,sculpt(flat,{stroke("pinch",{4,4,0},2,.5)}));check(about(coord(*body.baked,beside,0),5-.5*.5625)&&coord(*body.baked,beside,2)==0,"Pinch moves towards the centre by strength times falloff");
    {const auto ridge=evaluate(flat,sculpt(flat,{stroke("crease",{4,4,0},2,-.5)}));check(about(coord(*ridge.baked,middle,2),.5)&&coord(*ridge.baked,beside,0)<5,"A negative crease raises a ridge and draws the sides together");}
    body=evaluate(flat,sculpt(flat,{stroke("crease",{4,4,0},2,.5)}));check(about(coord(*body.baked,middle,2),-.5)&&coord(*body.baked,beside,0)<5,"Crease pushes in by its depth and draws the sides together");
    auto turn=stroke("twist",{4,4,0},2,30);turn.set("direction",vec({0,0,1}));body=evaluate(flat,sculpt(flat,{turn}));
    const double angle=30*.5625*3.14159265358979323846/180;check(about(coord(*body.baked,beside,0),4+std::cos(angle))&&about(coord(*body.baked,beside,1),4+std::sin(angle)),"Twist turns about its axis by strength times falloff");
    // Symmetry: one stroke, both sides; a stroke on the plane acts once.
    // The second stroke gets an explicit direction: the first one tilts the surface under it slightly.
    auto onPlane=stroke("draw",{4,6,0},1.5,.5);onPlane.set("direction",vec({0,0,1}));
    f=sculpt(flat,{stroke("draw",{2,4,0},1.5,1),onPlane});f.nativeSpec.set("symmetry",V::makeStr("x"));f.p={{"symmetry_origin","4"}};body=evaluate(flat,f);
    check(body.nativeData.find("affected_vertices_per_stroke")->arr[0].num==18&&body.nativeData.find("affected_vertices_per_stroke")->arr[1].num==9,"A mirrored stroke counts the vertices on both sides");
    check(about(coord(*body.baked,4*9+2,2),1)&&about(coord(*body.baked,4*9+6,2),1)&&about(coord(*body.baked,6*9+4,2),.5),"Symmetry mirrors a stroke across its plane and leaves one on the plane single");
    check(body.nativeData.find("strokes_on_symmetry_plane")->num==1&&body.nativeData.find("symmetry_axis")->str=="x","Symmetry is reported");
    rejects([&]{evaluate(flat,sculpt(flat,{stroke("draw",{40,40,0},1,1)}));},"touches no vertex");
    rejects([&]{evaluate(flat,sculpt(flat,{stroke("carve",{4,4,0},1,1)}));},"brush must be");
    rejects([&]{evaluate(flat,sculpt(flat,{stroke("grab",{4,4,0},1,1)}));},"grab needs direction");
    rejects([&]{auto bad=stroke("draw",{4,4,0},1,1);bad.set("depth",V::makeNum(1));evaluate(flat,sculpt(flat,{bad}));},"unknown field");
    rejects([&]{auto bad=stroke("pinch",{4,4,0},1,2);evaluate(flat,sculpt(flat,{bad}));},"strength");
    rejects([&]{auto bad=sculpt(flat,{});evaluate(flat,bad);},"1..64");
    rejects([&]{auto bad=sculpt(flat,{stroke("draw",{4,4,0},1,1)});bad.p={{"symmetry_origin","1"}};evaluate(flat,bad);},"needs native.symmetry");
    rejects([&]{auto bad=sculpt(flat,{stroke("draw",{4,4,0},1,1)});bad.nativeSpec.set("source_topology",V::makeStr("stale"));evaluate(flat,bad);},"topology changed");
    // A stroke that drags a closed mesh through itself is refused, not repaired.
    rejects([&]{auto drag=stroke("grab",{0,0,2},.5,1);drag.set("direction",vec({0,0,-6}));evaluate(solid,sculpt(solid,{drag}));},"Sculpt mesh edit");
    rejects([&]{evaluate(flat,sculpt(flat,{stroke("draw",{4,4,0},1,1)}),true);},"p.sample=1");
    // Overlapping mirrored spheres blend: the plane vertex gets one stroke's effect, and the result is symmetric.
    auto overlap=stroke("draw",{3.5,4,0},1.5,1);overlap.set("direction",vec({0,0,1}));f=sculpt(flat,{overlap});f.nativeSpec.set("symmetry",V::makeStr("x"));f.p={{"symmetry_origin","4"}};body=evaluate(flat,f);
    check(about(coord(*body.baked,4*9+4,2),64.0/81.0)&&coord(*body.baked,4*9+3,2)==coord(*body.baked,4*9+5,2),"Overlapping symmetric strokes blend instead of adding up");
    // A stroke on the plane is its own mirror image: grabbing across the plane cancels.
    auto across=stroke("grab",{4,4,0},1.5,1);across.set("direction",vec({1,0,0}));f=sculpt(flat,{across});f.nativeSpec.set("symmetry",V::makeStr("x"));f.p={{"symmetry_origin","4"}};rejects([&]{evaluate(flat,f);},"move no vertex");
    // One of two closed shells turned inside out is refused even though the total volume keeps its sign.
    const auto shells=mesh({{0,0,0},{2,0,0},{0,2,0},{0,0,2},{-50,0,0},{-48,0,0},{-50,2,0},{-50,0,2}},{0,2,1,0,1,3,1,2,3,2,0,3,4,6,5,4,5,7,5,6,7,6,4,7});
    auto shrink=stroke("inflate",{.5,.5,.5},2,-1.2);shrink.set("falloff",V::makeStr("constant"));rejects([&]{evaluate(shells,sculpt(shells,{shrink}));},"inside out");
}

void subdividing(){
    const auto solid=tetra();const double volume=ark::analyzeMesh(solid).signedVolume;
    auto f=edit(solid,"subdivide");auto body=evaluate(solid,f);auto audit=ark::analyzeMesh(*body.baked);
    check(audit.triangles==16&&audit.vertices==10&&audit.closedOriented()&&about(audit.signedVolume,volume,1e-5),"Midpoint subdivision quadruples the triangles and keeps the shape");
    check(body.nativeData.find("shape_preserved")->b&&body.nativeData.find("subdivision_scheme")->str=="midpoint","Midpoint scheme reports the shape as preserved");
    for(size_t i=0;i<solid.pos.size();++i)check(solid.pos[i]==body.baked->pos[i],"Midpoint subdivision leaves the original vertices where they were");
    f.nativeSpec.set("scheme",V::makeStr("loop"));body=evaluate(solid,f);audit=ark::analyzeMesh(*body.baked);
    check(audit.triangles==16&&audit.closedOriented()&&audit.signedVolume>0&&audit.signedVolume<volume&&!body.nativeData.find("shape_preserved")->b,"Loop subdivision smooths a closed mesh inwards and says so");
    const auto sheet=quad();f=edit(sheet,"subdivide");f.p={{"levels","2"}};body=evaluate(sheet,f);audit=ark::analyzeMesh(*body.baked);
    check(audit.triangles==32&&audit.boundaryEdges==16&&about(audit.area,4,1e-5),"Two levels on an open sheet keep its outline and area");
    f.nativeSpec.set("scheme",V::makeStr("loop"));body=evaluate(sheet,f);for(size_t v=0;v<body.baked->vertCount();++v)check(coord(*body.baked,(ark::u32)v,2)==0,"Loop subdivision keeps a planar sheet planar");
    const auto dense=grid(80);f=edit(dense,"subdivide");f.p={{"levels","3"}};rejects([&]{evaluateBaked(dense,f);},"262144 output triangles");
    f=edit(sheet,"subdivide");f.p={{"levels","1.5"}};rejects([&]{evaluate(sheet,f);},"integer");
    f=edit(sheet,"subdivide");f.nativeSpec.set("scheme",V::makeStr("catmull"));rejects([&]{evaluate(sheet,f);},"midpoint or loop");
    f=edit(sheet,"subdivide");f.p={{"target_length","1"}};rejects([&]{evaluate(sheet,f);},"Unknown subdivide mesh parameter");
}

void deforming(){
    const auto source=column(8);const ark::u32 top=8*4+2; // (0.5, 0.5, 4)
    check(about(ark::analyzeMesh(source).signedVolume,4,1e-5),"Column fixture is a closed 1 x 1 x 4 solid");
    auto deform=[&](const char* mode,const char* axis){auto f=edit(source,"deform");f.nativeSpec.set("mode",V::makeStr(mode));f.nativeSpec.set("axis",V::makeStr(axis));return f;};
    auto f=deform("twist","z");f.p={{"angle","90"}};auto body=evaluate(source,f);
    check(about(coord(*body.baked,top,0),-.5)&&about(coord(*body.baked,top,1),.5)&&about(coord(*body.baked,2,0),.5)&&ark::analyzeMesh(*body.baked).closedOriented(),"Twist turns the far end by its angle and leaves the near end");
    f=deform("taper","z");f.p={{"factor",".5"}};body=evaluate(source,f);
    check(about(coord(*body.baked,top,0),.25)&&about(ark::analyzeMesh(*body.baked).signedVolume,7.0/3.0,1e-4),"Taper scales the section linearly: the frustum's exact volume");
    f=deform("stretch","z");f.p={{"factor","2"}};body=evaluate(source,f);check(about(coord(*body.baked,top,2),8)&&about(ark::analyzeMesh(*body.baked).signedVolume,8,1e-4),"Stretch scales along its axis");
    f.p["preserve_volume"]="1";body=evaluate(source,f);check(about(ark::analyzeMesh(*body.baked).signedVolume,4,1e-4)&&body.nativeData.find("preserve_volume")->b,"Stretch can keep the volume by thinning the section");
    f.p["to"]="2";rejects([&]{evaluate(source,f);},"does not apply");
    f=deform("bend","z");f.nativeSpec.set("toward",V::makeStr("x"));f.p={{"angle","90"}};body=evaluate(source,f);
    const double radius=4/(3.14159265358979323846/2);
    check(about(coord(*body.baked,top,0),radius,1e-3)&&about(coord(*body.baked,top,2),radius-.5,1e-3)&&about(coord(*body.baked,top,1),.5),"Bend carries the far end round an arc of the given angle");
    check(about(body.nativeData.find("bend_radius_mm")->num,radius,1e-6)&&ark::analyzeMesh(*body.baked).closedOriented(),"Bend reports its radius and keeps the mesh closed");
    f.p={{"angle","180"},{"from","1"},{"to","1.5"}};rejects([&]{evaluate(source,f);},"smaller than the section");
    f=deform("bend","z");f.nativeSpec.set("toward",V::makeStr("z"));f.p={{"angle","30"}};rejects([&]{evaluate(source,f);},"perpendicular");
    f=deform("twist","z");rejects([&]{evaluate(source,f);},"Missing mesh parameter: angle");
    f=deform("shear","z");rejects([&]{evaluate(source,f);},"twist, taper, bend or stretch");
    const auto sheet=quad();auto flat=edit(sheet,"deform");flat.nativeSpec.set("mode",V::makeStr("twist"));flat.nativeSpec.set("axis",V::makeStr("z"));flat.p={{"angle","10"}};rejects([&]{evaluate(sheet,flat);},"extent along its axis");
    f=deform("taper","z");f.p={{"factor",".5"},{"angle","30"}};rejects([&]{evaluate(source,f);},"does not apply p.angle");
    f=deform("taper","z");f.nativeSpec.set("toward",V::makeStr("x"));f.p={{"factor",".5"}};rejects([&]{evaluate(source,f);},"does not apply native.toward");
    // Stretch anchored at the far end: from is the top of the column.
    f=deform("stretch","z");f.p={{"factor","2"},{"from","4"}};body=evaluate(source,f);check(about(coord(*body.baked,top,2),4)&&about(coord(*body.baked,2,2),-4),"Stretch can be anchored at the top of its axis");
    f.p["preserve_volume"]=".5";rejects([&]{evaluate(source,f);},"must be 0 or 1");
}

void mirroring(){
    const auto half=quad();auto f=edit(half,"mirror");f.nativeSpec.set("plane",V::makeStr("x"));auto body=evaluate(half,f);auto audit=ark::analyzeMesh(*body.baked);
    check(audit.vertices==6&&audit.triangles==4&&audit.boundaryEdges==6&&about(audit.area,8,1e-5)&&about(audit.bounds.mn.x,-2),"Mirror welds the plane vertices and doubles the sheet");
    check(body.nativeData.find("shared_plane_vertices")->num==2&&body.nativeData.find("mirrored_vertices")->num==2,"Mirror reports shared and mirrored vertices");
    f.p={{"origin","1"}};rejects([&]{evaluate(half,f);},"crosses the plane");
    f.p={{"origin","2"}};f.nativeSpec.set("side",V::makeStr("negative"));body=evaluate(half,f);check(about(ark::analyzeMesh(*body.baked).bounds.mx.x,4),"Mirror takes a source on the negative side");
    const auto solid=tetra();f=edit(solid,"mirror");f.nativeSpec.set("plane",V::makeStr("x"));rejects([&]{evaluate(solid,f);},"lying in the mirror plane");
    f.p={{"origin","-1"}};body=evaluate(solid,f);audit=ark::analyzeMesh(*body.baked);
    check(audit.closedOriented()&&audit.components==2&&about(audit.signedVolume,2*ark::analyzeMesh(solid).signedVolume,1e-5),"Mirror of a closed mesh off the plane is two closed shells");
    f=edit(half,"mirror");rejects([&]{evaluate(half,f);},"needs plane");
}

void relaxingAndNoise(){
    auto source=grid(6);const ark::u32 moved=3*7+3;source.pos[3*moved]+=.3f;source.computeNormals();
    auto f=edit(source,"relax");f.p={{"iterations","32"},{"strength","1"}};auto body=evaluate(source,f);
    check(std::abs(coord(*body.baked,moved,0)-3)<.05&&coord(*body.baked,moved,2)==0&&coord(*body.baked,0,0)==0,"Relax slides a vertex back along the surface and pins the boundary");
    check(body.nativeData.find("relax_model")->str=="tangential_laplacian_boundary_and_feature_pinned","Relax names its model");
    f.p["iterations"]="2.5";rejects([&]{evaluate(source,f);},"integer");
    const auto flat=grid(8);f=edit(flat,"noise");f.p={{"amplitude",".2"},{"scale","3"},{"seed","7"}};body=evaluate(flat,f);const auto first=body.baked->pos;
    const double largest=body.nativeData.find("maximum_vertex_displacement_mm")->num;check(largest>0&&largest<=.2+1e-5,"Noise stays within its amplitude");
    check(evaluate(flat,f).baked->pos==first,"Noise is deterministic for one seed");
    for(int x=0;x<=8;++x)check(coord(*body.baked,(ark::u32)x,2)==0,"Noise pins the boundary by default");
    f.p["seed"]="8";check(evaluate(flat,f).baked->pos!=first,"Another seed gives another surface");
    f.p["pin_boundary"]="0";bool rim=false;body=evaluate(flat,f);for(int x=0;x<=8;++x)rim=rim||coord(*body.baked,(ark::u32)x,2)!=0;check(rim,"Unpinned noise moves the boundary");
    f.p["octaves"]="3";check(evaluate(flat,f).nativeData.find("octaves")->num==3,"Noise takes octaves");
    f.p["seed"]="1.5";rejects([&]{evaluate(flat,f);},"integers");
    f.p["seed"]="1";f.p["pin_boundary"]=".5";rejects([&]{evaluate(flat,f);},"must be 0 or 1");
    // Relax keeps sharp edges and corners: on a box every vertex is on one, so nothing moves.
    const auto box=column(8);f=edit(box,"relax");body=evaluate(box,f);
    check(body.nativeData.find("pinned_vertices")->num==36&&body.baked->pos==box.pos,"Relax pins vertices where faces meet at more than feature_angle");
    f=edit(flat,"noise");f.p={{"scale","3"}};rejects([&]{evaluate(flat,f);},"Missing mesh parameter: amplitude");
}

void solidifying(){
    const auto sheet=quad();auto f=edit(sheet,"solidify");f.p={{"thickness","-0.5"}};auto body=evaluate(sheet,f);auto audit=ark::analyzeMesh(*body.baked);
    check(audit.closedOriented()&&about(audit.signedVolume,2,1e-5)&&audit.triangles==12&&body.nativeData.find("wall_triangles")->num==8,"Solidify turns an open sheet into a closed solid of area times thickness");
    check(body.nativeData.find("residual_boundary_edges")->num==0&&!body.nativeData.find("input_was_closed")->b,"Solidify closes the boundary with walls");
    f.p={{"thickness","0.5"}};audit=ark::analyzeMesh(*evaluate(sheet,f).baked);check(audit.closedOriented()&&about(audit.signedVolume,2,1e-5),"Solidify along the normals faces outwards too");
    const auto solid=tetra();f=edit(solid,"solidify");f.p={{"thickness","-0.1"}};body=evaluate(solid,f);audit=ark::analyzeMesh(*body.baked);
    check(audit.closedOriented()&&audit.components==2&&audit.signedVolume>0&&audit.signedVolume<ark::analyzeMesh(solid).signedVolume&&body.nativeData.find("input_was_closed")->b,"Solidify of a closed mesh inwards is a hollow shell");
    f.p={{"thickness","0"}};rejects([&]{evaluate(solid,f);},"nonzero");
    // Offsetting inward past the centre turns the inner shell inside out without any crossing.
    f.p={{"thickness","-100"}};rejects([&]{evaluate(solid,f);},"smaller thickness");
    const auto box=column(1);f=edit(box,"solidify");f.p={{"thickness","-10"}};rejects([&]{evaluate(box,f);},"smaller thickness");
    // An inside-out closed input is named, not reported as a collapse.
    const auto inverted=mesh({{0,0,0},{2,0,0},{0,2,0},{0,0,2}},{0,1,2,0,3,1,1,3,2,2,3,0});f=edit(inverted,"solidify");f.p={{"thickness","-0.1"}};rejects([&]{evaluate(inverted,f);},"inside out");
    // An unreferenced vertex does not block solidify.
    auto spare=quad();spare.addVertex({9,9,9});spare.computeNormals();f=edit(spare,"solidify");f.p={{"thickness","0.5"}};audit=ark::analyzeMesh(*evaluate(spare,f).baked);
    check(audit.triangles==12&&about(audit.signedVolume,2,1e-5),"Solidify accepts a mesh with an unreferenced vertex");
    f=edit(sheet,"solidify");rejects([&]{evaluate(sheet,f);},"Missing mesh parameter: thickness");
}

void capacity(){
    // Earlier mesh operations keep their 12000-triangle input limit.
    const auto big=grid(80);check(big.triCount()==12800,"Capacity fixture has 12800 triangles");
    auto old=edit(big,"remesh");old.p={{"target_length","2"}};rejects([&]{evaluateBaked(big,old);},"accepts at most 12000 triangles");
    // A sculpt edit takes it.
    ark::Body body;const auto first=sculpt(big,{stroke("draw",{40,40,0},6,1)});const double small=millis([&]{body=evaluateBaked(big,first);});
    check(about(coord(*body.baked,40*81+40,2),1),"Sculpt works above the earlier 12000-triangle limit");
    // Two subdivision levels give 204800 triangles, and a sculpt edit on them still checks crossings.
    auto sub=edit(big,"subdivide");sub.p={{"levels","2"}};ark::Body fine;const double subdivided=millis([&]{fine=evaluateBaked(big,sub);});
    check(fine.baked->triCount()==204800&&ark::analyzeMesh(*fine.baked).boundaryEdges==320*4,"Two levels of 12800 triangles give 204800 with the outline kept");
    const ark::Mesh fineMesh=*fine.baked;auto swell=stroke("inflate",{40,40,0},10,.5);
    ark::Body deep;const double sculpted=millis([&]{deep=evaluateBaked(fineMesh,sculpt(fineMesh,{swell}));});
    check(deep.nativeData.find("self_intersections_checked")->b&&deep.nativeData.find("affected_vertices_per_stroke")->arr[0].num>1000,"A stroke on 204800 triangles moves the vertices in its sphere and checks crossings");
    // The new limit is enforced on input and on output.
    const auto huge=grid(363);check(huge.triCount()>ark::kSculptMaxTriangles,"Limit fixture exceeds 262144 triangles");
    rejects([&]{evaluateBaked(huge,sculpt(huge,{stroke("draw",{1,1,0},1,1)}));},"accepts at most 262144 triangles");
    // The bounding-volume check: clean on 204800 triangles, and a piercing triangle is found.
    V report;const double clean=millis([&]{report=ark::inspectMeshSelfIntersections(fineMesh);});
    check(report.find("self_intersection_pairs")->num==0&&report.find("check_complete")->b,"Clean subdivided sheet has no crossings");
    auto pierced=fineMesh;const auto v=(ark::u32)pierced.vertCount();pierced.addVertex({10.3,10.35,-1});pierced.addVertex({10.62,10.35,1});pierced.addVertex({10.3,10.71,1});pierced.addTri3(v,v+1,v+2);
    const auto found=ark::inspectMeshSelfIntersections(pierced);
    check(found.find("self_intersection_pairs")->num>0&&!found.find("self_intersection_examples")->arr.empty()&&found.find("self_intersection_examples")->arr[0].find("triangle_b")->num==(double)(pierced.triCount()-1),"A triangle piercing the sheet is reported against the sheet");
    // The hierarchy finds exactly the candidate pairs an exhaustive scan finds (two grids cutting each other).
    {
        ark::Mesh crossing=grid(40);const auto offset=(ark::u32)crossing.vertCount();
        for(int y=0;y<=40;++y)for(int x=0;x<=40;++x){const double t=(double)y;crossing.addVertex({(double)x+.37,10+t*.6,-6+t*.5});}
        for(int y=0;y<40;++y)for(int x=0;x<40;++x){const ark::u32 a=offset+y*41+x,b=a+1,c=a+41,d=c+1;crossing.addTri3(a,b,c);crossing.addTri3(b,d,c);}
        const size_t n=crossing.triCount();std::vector<std::array<double,6>> box(n);
        for(size_t t=0;t<n;++t){auto& b=box[t];b={1e300,1e300,1e300,-1e300,-1e300,-1e300};for(int k=0;k<3;++k)for(int axis=0;axis<3;++axis){const double v=coord(crossing,crossing.idx[3*t+k],axis);b[axis]=std::min(b[axis],v);b[3+axis]=std::max(b[3+axis],v);}}
        size_t exhaustive=0;const double tol=1e-7;
        for(size_t i=0;i<n;++i)for(size_t j=i+1;j<n;++j){bool overlap=true;for(int axis=0;axis<3&&overlap;++axis)overlap=box[j][axis]<=box[i][3+axis]+tol&&box[i][axis]<=box[j][3+axis]+tol;exhaustive+=overlap;}
        const auto checked=ark::inspectMeshSelfIntersections(crossing);
        check(checked.find("candidate_triangle_pairs")->num==(double)exhaustive&&checked.find("self_intersection_pairs")->num>0,"Bounding-volume candidates equal an exhaustive pair scan");
    }
    // The preview gives the same positions as the evaluated edit, and an invalid stroke leaves the mesh alone.
    V strokes=V::makeArr();strokes.arr.push_back(stroke("draw",{40,40,0},6,1));ark::Mesh preview=big;std::string error;
    check(ark::sculptPreviewStrokes(preview,strokes,"",0,error)&&preview.pos==body.baked->pos,"Preview strokes match the evaluated sculpt edit");
    V bad=V::makeArr();bad.arr.push_back(stroke("carve",{40,40,0},6,1));ark::Mesh untouched=big;
    check(!ark::sculptPreviewStrokes(untouched,bad,"",0,error)&&error.find("brush must be")!=std::string::npos&&untouched.pos==big.pos,"An invalid preview stroke leaves the mesh unchanged");
    ark::Mesh mirrored=big;check(ark::sculptPreviewStrokes(mirrored,strokes,"x",40,error)&&mirrored.pos==preview.pos,"A stroke on the symmetry plane previews once");
    std::cout<<"SCULPT_SCALE sculpt_12800_ms="<<small<<" subdivide_to_204800_ms="<<subdivided<<" sculpt_204800_ms="<<sculpted<<" self_check_204800_ms="<<clean<<std::endl;
}

void persistenceAndRollback(){
    const auto source=grid(8);ark::AgentSession session;apply(session,{addCommand(source)});
    auto f=sculpt(source,{stroke("draw",{4,4,0},3,1)});apply(session,{editCommand(f)});
    V serialized;const auto text=ark::documentToJson(session.document,true,false);check(arkjson::parse(text,serialized),"090B document JSON parses");
    check(serialized.find("version")->num==62,"Sculpt mesh edits conditionally require format 62");
    ark::Document restored;std::string error;check(ark::documentFromJson(text,restored,&error),error.c_str());restored.recompute();
    check(restored.evalBodies.size()==2&&about(coord(*restored.evalBodies.back().baked,4*9+4,2),1),"Sculpt recipe survives the JSON round trip and recompute");
    serialized.set("version",V::makeNum(61));check(!ark::documentFromJson(serialized.dump(),restored,&error),"Format 61 rejects 090B mesh edits");
    const auto before=ark::documentToJson(session.document,true,false);const auto revision=session.revision;
    auto bad=sculpt(source,{stroke("draw",{40,40,0},1,1)});
    V param=V::makeObj();param.set("op",V::makeStr("param.set"));param.set("name",V::makeStr("must_rollback"));param.set("expr",V::makeStr("100"));
    rejects([&]{apply(session,{param,editCommand(bad)});},"touches no vertex");check(session.revision==revision&&ark::documentToJson(session.document,true,false)==before,"A refused stroke rolls back the whole batch");
    // An older mesh document keeps its older format.
    ark::AgentSession plain;apply(plain,{addCommand(source)});V old;check(arkjson::parse(ark::documentToJson(plain.document,true,false),old)&&old.find("version")->num<62,"A document without 090B operations keeps its earlier format");
}
}

int main(){try{auto run=[](const char* name,auto test){try{test();}catch(const std::exception& e){throw std::runtime_error(std::string(name)+": "+e.what());}};run("sculpt",sculpting);run("subdivide",subdividing);run("deform",deforming);run("mirror",mirroring);run("relax/noise",relaxingAndNoise);run("solidify",solidifying);run("capacity",capacity);run("persistence/rollback",persistenceAndRollback);std::cout<<"090B mesh sculpting passed\n";return 0;}catch(const std::exception& e){std::cerr<<"090B mesh sculpting failed: "<<e.what()<<'\n';return 1;}}
