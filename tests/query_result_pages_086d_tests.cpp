#include "ark/agent.hpp"
#include "ark/assistant.hpp"
#include "ark/assistant_connectors.hpp"
#include "ark/exact_jobs_046b.hpp"
#include "ark/native_backend.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
using namespace ark;
using V=arkjson::Value;
void check(bool ok,const std::string& message){if(!ok)throw std::runtime_error(message);}
const V& field(const V& data,const char* key){
    auto* value=data.find(key);check(value!=nullptr,std::string("Missing ")+key+" in "+data.dump().substr(0,350));return *value;
}
V json(const std::string& text){V out;check(arkjson::parse(text,out),"Bad fixture JSON");return out;}
V read(AgentSession& s,const char* tool,const V& args){
    auto result=s.call(tool,args);check(!field(result,"isError").b,result.dump().substr(0,450));return field(result,"structuredContent");
}
V rejected(AgentSession& s,const char* tool,const V& args,const char* code){
    auto result=s.call(tool,args);const auto& data=field(result,"structuredContent");
    check(field(result,"isError").b&&field(data,"error_code").str==code,data.dump().substr(0,450));return data;
}
void apply(AgentSession& s,V commands){
    V args=V::makeObj();args.set("commands",std::move(commands));args.set("expected_revision",V::makeNum((double)s.revision));args.set("detail",V::makeStr("changes"));read(s,"doc_apply",args);
}
V page(const std::string& handle,const V& paths=V{},int limit=8192){
    V p=V::makeObj(),q=V::makeObj();p.set("handle",V::makeStr(handle));p.set("max_bytes",V::makeNum(limit));
    if(!paths.isNull())p.set("paths",paths);
    q.set("page",std::move(p));return q;
}
void repeatedParts(AgentSession& s,int count){
    s.suppressFailureCapture();s.suppressIterationHistory();
    V commands=json(R"([{"op":"feature.add","type":"box","name":"Plate","p":{"dx":5,"dy":4,"dz":3}}])");
    for(int i=1;i<=count;++i){
        V item=json(R"({"op":"assembly.add","feature":"Plate","p":{}})");
        item.set("name",V::makeStr("Part "+std::to_string(i)));
        commands.arr.push_back(std::move(item));
        if(commands.arr.size()==120){apply(s,std::move(commands));commands=V::makeArr();}
    }
    if(!commands.arr.empty())apply(s,std::move(commands));
}
void readLargeAssembly(){
    AgentSession owner;repeatedParts(owner,1024);
    const V direct=read(owner,"assembly_info",V::makeObj());
    const std::string original=direct.dump();
    check(original.size()>100*1024,"Assembly fixture must exceed 100 KiB");
    auto snapshot=captureExactSession046B(owner.document,owner.revision,owner.queryResultPages);
    auto batch=read(*snapshot,"query_batch",json(R"({"queries":[{"id":"big","tool":"assembly_info","args":{},"max_bytes":256},{"tool":"object_context","args":{"ids":{"$ref":"big.features[0:1].id"}},"paths":["objects[].id"]},{"tool":"doc_info","args":{},"paths":["no_such_key"]}]})"));
    snapshot.reset(); // the exact-read worker no longer exists
    const auto& rows=field(batch,"results").arr;
    check(field(batch,"outline_count").num==1&&field(batch,"error_count").num==1&&!field(rows[0],"isError").b&&!field(rows[1],"isError").b&&field(rows[2],"isError").b,"Mixed batch counts or full-value reference differ");
    const V& outline=field(rows[0],"structuredContent");
    check(field(outline,"delivery").str=="outline"&&!field(outline,"complete").b&&field(outline,"bytes").num==original.size(),"Outline reported a complete or different result");
    check(outline.dump().size()<6144&&field(outline,"result_keys").obj.size()<=24,"Discovery expanded with the document");
    auto selected=read(owner,"query_batch",field(outline,"select_query"));
    check(field(selected,"complete").b&&field(selected,"values").t==V::Obj,"Observed selectors must be executable");
    V next=field(outline,"next_query");std::string collected;
    for(;;){
        const auto result=read(owner,"query_batch",next);
        check(field(result,"offset").num==collected.size()&&field(result,"json_fragment").str.size()<=8192,"Page overlaps or exceeds the requested payload");
        collected+=field(result,"json_fragment").str;
        if(field(result,"complete").b)break;
        next=field(result,"next_query");
    }
    check(collected==original,"Paged result differs from the original full assembly bytes");
    std::cout<<"Assembly: "<<original.size()<<" source bytes, "<<outline.dump().size()<<" outline bytes, complete reconstruction\n";
    const auto handle=field(outline,"handle").str;
    auto wideRef=read(owner,"query_batch",json(R"({"queries":[{"id":"big","tool":"assembly_info","args":{},"max_bytes":256},{"tool":"object_context","args":{"ids":{"$ref":"big"}}}]})"));
    check(field(field(field(wideRef,"results").arr[1],"structuredContent"),"error_code").str=="QUERY_BATCH_REF_UNRESOLVED","An unprojected full-result reference exceeded the 64 KiB reference limit");
    AgentSession other;other.revision=owner.revision;
    rejected(other,"query_batch",page(handle),"QUERY_RESULT_UNAVAILABLE");
    auto autoPage=read(owner,"query_batch",json(R"({"queries":[{"tool":"assembly_info","args":{}}]})"));
    check(field(autoPage,"outline_count").num==1&&field(autoPage,"error_count").num==0,"A broad uncapped read flooded the batch");
    auto audited=read(owner,"query_batch",json(R"({"actor":{"kind":"agent","id":"synthetic"},"queries":[{"tool":"assembly_info","args":{},"max_bytes":256}]})"));
    auto log=read(owner,"activity_info",V::makeObj());
    const auto& audit=field(log,"entries").arr.back();
    check(!field(audit,"is_error").b&&field(audit,"outline_count").num==1&&field(audit,"outcome").str=="partial_delivery","Activity misclassified a retained read");
    auto continuation=field(field(field(audited,"results").arr[0],"structuredContent"),"select_query");
    continuation.set("actor",json(R"({"kind":"agent","id":"synthetic"})"));read(owner,"query_batch",continuation);
    auto ledgerAfter=read(owner,"activity_info",V::makeObj());
    check(field(log,"total_matching").num==field(ledgerAfter,"total_matching").num&&field(log,"pending_feedback").num==field(ledgerAfter,"pending_feedback").num,"A data page created another action to rate");
    apply(owner,json(R"([{"op":"param.set","name":"changed","expr":"1"}])"));
    rejected(owner,"query_batch",page(handle),"QUERY_RESULT_STALE");
    V reset=V::makeObj();reset.set("expected_revision",V::makeNum((double)owner.revision));read(owner,"doc_new",reset);
    rejected(owner,"query_batch",page(handle),"QUERY_RESULT_UNAVAILABLE");
}
void immutableUtf8AndEviction(){
    AgentSession s;QueryResultPages::Pins pins;
    V data=V::makeObj();std::string original;
    for(int i=0;i<500;++i)original+="\xc3\xa7\xe6\x97\xa5\xf0\x9f\xa4\x96";
    data.set("text",V::makeStr(original));data.set("other",V::makeNum(3));
    auto h=s.queryResultPages->retain("synthetic",s.revision,data.dump(),pins);
    check(s.queryResultPages->retain("synthetic",s.revision,data.dump(),pins)==h,"An identical retained read received a different handle");
    auto mixed=rejected(s,"query_batch",page(h,json(R"(["other","texx"])"),256),"QUERY_BATCH_PATH_MISSING");
    check(field(field(mixed,"resolved_paths"),"other").num==3&&mixed.find("select_query")&&mixed.find("read_query"),"Retained selection error lost valid values or recovery");
    V next=page(h,json(R"(["text"])"),257);std::string joined;bool splitTested=false;
    for(;;){
        auto r=read(s,"query_batch",next);const auto& fragment=field(r,"json_fragment").str;
        check(!fragment.empty()&&fragment.size()<=257&&(static_cast<unsigned char>(fragment.front())&0xc0)!=0x80,"Broken UTF-8 page or empty continuation");
        joined+=fragment;
        if(!splitTested){auto bad=page(h,json(R"(["text"])"),257);V p=field(bad,"page");p.set("offset",V::makeNum(10));bad.set("page",p);rejected(s,"query_batch",bad,"INVALID_ARGUMENT");splitTested=true;}
        if(field(r,"complete").b)break;
        next=field(r,"next_query");
        check(!field(next,"page").find("paths"),"A requested slice would be projected from scratch on each continuation");
    }
    check(field(json(joined),"text").str==original,"Unicode, escaping or selected JSON changed across pages");
    for(int i=1;i<128;++i)check(!s.queryResultPages->retain("t",0,std::to_string(i),pins).empty(),"Early eviction in one batch");
    check(s.queryResultPages->retain("t",0,"{}",pins).empty(),"A still-issued handle was evicted");
    pins.clear();check(!s.queryResultPages->retain("t",0,"{}",pins).empty(),"Pool failed to admit a later batch");
    rejected(s,"query_batch",page(h),"QUERY_RESULT_UNAVAILABLE");
}
void selectionRecovery(){
    AgentSession s;s.suppressFailureCapture();s.suppressIterationHistory();
    apply(s,json(R"([{"op":"feature.add","type":"box","name":"A","p":{"dx":3,"dy":4,"dz":5}},{"op":"feature.add","type":"box","name":"B","p":{"dx":3,"dy":4,"dz":5}},{"op":"feature.add","type":"box","name":"C","p":{"dx":3,"dy":4,"dz":5}}])"));
    auto result=read(s,"object_context",json(R"({"ids":[3,1,2],"limit":1})"));std::vector<int> seen;
    for(;;){
        const auto& objects=field(result,"objects").arr;check(objects.size()==1,"Explicit object page lost its limit");
        seen.push_back((int)field(objects[0],"id").num);
        if(!field(result,"has_more").b)break;
        result=read(s,"object_context",field(result,"next_args"));
    }
    check(seen==std::vector<int>({1,2,3}),"Object selection omitted or repeated IDs");
    rejected(s,"object_context",json(R"({"ids":[1,2],"limit":1,"selection_offset":1,"expected_revision":0})"),"REVISION_CONFLICT");
    auto invalid=read(s,"query_batch",json(R"({"queries":[{"tool":"collision_inspect","args":{"a":1,"b":2,"mode":"mesh"},"paths":["status","overlap_volume_mm3"]}]})"));
    const auto& err=field(field(invalid,"results").arr[0],"structuredContent");
    check(field(err,"error_code").str=="QUERY_BATCH_PATH_MISSING"&&field(err,"resolved_paths").find("status"),"Missing projection lost valid measurements or became successful");
    check(field(field(err,"missing_paths").arr[0],"available_paths").arr.front().str=="common_volume_mm3","Wrong collision field was not recovered from its actual parent");
    auto corrected=read(s,"query_batch",field(err,"select_query"));
    check(field(corrected,"values").find("common_volume_mm3")->isNull(),"A mesh result acquired an invented intersection volume");
    auto bom=rejected(s,"bom_inspect",json(R"({"ids":[999999]})"),"BOM_SELECTION_NOT_COUNTED");
    const V& recovery=field(bom,"recovery");auto choices=read(s,field(recovery,"tool").str.c_str(),field(recovery,"args"));
    check(field(choices,"error_count").num==0&&field(field(field(choices,"results").arr[0],"structuredContent"),"items[].feature").arr.size()==3,"BOM recovery did not list counted physical definitions");
    auto bomOutline=read(s,"query_batch",json(R"({"queries":[{"tool":"bom_inspect","args":{},"max_bytes":256}]})"));
    check(field(bomOutline,"outline_count").num==1,"Expected a BOM outline");
    auto review=json(R"({"scope":"detailed","fastening_review":"Synthetic test"})");
    review.set("expected_revision",V::makeNum((double)s.revision));
    check(s.call("bom_review",review).dump().find("BOM inspection is incomplete")!=std::string::npos,"Showing a BOM outline or an ID index incorrectly authorized review");
    auto delivered=read(s,"query_batch",json(R"({"queries":[{"tool":"bom_inspect","args":{"limit":8},"fields":["items","authoring_sha256"]}]})"));
    check(field(delivered,"outline_count").num==0&&s.call("bom_review",review).dump().find("BOM inspection is incomplete")==std::string::npos,"Actually delivered BOM items were not observed");
#ifdef ARK_QUERY_PAGES_NATIVE_TESTS
    auto ref=rejected(s,"reference_inspect",json(R"({"id":1,"reference":"missing-086d"})"),"REFERENCE_MISSING");
    const auto& discovery=field(ref,"recovery");auto refs=read(s,field(discovery,"tool").str.c_str(),field(discovery,"args"));
    check(field(refs,"error_count").num==0,"Semantic reference recovery did not execute");
    auto requests=[](){return field(nativeKernelInfo(),"total_worker_requests").num;};
    auto first=requests();auto before=requests();const auto counterCost=before-first;
    auto measured=read(s,"query_batch",json(R"({"queries":[{"tool":"collision_inspect","args":{"a":1,"b":2,"mode":"exact"},"max_bytes":256}]})"));
    const auto& collision=field(field(measured,"results").arr[0],"structuredContent");
    check(field(measured,"outline_count").num==1&&field(measured,"error_count").num==0,"Exact collision did not produce retained evidence: "+collision.dump().substr(0,350));
    auto after=requests();
    check(after-before>counterCost,"Native fixture did not execute a collision read");
    const auto selection=page(field(collision,"handle").str,json(R"(["common_volume_mm3"])"));
    for(int repeat=0;repeat<3;++repeat){
        const auto evidence=read(s,"query_batch",selection);
        check(field(field(evidence,"values"),"common_volume_mm3").num>0,"Retained native intersection volume lost");
    }
    check(requests()-after==counterCost,"Reading retained collision evidence dispatched native work again");
    std::cout<<"Three retained collision selections: zero additional native worker requests\n";
#endif
}
void assistantWire(){
    AgentSession s;repeatedParts(s,160);
    AssistantConfig config=assistantProviderPreset("openai");
    config.model="offline-query-pages";config.authMode=AssistantAuthMode::ChatGptPlan;config.resultHandleBytes=512;
    int rounds=0,reads=0,pages=0;
    auto action=[](const char* id,const V& args){
        V response=json(R"({"status":"completed","output":[]})");
        V list=V::makeArr(),item=V::makeObj();item.set("type",V::makeStr("function_call"));
        item.set("call_id",V::makeStr(id));item.set("name",V::makeStr("query_batch"));item.set("arguments",V::makeStr(args.dump()));
        list.arr.push_back(std::move(item));response.set("output",std::move(list));return response;
    };
    auto execute=[&](const std::string& tool,const V& args){
        check(tool=="query_batch","A different tool was invoked");
        if(args.find("queries"))++reads;else if(args.find("page"))++pages;
        return s.call(tool,args);
    };
    auto transport=[&](const AssistantConfig&,const V& request,const std::atomic_bool*){
        ++rounds;
        if(rounds==1)return action("fixture_read",json(R"({"queries":[{"tool":"assembly_info","args":{},"max_bytes":256}]})"));
        const auto& input=field(request,"input").arr;
        auto it=std::find_if(input.rbegin(),input.rend(),[](const V& item){return item.find("type")&&item.find("type")->asStr()=="function_call_output";});
        check(it!=input.rend(),"Provider request omitted the tool result");
        auto receipt=json(field(*it,"output").str);const auto& data=field(receipt,"structuredContent");
        check(!field(receipt,"isError").b&&!data.find("ark_result_handle"),"The optional turn-level handle hid the batch result");
        if(rounds==2){
            check(field(data,"outline_count").num==1&&field(data,"error_count").num==0,"Wire batch misreported discovery as a failed read");
            auto& outline=field(field(data,"results").arr[0],"structuredContent");
            return action("fixture_select",field(outline,"select_query"));
        }
        check(rounds==3&&field(data,"delivery").str=="selection"&&field(data,"complete").b&&data.find("values"),"Wire selection was incomplete");
        return json(R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Read."}]}]})");
    };
    auto completed=runAssistant(config,V::makeStr("Inspect the synthetic assembly"),AgentSession::tools(),execute,{},nullptr,transport);
    check(completed.text=="Read."&&reads==1&&pages==1,"Provider loop repeated the originating inspection");
}
const V& namedTool(const V& tools,const std::string& name){
    for(const auto& tool:tools.arr)if(field(tool,"name").str==name)return tool;
    throw std::runtime_error("Missing tool "+name);
}
const V& commandItems(const V& tool,const char* schema){
    return field(field(field(field(tool,schema),"properties"),"commands"),"items");
}
void leanSwitch090B(bool on){
#ifdef _WIN32
    _putenv_s("ARK_LEAN_COMMAND_SCHEMA",on?"":"0");
#else
    if(on)unsetenv("ARK_LEAN_COMMAND_SCHEMA");else setenv("ARK_LEAN_COMMAND_SCHEMA","0",1);
#endif
}
void sharedCommandHelp(){
    // 086D semantics: the provider keeps the canonical doc_apply reference. 090B
    // adds lean wire schemas, so these checks run with them switched off.
    leanSwitch090B(false);
    auto canonical=AgentSession::tools();auto compact=canonical;
    const auto full=commandItems(namedTool(canonical,"doc_apply"),"inputSchema").dump();
    check(commandItems(namedTool(canonical,"doc_preview"),"inputSchema").dump()==full,"Canonical preview and apply commands differ");
    compactSharedCommandHelp(compact,"inputSchema");
    const auto& preview=commandItems(namedTool(compact,"doc_preview"),"inputSchema");
    check(commandItems(namedTool(compact,"doc_apply"),"inputSchema").dump()==full&&full.size()>preview.dump().size()+6000,"Shared schema documentation was not reduced");
    std::cout<<"Command item: "<<full.size()<<" canonical bytes, "<<preview.dump().size()<<" with shared preview help\n";
    auto wire=assistantFunctionTools(canonical);
    check(commandItems(namedTool(wire,"doc_preview"),"parameters").dump()==preview.dump(),"Provider and compact MCP advertise different constraints");
    check(commandItems(namedTool(wire,"doc_apply"),"parameters").dump()==full,"Provider removed the canonical reference");
    // 090B: with lean schemas on, the provider and the MCP list advertise the same lean commands.
    leanSwitch090B(true);
    {auto leanMcp=canonical;compactSharedCommandHelp(leanMcp,"inputSchema");leanCommandSchemas090B(leanMcp,"inputSchema");const auto leanWire=assistantFunctionTools(canonical);
     for(const char* name:{"doc_apply","doc_preview"})check(commandItems(namedTool(leanWire,name),"parameters").dump()==commandItems(namedTool(leanMcp,name),"inputSchema").dump(),std::string("Provider and MCP lean schemas differ for ")+name);
     check(commandItems(namedTool(leanWire,"doc_apply"),"parameters").dump().size()<full.size(),"Lean doc_apply is smaller than the canonical reference");
     auto twice=leanMcp;leanCommandSchemas090B(twice,"inputSchema");check(twice.dump()==leanMcp.dump(),"Lean schemas are idempotent");}
    leanSwitch090B(false);
    const auto once=compact.dump();compactSharedCommandHelp(compact,"inputSchema");check(compact.dump()==once,"Compaction is not idempotent");
    V only=V::makeArr();only.arr.push_back(namedTool(canonical,"doc_preview"));auto before=only.dump();
    compactSharedCommandHelp(only,"inputSchema");check(only.dump()==before,"Preview lost its standalone help");
    V companion=namedTool(canonical,"doc_apply");companion.set("ark_deferred",V::makeBool(true));only.arr.push_back(companion);before=only.dump();
    compactSharedCommandHelp(only,"inputSchema");check(only.dump()==before,"A deferred companion removed visible guidance");
    only.arr.back().set("inputSchema",json(R"({"type":"object","properties":{}})"));only.arr.back().set("ark_deferred",V::makeBool(false));before=only.dump();
    compactSharedCommandHelp(only,"inputSchema");check(only.dump()==before,"Nonmatching contracts were deduplicated");
    auto tool=json(R"({"name":"doc_apply","inputSchema":{"type":"object","properties":{"commands":{"type":"array","items":{"type":"object","properties":{"description":{"type":"string","minLength":6},"examples":{"type":"object","const":{"description":"literal","examples":2}}},"required":["description","examples"],"additionalProperties":false}}}}})");
    auto items=commandItems(tool,"inputSchema");items.set("description",V::makeStr(std::string(500,'x')));
    auto schema=field(tool,"inputSchema"),props=field(schema,"properties"),commands=field(props,"commands");
    commands.set("items",items);props.set("commands",commands);schema.set("properties",props);tool.set("inputSchema",schema);
    V pair=V::makeArr();pair.arr.push_back(tool);tool.set("name",V::makeStr("doc_preview"));pair.arr.push_back(tool);
    compactSharedCommandHelp(pair,"inputSchema");auto preserved=commandItems(pair.arr.back(),"inputSchema");
    for(const char* key:{"properties","required","additionalProperties"})check(field(preserved,key).dump()==field(items,key).dump(),"Removal of help altered payload properties or constraints");
    leanSwitch090B(true);
}
}
int main(){
    try{readLargeAssembly();immutableUtf8AndEviction();selectionRecovery();assistantWire();sharedCommandHelp();std::cout<<"086D retained pages, selection recovery and command help passed\n";return 0;}
    catch(const std::exception& e){std::cerr<<"086D verification failed: "<<e.what()<<"\n";return 1;}
}
