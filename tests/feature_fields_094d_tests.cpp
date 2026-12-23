// 094D (D.02): a parameter an operation never reads is reported when a command
// authors it, and changes nothing for documents and programs that already hold
// one. Argument: the examples directory. Examples are read, never written.
#include "ark/agent.hpp"
#include "ark/document_container.hpp"
#include "ark/feature_fields_094d.hpp"
#include "ark/parametric_programs.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

using namespace ark;
using V=arkjson::Value;
namespace {
void check(bool ok,const std::string& message){if(!ok)throw std::runtime_error(message);}
V json(const std::string& text){V value;check(arkjson::parse(text,value),"Fixture JSON parses: "+text.substr(0,120));return value;}
bool has(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
V request(const AgentSession& session,const std::string& commands){V args=V::makeObj();args.set("expected_revision",V::makeNum((double)session.revision));args.set("commands",json(commands));return args;}
V apply(AgentSession& session,const std::string& commands){const auto reply=session.call("doc_apply",request(session,commands));check(!reply.find("isError")->b,reply.dump());return *reply.find("structuredContent");}
double volume(const AgentSession& session,size_t body=0){return session.document.evalBodies.at(body).nativeData.find("report")->find("volume_mm3")->num;}
V bounds(const AgentSession& session,size_t body=0){return *session.document.evalBodies.at(body).nativeData.find("report")->find("bounds_mm");}

// Rejected through both tools, naming every fragment, with the document as it was.
std::string refused(AgentSession& session,const std::string& commands,const std::vector<const char*>& fragments){
    const auto before=documentToJson(session.document);const auto revision=session.revision;
    const auto reply=session.call("doc_apply",request(session,commands));const auto& data=*reply.find("structuredContent");
    check(reply.find("isError")->b,"Unused key must be refused: "+commands);
    const auto message=data.find("error")->str;
    check(data.find("error_code")->str=="UNUSED_PARAMETER"&&data.find("document_unchanged")->b&&data.find("command_index"),reply.dump());
    for(const char* fragment:fragments)check(has(message,fragment),std::string("Report names '")+fragment+"': "+message);
    const auto preview=session.call("doc_preview",request(session,commands));const auto& candidate=*preview.find("structuredContent");
    check(!candidate.find("valid")->b&&!candidate.find("candidate_id")&&candidate.find("candidate_result")->find("error")->str==message,"Preview reports the same key: "+preview.dump());
    check(session.revision==revision&&documentToJson(session.document)==before,"A refused key leaves the document unchanged");
    return message;
}

void reportedCases(){
    AgentSession session;
    auto message=refused(session,R"([{"op":"feature.add","type":"native_solid","name":"Box","native":{"op":"box"},"p":{"width":1,"depth":1,"height":1,"x":5,"colour":3}}])",
        {"native_solid box does not read","p.x","p.colour","p:{width, depth, height}","op:\"transform\"","plane.set","assembly.add"});
    check(!has(message,"p.width")&&!has(message,"p.height"),"Only unread keys are listed: "+message);
    refused(session,R"([{"op":"feature.add","type":"native_solid","name":"Pin","native":{"op":"cylinder"},"p":{"radius":2,"height":9,"tz":4}}])",{"native_solid cylinder does not read p.tz","radius, height","op:\"transform\""});
    refused(session,R"([{"op":"feature.add","type":"box","name":"Legacy","p":{"dx":1,"dy":1,"dz":1,"x":5}}])",{"box does not read p.x","dx, dy, dz","op:\"transform\""});
    refused(session,R"([{"op":"feature.add","type":"native_solid","name":"Box","native":{"op":"box","centre":[1,2,3]},"p":{"width":1,"depth":1,"height":1}}])",{"does not read native.centre","op:\"transform\""});
    // The operation may be named in p, and a later command of a batch is located.
    const auto reply=session.call("doc_apply",request(session,R"([{"op":"param.set","name":"w","expr":4},{"op":"feature.add","type":"native_solid","name":"Ball","p":{"op":"sphere","radius":"w","cx":1}}])"));
    check(reply.find("structuredContent")->find("command_index")->num==1&&has(reply.dump(),"native_solid sphere does not read p.cx"),reply.dump());
}

void placementWorks(){
    // The alternatives named by the report do move the body.
    AgentSession session;apply(session,R"([
        {"op":"feature.add","type":"native_solid","name":"Box","native":{"op":"box"},"p":{"width":2,"depth":3,"height":4,"density":7.85}},
        {"op":"feature.add","type":"native_solid","name":"Placed","inputs":["Box"],"native":{"op":"transform"},"p":{"tx":5}},
        {"op":"plane.set","name":"Raised","p":{"oz":10}},
        {"op":"sketch.set","name":"Outline","sketch":{"plane":"Raised","entities":[{"kind":"circle","name":"c","dof":[0,0,2]}],"constraints":[]}},
        {"op":"feature.add","type":"native_solid","name":"Post","native":{"op":"extrude"},"p":{"sketch":"Outline","depth":3}},
        {"op":"feature.add","type":"native_solid","name":"Drilled","inputs":["Box"],"native":{"op":"hole","cutter":{"kind":"circle","plane":"XY","cx":1,"cy":1.5,"offset":0,"radius":0.5,"depth":4}}}])");
    check(std::abs(bounds(session,1).arr[0].num-5)<1e-6&&std::abs(bounds(session,2).arr[2].num-10)<1e-6,"Transform and datum place the bodies");
    check(std::abs(volume(session,3)-(24-3.14159265358979323846))<1e-6,"cx and cy with a datum plane place the hole inside the box");
}

void otherOperations(){
    AgentSession session;apply(session,R"([
        {"op":"sketch.set","name":"Outline","sketch":{"plane":"XY","entities":[{"kind":"circle","name":"c","dof":[0,0,6]}],"constraints":[]}},
        {"op":"feature.add","type":"native_solid","name":"Stock","native":{"op":"box"},"p":{"width":30,"depth":20,"height":10}},
        {"op":"feature.add","type":"native_solid","name":"Tool","native":{"op":"cylinder"},"p":{"radius":3,"height":30}}])");
    struct Case {const char* command;std::vector<const char*> fragments;};
    for(const auto& item:std::vector<Case>{
        {R"({"type":"native_solid","native":{"op":"extrude"},"p":{"sketch":"Outline","depth":5,"plane":"XZ"}})",{"extrude does not read p.plane","sketch","plane.set"}},
        {R"({"type":"native_solid","native":{"op":"extrude"},"p":{"sketch":"Outline","depth":5,"distance":9}})",{"p.distance","depth, direction, symmetric, start_offset, thickness, sketch"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"hole","cutter":{"kind":"circle","radius":2,"depth":10}},"p":{"x":4}})",{"hole does not read p.x","native:{cutter"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"hole","cutter":{"kind":"circle","radius":2,"depth":10,"x":8,"y":5}}})",{"native.cutter.x, native.cutter.y","radius, depth","plane (a datum name such as XY) with cx, cy and offset"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"hole","cutter":{"kind":"circle","radius":2,"depth":10,"cx":8,"cy":5}}})",{"native.cutter.cx, native.cutter.cy"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"hole","cutter":{"kind":"slot","plane":"XY","length":8,"width":4,"radius":2,"depth":10}}})",{"native.cutter.radius","slot cutter reads length, width"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"fillet","selection":"sharp"},"p":{"radius":1,"segments":8}})",{"fillet does not read p.segments","radius, min_angle","edges, selection"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"chamfer","selection":"sharp"},"p":{"distance":1,"size":2}})",{"chamfer does not read p.size"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"shell","faces":["z_max"],"direction":"in"},"p":{"thickness":-1}})",{"shell does not read native.direction"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"offset"},"p":{"distance":1,"thickness":1}})",{"offset does not read p.thickness"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"linear_pattern"},"p":{"count":2,"dx":40,"spacing":5}})",{"linear_pattern does not read p.spacing","count, dx, dy, dz, fuse"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"circular_pattern"},"p":{"count":3,"step":30,"radius":50}})",{"circular_pattern does not read p.radius","count, step, ox, oy, oz, fuse","native:{axis}"}},
        // Accepted, but in the other object.
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"mirror"},"p":{"plane":"XZ"}})",{"p.plane is read as native.plane"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"transform","tx":5}})",{"native.tx is read as p.tx"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"transform"},"p":{"x":5}})",{"transform does not read p.x","tx, ty, tz, rx, ry, rz"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"transform","frame":[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]},"p":{"tx":5}})",{"does not read p.tx","With native.frame set"}},
        {R"({"type":"native_solid","inputs":["Stock"],"native":{"op":"split_plane","plane":"XY","keep":"positive"},"p":{"offset":5}})",{"split_plane does not read p.offset","ox, oy, oz"}},
        {R"({"type":"native_solid","inputs":["Stock","Tool"],"native":{"op":"cut"},"p":{"tx":5}})",{"cut does not read p.tx"}},
        // Legacy types and conditional keys.
        {R"({"type":"extrude","p":{"sketch":"Outline","height":5,"plane":"XZ"}})",{"extrude does not read p.plane","p.sketch supplies the outline and its plane"}},
        {R"({"type":"tube","p":{"width":40,"height":20,"wall":2,"tail":50}})",{"tube does not read p.width, p.height","p.section:\"rect\" reads width and height"}},
        {R"({"type":"boolean","inputs":["Stock","Tool"],"p":{"op":"cut"}})",{"boolean does not read p.op","mode selects 0 union, 1 cut or 2 common"}},
        {R"({"type":"transform","inputs":["Stock"],"p":{"x":5}})",{"transform does not read p.x","tx, ty, tz, rx, ry, rz"}},
        {R"({"type":"extrude_surface","p":{"sketch":"Outline","distance":5,"solid":1,"tz":3}})",{"extrude_surface does not read p.tz"}},
        {R"({"type":"loft","native":{"sections":["Outline","Outline"]},"p":{"solid":1,"tolerance":0.01}})",{"loft does not read p.tolerance"}},
        {R"({"type":"curve","native":{"start":[0,0,0],"segments":[{"kind":"line","to":[1,0,0]}]},"p":{"z":3}})",{"curve does not read p.z"}},
        {R"({"type":"sheet_metal","p":{"width":40,"leg_a":20,"leg_b":20,"thickness":2,"inner_radius":2,"angle":90,"k_factor":0.4,"x":4}})",{"sheet_metal does not read p.x"}}}){
        V command=json(item.command);command.set("op",V::makeStr("feature.add"));command.set("name",V::makeStr("Probe"));V list=V::makeArr();list.arr.push_back(command);refused(session,list.dump(),item.fragments);
    }
    // Operations with their own field check keep it and its wording.
    for(const auto& [command,reason]:std::vector<std::pair<const char*,const char*>>{
        {R"([{"op":"feature.add","type":"native_solid","name":"Wedge","native":{"op":"wedge"},"p":{"width":4,"depth":4,"height":4,"top_width":2,"x":1}}])","Unknown wedge field: x"},
        {R"([{"op":"feature.add","type":"native_solid","name":"Box","native":{"op":"box","regions":[]},"p":{"width":4,"depth":4,"height":4}}])","native.regions applies to extrude"}}){
        const auto reply=session.call("doc_apply",request(session,command));check(reply.find("isError")->b&&has(reply.dump(),reason),reply.dump());
    }
}

void edits(){
    AgentSession session;apply(session,R"([{"op":"feature.add","type":"native_solid","name":"Box","native":{"op":"box"},"p":{"width":2,"depth":3,"height":4}}])");
    refused(session,R"([{"op":"feature.edit","id":"Box","p":{"width":5,"tx":10}}])",{"does not read p.tx"});
    refused(session,R"([{"op":"feature.edit","id":"Box","native":{"op":"box","origin":[1,2,3]}}])",{"does not read native.origin"});
    apply(session,R"([{"op":"feature.edit","id":"Box","p":{"width":5,"density":2.7}}])");
    check(std::abs(volume(session)-60)<1e-6,"A read key still edits the body");
}

// Fields of the command itself, beside p and native.
void commandFields(){
    AgentSession session;apply(session,R"([
        {"op":"feature.add","type":"native_solid","name":"Box","native":{"op":"box"},"p":{"width":2,"depth":3,"height":4}},
        {"op":"feature.add","type":"native_solid","name":"Pin","native":{"op":"cylinder"},"p":{"radius":1,"height":4}},
        {"op":"assembly.add","name":"One","feature":"Box","fixed":true},{"op":"assembly.add","name":"Two","feature":"Pin"},
        {"op":"mate.add","a":"One","b":"Two","type":"rigid","reference_a":"origin","reference_b":"origin"}])");
    struct Case {const char* command;std::vector<const char*> fragments;};
    for(const auto& item:std::vector<Case>{
        {R"({"op":"feature.add","type":"native_solid","name":"A","native":{"op":"box"},"p":{"width":1,"depth":1,"height":1},"position":[5,0,0]})",{"feature.add does not read the command field position","type, name, p, native, inputs","op:\"transform\"","assembly.add"}},
        {R"({"op":"feature.add","type":"box","name":"A","dx":5,"dy":5,"dz":5})",{"command field dx, dy, dz","dx belongs in p.","dz belongs in p."}},
        {R"({"op":"feature.add","type":"native_solid","name":"A","inputs":["Box"],"native":{"op":"shell"},"p":{"thickness":-0.2},"faces":["z_max"]})",{"faces belongs in native."}},
        {R"({"op":"feature.add","type":"box","name":"A","suppressed":true})",{"suppressed is read by feature.edit only."}},
        {R"({"op":"feature.add","type":"box","name":"A","density":7.8})",{"density belongs in p."}},
        {R"({"op":"feature.edit","id":"Box","width":9})",{"feature.edit does not read the command field width","width belongs in p."}},
        {R"({"op":"feature.edit","id":"Box","type":"cylinder"})",{"type of a feature is fixed"}},
        {R"({"op":"feature.edit","id":"Box","mode":1})",{"mode is read by feature.add only."}},
        {R"({"op":"assembly.add","name":"Three","feature":"Box","tx":10})",{"assembly.add does not read the command field tx","p:{tx,ty,tz,rx,ry,rz}"}},
        {R"({"op":"assembly.edit","id":"Two","position":[1,2,3]})",{"assembly.edit does not read the command field position","An instance is placed with p"}},
        {R"({"op":"assembly.add","name":"Three","feature":"Box","material":"Steel"})",{"command field material"}},
        {R"({"op":"plane.set","name":"Up","oz":10})",{"plane.set does not read the command field oz","p:{ox,oy,oz,rx,ry,rz}"}},
        {R"({"op":"sketch.set","name":"S","plane":"XZ","sketch":{"entities":[{"kind":"circle","name":"c","dof":[0,0,2]}]}})",{"sketch.set does not read the command field plane","sketch.plane"}},
        {R"({"op":"mate.edit","id":1,"offset":4})",{"mate.edit does not read the command field offset","reference_a, reference_b"}},
        {R"({"op":"param.set","name":"w","expr":4,"unit":"mm"})",{"param.set does not read the command field unit","name, expr, hud"}},
        {R"({"op":"material.set","name":"Steel","density":7.8,"color":[1,0,0]})",{"material.set does not read the command field color","appearance"}}}){
        V list=V::makeArr();list.arr.push_back(json(item.command));refused(session,list.dump(),item.fragments);
    }
    // Restating the stored type is harmless, and earlier checks keep their wording.
    apply(session,R"([{"op":"feature.edit","id":"Box","type":"native_solid","p":{"width":4}}])");
    const auto reply=session.call("doc_apply",request(session,R"([{"op":"param.set","name":"w","value":4}])"));
    check(reply.find("isError")->b&&reply.find("structuredContent")->find("field")->str=="expr",reply.dump());
}

// A document saved by an earlier version keeps an unused key: it opens and
// evaluates to the same body, and ordinary edits of it are not disturbed.
void storedKeys(){
    AgentSession clean;apply(clean,R"([{"op":"feature.add","type":"native_solid","name":"Box","native":{"op":"box"},"p":{"width":2,"depth":3,"height":4}}])");
    V root=json(documentToJson(clean.document,true,false));bool changed=false;
    for(auto& entry:root.obj)if(entry.first=="features")for(auto& feature:entry.second.arr){
        V p=*feature.find("p"),native=*feature.find("native");p.set("x",V::makeStr("5"));native.set("centre",json("[1,2,3]"));feature.set("p",p);feature.set("native",native);changed=true;}
    check(changed,"Fixture feature found");
    AgentSession session;std::string error;check(documentFromJson(root.dump(),session.document,&error),error);session.document.recompute();
    check(session.document.lastResults.size()==1&&session.document.lastResults[0].ok&&std::abs(volume(session)-24)<1e-9&&bounds(session).dump()==bounds(clean).dump(),"A stored unused key still evaluates to the same body");
    check(session.document.find(1)->p.at("x")=="5"&&session.document.find(1)->nativeSpec.find("centre"),"The stored keys are kept");
    apply(session,R"([{"op":"feature.edit","id":"Box","p":{"width":4}}])");
    apply(session,R"([{"op":"feature.edit","id":"Box","p":{"x":"5","width":6},"native":{"op":"box","centre":[1,2,3]}}])"); // carried over unchanged
    check(std::abs(volume(session)-72)<1e-6,"Edits of the stored feature still apply");
    refused(session,R"([{"op":"feature.edit","id":"Box","p":{"x":9}}])",{"does not read p.x","p_remove clears"});
    apply(session,R"([{"op":"feature.edit","id":"Box","p_remove":["x"],"native":{"op":"box"}}])");
    check(!session.document.find(1)->p.count("x")&&!session.document.find(1)->nativeSpec.find("centre")&&std::abs(volume(session)-72)<1e-6,"The keys can be cleared");
}

// A program is a saved recipe: it still installs, with the finding reported
// once, and later value changes recompile it without repeating the finding.
void programs(){
    AgentSession session;auto commit=[&](const V& preview){V args=V::makeObj();args.set("candidate_id",*preview.find("candidate_id"));args.set("expected_revision",V::makeNum((double)session.revision));
        const auto reply=session.call("doc_apply",args);check(!reply.find("isError")->b,reply.dump());return *reply.find("structuredContent");};
    V args=json(R"JSON({"action":"prepare","mode":"install","namespace":"post","values":{"height":8},"program":{"format":"ark.parametric-program.v1","name":"Post","parameters":{"height":{"default":10,"min":1,"max":50}},
        "body":[{"emit":{"op":"plane.set","name":"up","oz":3}},{"emit":{"op":"feature.add","type":"native_solid","name":"Body","native":{"op":"cylinder"},"p":{"radius":2,"height":"{height}","tz":4}}}]}})JSON");
    args.set("expected_revision",V::makeNum((double)session.revision));
    auto prepared=session.call("parametric_program",args);check(!prepared.find("isError")->b,prepared.dump());
    auto preview=*prepared.find("structuredContent");const auto* findings=preview.find("candidate_result")->find("unused_parameters");
    check(findings&&findings->arr.size()==2&&has(findings->arr[0].find("finding")->str,"plane.set does not read the command field oz")&&has(findings->arr[1].find("finding")->str,"cylinder does not read p.tz")&&findings->arr[1].find("command_index")->num==1,"New program source reports its unused key: "+prepared.dump());
    check(commit(preview).find("unused_parameters"),"The committed receipt keeps the finding");
    check(std::abs(volume(session)-8*4*3.14159265358979323846)<1e-6,"The program body is published");
    args=json(R"({"action":"prepare","mode":"configure","namespace":"post","values":{"height":20}})");args.set("expected_revision",V::makeNum((double)session.revision));
    prepared=session.call("parametric_program",args);check(!prepared.find("isError")->b,prepared.dump());preview=*prepared.find("structuredContent");
    check(!preview.find("candidate_result")->find("unused_parameters"),"Recompiling the installed source stays silent");
    commit(preview);check(std::abs(volume(session)-20*4*3.14159265358979323846)<1e-6,"The installed program still configures");
}

std::string read(const std::filesystem::path& path){std::ifstream file(path,std::ios::binary);std::ostringstream text;text<<file.rdbuf();return text.str();}
// The published feature definition, checked as if it were authored now.
std::string finding(const V& row){
    Feature feature;const auto* type=row.find("type");if(!type||type->t!=V::Str||!featureTypeFromName(type->str,feature.type))return "unknown feature type";
    if(const auto* p=row.find("p"))for(const auto& [key,value]:p->obj)feature.p[key]=value.t==V::Str?value.str:value.dump();
    feature.nativeSpec=row.find("native")?*row.find("native"):V::makeObj();return unusedFeatureFields(feature,row,nullptr);
}
void walk(const V& value,const std::string& source,size_t& count){
    if(value.t==V::Obj){
        const auto field=unusedCommandFields(value,nullptr);check(field.empty(),source+": "+field);
        if(const auto* op=value.find("op");op&&op->t==V::Str&&op->str=="feature.add"){++count;const auto found=finding(value);check(found.empty(),source+": "+found);}
        for(const auto& entry:value.obj)walk(entry.second,source,count);
    }else if(value.t==V::Arr)for(const auto& entry:value.arr)walk(entry,source,count);
}
void examples(const std::filesystem::path& directory){
    size_t documents=0,recipes=0,authored=0,stored=0;
    for(const auto& entry:std::filesystem::recursive_directory_iterator(directory)){
        const auto extension=entry.path().extension().string(),name=entry.path().filename().string();
        if(extension==".ark"){
            V root;std::string error;if(!loadDocumentContainer(entry.path().string().c_str(),root,&error))check(arkjson::parse(read(entry.path()),root),name+": "+error);
            const auto* features=root.find("features");check(features&&features->t==V::Arr,name+" holds features");++documents;
            for(const auto& feature:features->arr){++stored;const auto found=finding(feature);check(found.empty(),name+": "+found);}
        }else if(extension==".arkops"||extension==".json"){
            const auto text=read(entry.path());V whole;const size_t before=authored;
            if(arkjson::parse(text,whole))walk(whole,name,authored);
            else{std::istringstream lines(text);std::string line;while(std::getline(lines,line)){V step;if(arkjson::parse(line,step))walk(step,name,authored);}}
            recipes+=authored!=before;
        }
    }
    check(documents>=20&&recipes>=15&&authored>=100&&stored>=100,"Published examples were read: "+std::to_string(documents)+" documents, "+std::to_string(recipes)+" recipes");
    std::cout<<"  "<<documents<<" documents with "<<stored<<" features, "<<recipes<<" recipes with "<<authored<<" feature.add commands\n";
}
}

int main(int argc,char** argv){
    if(argc!=2){std::cerr<<"usage: <examples>\n";return 2;}
    int failures=0;
    auto run=[&](const char* name,const auto& body){try{body();std::cout<<"ok   "<<name<<std::endl;}catch(const std::exception& e){++failures;std::cout<<"FAIL "<<name<<": "<<e.what()<<std::endl;}};
    run("reported cases",reportedCases);run("placement alternatives",placementWorks);run("other operations",otherOperations);
    run("edits",edits);run("command fields",commandFields);run("stored keys",storedKeys);run("programs",programs);run("examples",[&]{examples(argv[1]);});
    return failures?1:0;
}
