// 083D context epochs (A.04/D.02): append-only provider requests between
// projection epochs, the host-built task ledger and their evidence counters.
// Offline transports only. These are local request-shape measurements on
// synthetic histories: no provider, prompt cache or model behaviour is exercised.
#include "ark/assistant.hpp"
#include "ark/assistant_connectors.hpp"
#include "ark/agent.hpp"
#include "ark/project_memory_tools.hpp"
#include "../src/assistant_context.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

using V=arkjson::Value;
namespace ctx=ark::assistant_context;
static int checks=0;
static void check(bool ok,const std::string& why){++checks;if(!ok)throw std::runtime_error(why);}
static V json(const std::string& text){V value;if(!arkjson::parse(text,value))throw std::runtime_error("bad test JSON: "+text.substr(0,120));return value;}
static V str(const std::string& value){return V::makeStr(value);}
static std::string field(const V& value,const char* key){const auto* item=value.find(key);return item&&item->t==V::Str?item->str:std::string();}
static void setEnv(const char* name,const std::string& value){
#ifdef _WIN32
    _putenv_s(name,value.c_str());
#else
    if(value.empty())unsetenv(name);else setenv(name,value.c_str(),1);
#endif
}
static int processId(){
#ifdef _WIN32
    return _getpid();
#else
    return (int)getpid();
#endif
}
// Deterministic incompressible-looking text of an exact size.
static std::string filler(std::size_t bytes,unsigned seed){std::string out;out.reserve(bytes);unsigned x=seed*2654435761u+12345u;while(out.size()<bytes){x^=x<<13;x^=x>>17;x^=x<<5;out+=(char)('a'+x%26);}return out;}
static V ok(V data){V out=V::makeObj();out.set("isError",V::makeBool(false));out.set("structuredContent",std::move(data));return out;}
static void exchange(V& history,const std::string& id,const std::string& tool,const V& args,const V& receipt){
    V call=V::makeObj();call.set("type",str("function_call"));call.set("call_id",str(id));call.set("name",str(tool));call.set("arguments",str(args.dump()));history.arr.push_back(call);
    V output=V::makeObj();output.set("type",str("function_call_output"));output.set("call_id",str(id));output.set("output",str(receipt.dump()));history.arr.push_back(output);
}
static V guidePayload(){
    V data=json(R"({"product":"ARK","version":"0.9.84","iteration_code":"083D","topic":"solids","detail":"guide","document_state_included":false,"rules":["Author solids from a sketch profile with native extrude."],"example_doc_apply":{"expected_revision":0,"commands":[{"op":"feature.add","type":"box","name":"Example"}]}})");
    data.set("command_reference",str("SOLIDS_CONTRACT_083D "+filler(3000,7)));return data;
}
// Base nodes k1..kN with large facts, plus small cumulative nodes, so each later
// read covers (contains) every earlier one without being an identical repeat.
static V graphReceipt(int nodes,std::size_t factBytes,int extra=0){
    V graph=json(R"({"schema":"ark.context-graph.v1","scope":"project:083d","source_sha256":"sha-083d","edges":[{"from":"k1","to":"k2","kind":"uses"}],"history":[]})");V list=V::makeArr();
    auto add=[&](const std::string& key,std::size_t bytes,unsigned seed){V node=V::makeObj();node.set("key",str(key));node.set("fingerprint",str("fp-"+key));V facts=V::makeObj();facts.set("notes",str(filler(bytes,seed)));node.set("facts",facts);list.arr.push_back(node);};
    for(int k=1;k<=nodes;++k)add("k"+std::to_string(k),factBytes,k);
    for(int k=1;k<=extra;++k)add("x"+std::to_string(k),96,100+k);
    graph.set("nodes",list);return ok(graph);
}
using Planned=std::array<std::string,3>; // call id, tool, JSON arguments
static V respond(ark::AssistantProtocol protocol,const std::vector<Planned>& calls,const std::string& commentary={}){
    if(protocol==ark::AssistantProtocol::Responses){
        V out=json(R"({"status":"completed","output":[{"type":"reasoning","id":"rs_083d","summary":[],"encrypted_content":"opaque-083d"}]})");V output=*out.find("output");
        if(!commentary.empty()){V message=V::makeObj(),content=V::makeArr(),part=V::makeObj();message.set("type",str("message"));message.set("role",str("assistant"));part.set("type",str("output_text"));part.set("text",str(commentary));content.arr.push_back(part);message.set("content",content);output.arr.push_back(message);}
        for(const auto& [id,name,args]:calls){V call=V::makeObj();call.set("type",str("function_call"));call.set("call_id",str(id));call.set("name",str(name));call.set("arguments",str(args));output.arr.push_back(call);}
        out.set("output",output);return out;
    }
    if(protocol==ark::AssistantProtocol::ChatCompletions){
        V message=V::makeObj(),toolCalls=V::makeArr();message.set("role",str("assistant"));message.set("content",commentary.empty()?V{}:str(commentary));
        for(const auto& [id,name,args]:calls){V call=V::makeObj(),fn=V::makeObj();call.set("id",str(id));call.set("type",str("function"));fn.set("name",str(name));fn.set("arguments",str(args));call.set("function",fn);toolCalls.arr.push_back(call);}
        if(!toolCalls.arr.empty())message.set("tool_calls",toolCalls);
        V choice=V::makeObj(),choices=V::makeArr(),out=V::makeObj();choice.set("finish_reason",str(calls.empty()?"stop":"tool_calls"));choice.set("message",message);choices.arr.push_back(choice);out.set("choices",choices);return out;
    }
    V content=V::makeArr(),out=V::makeObj();
    if(!commentary.empty()){V block=V::makeObj();block.set("type",str("text"));block.set("text",str(commentary));content.arr.push_back(block);}
    for(const auto& [id,name,args]:calls){V use=V::makeObj();use.set("type",str("tool_use"));use.set("id",str(id));use.set("name",str(name));use.set("input",json(args));content.arr.push_back(use);}
    out.set("type",str("message"));out.set("role",str("assistant"));out.set("stop_reason",str(calls.empty()?"end_turn":"tool_use"));out.set("content",content);return out;
}
// The task ledger text anywhere in a provider request (Responses, Chat or Messages shape).
static std::string ledgerText(const V& value){
    if(value.t==V::Str)return value.str.rfind(ctx::historicalEvidencePrefix,0)==0&&value.str.find("ark.task-ledger.v1")!=std::string::npos?value.str:std::string();
    if(value.t==V::Arr)for(const auto& item:value.arr){auto found=ledgerText(item);if(!found.empty())return found;}
    if(value.t==V::Obj)for(const auto& entry:value.obj){auto found=ledgerText(entry.second);if(!found.empty())return found;}
    return {};
}
static V parseLedger(const std::string& text){return json(text.substr(std::strlen(ctx::historicalEvidencePrefix)));}
// The tool result for one call id in any provider shape.
static std::string outputFor(const V& value,const std::string& id){
    if(value.t==V::Obj){
        if(field(value,"type")=="function_call_output"&&field(value,"call_id")==id)return field(value,"output");
        if(field(value,"role")=="tool"&&field(value,"tool_call_id")==id)return field(value,"content");
        if(field(value,"type")=="tool_result"&&field(value,"tool_use_id")==id){const auto* content=value.find("content");return content?(content->t==V::Str?content->str:content->dump()):std::string();}
        for(const auto& entry:value.obj){auto found=outputFor(entry.second,id);if(!found.empty())return found;}
    }else if(value.t==V::Arr)for(const auto& item:value.arr){auto found=outputFor(item,id);if(!found.empty())return found;}
    return {};
}
static std::size_t countHistorical(const V& wire){std::size_t n=0;for(const auto& item:wire.arr){const auto* content=item.find("content");if(content&&content->t==V::Str&&content->str.rfind(ctx::historicalEvidencePrefix,0)==0)++n;}return n;}

// ---------------------------------------------------------------- Studio defaults
static void studioDefaultChecks(){
    auto apply=[](const std::string& provider,std::map<std::string,std::string> env){
        auto config=ark::assistantProviderPreset(provider);
        ark::applyAssistantProjectionDefaults(config,[&](const char* name)->const char*{const auto found=env.find(name);return found==env.end()?nullptr:found->second.c_str();});
        return std::make_pair(config.projectionStepBytes,config.projectionResetEpochs);
    };
    check(ark::AssistantConfig{}.projectionStepBytes==0&&ark::AssistantConfig{}.projectionResetEpochs==0,"core defaults stay off so external hosts opt in");
    check(ark::assistantProactiveProjectionBytes(ark::assistantProviderPreset("openai"))==512*1024&&ark::assistantProactiveProjectionBytes(ark::assistantProviderPreset("ollama"))==96*1024,"proactive projection thresholds are unchanged");
    check(apply("openai",{})==std::make_pair(std::size_t(128*1024),3u)&&apply("claude",{})==std::make_pair(std::size_t(128*1024),3u),"Studio default step is a quarter of the 512 KiB cloud threshold, ledger every third epoch");
    check(apply("ollama",{})==std::make_pair(std::size_t(24*1024),3u),"Studio default step is a quarter of the 96 KiB Ollama threshold");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","0"},{"ARK_PROJECTION_RESET_EPOCHS","0"}})==std::make_pair(std::size_t(0),0u),"an explicit 0 disables stable projection and the ledger");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","65536"},{"ARK_PROJECTION_RESET_EPOCHS","7"}})==std::make_pair(std::size_t(65536),7u),"explicit values are used");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","100"},{"ARK_PROJECTION_RESET_EPOCHS","5000"}})==std::make_pair(std::size_t(16*1024),1024u),"explicit values keep their bounds");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","99999999999"}}).first==4*1024*1024,"step upper bound is 4 MiB");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","abc"},{"ARK_PROJECTION_RESET_EPOCHS","-1"}})==std::make_pair(std::size_t(128*1024),3u),"unparsable values keep the Studio default");
}

// ---------------------------------------------------------------- ledger unit checks (d)
struct LedgerFixture {V history;std::vector<std::string> writes,nonTool;std::string guideId,teamId;};
static LedgerFixture ledgerFixture(int laterReads){
    LedgerFixture f;const auto tools=ark::AgentSession::tools();
    const V memory=ok(json(R"({"entries":[{"key":"decision:wheelbase","title":"Wheelbase decision","content":"Keep 240 mm."}]})"));
    f.history=ark::projectMemoryAssistantInput(str("Build the mower concept; wheelbase 240 mm. Preserve all existing work."),tools,[&](const std::string&,const V&){return memory;});
    check(f.history.arr.size()==3&&ark::isProjectMemoryAssistantPair(f.history.arr[1],f.history.arr[2]),"fixture starts with a genuine host memory pair");
    f.guideId="guide-solids";exchange(f.history,f.guideId,"agent_onboard",json(R"({"topic":"solids","detail":"guide"})"),ok(guidePayload()));
    f.teamId="team-progress";exchange(f.history,f.teamId,"team_context",json(R"({"detail":"progress"})"),ok(json(R"({"response_scope":"team_progress","changed":true,"evidence_version":4,"document_revision":7,"roles":[{"id":"designer","task_state":"in_progress"}],"next_action":{"action":"author_next_editable_checkpoint","instruction":"Continue the deck."}})")));
    int revision=7;
    auto write=[&](const std::string& id,const std::string& name){++revision;V data=V::makeObj();data.set("revision",V::makeNum(revision));V ids=V::makeArr();ids.arr.push_back(V::makeNum(100+revision));data.set("created_ids",ids);data.set("geometry_recomputed",V::makeBool(true));
        exchange(f.history,id,"doc_apply",json(R"({"expected_revision":)"+std::to_string(revision-1)+R"(,"commands":[{"op":"feature.add","type":"box","name":")"+name+R"("}]})"),ok(data));f.writes.push_back(id);};
    auto failure=[&](const std::string& code){V data=V::makeObj();data.set("error",str("Feature rejected: "+filler(1500,3)));data.set("error_code",str(code));data.set("document_unchanged",V::makeBool(true));data.set("recovery",json(R"({"tool":"sketch_inspect","args":{"name":"Profile"},"hint":")"+filler(700,4)+R"("})"));V out=V::makeObj();out.set("isError",V::makeBool(true));out.set("structuredContent",data);return out;};
    auto read=[&](const std::string& id,int object,std::size_t bytes,const std::string& activity={}){V data=V::makeObj();data.set("revision",V::makeNum(revision));V objects=V::makeArr(),entry=V::makeObj();entry.set("id",V::makeNum(object));entry.set("notes",str(filler(bytes,object)));objects.arr.push_back(entry);data.set("objects",objects);
        if(!activity.empty()){data.set("activity_id",str(activity));data.set("activity_project_id",str("p-083d"));data.set("feedback_required",V::makeBool(true));}
        exchange(f.history,id,"object_context",json(R"({"ids":[)"+std::to_string(object)+R"(],"limit":1})"),ok(data));};
    write("w-deck","Deck");read("r-rated",1,3000,"act-rated");read("r-unrated",2,3000,"act-unrated");
    exchange(f.history,"f-keep","doc_apply",json(R"({"expected_revision":8,"commands":[{"op":"feature.add","type":"cylinder","name":"BrokenAxle"}]})"),failure("FEATURE_INVALID"));
    const V retryArgs=json(R"({"expected_revision":8,"commands":[{"op":"feature.add","type":"box","name":"Wheel arch"}]})");
    exchange(f.history,"f-retry","doc_apply",retryArgs,failure("REVISION_CONFLICT"));
    f.history.arr.push_back(json(R"({"role":"user","content":"Steer: keep the deck flat and the wheelbase at 240 mm."})"));f.nonTool.push_back(f.history.arr.back().dump());
    {++revision;V data=V::makeObj();data.set("revision",V::makeNum(revision));data.set("created_ids",json("[120,121]"));V args=retryArgs;args.set("expected_revision",V::makeNum(revision-1));exchange(f.history,"s-retry","doc_apply",args,ok(data));f.writes.push_back("s-retry");}
    f.history.arr.push_back(json(R"({"type":"message","role":"assistant","content":[{"type":"output_text","text":"Deck and arch placed; rating the inspections next."}]})"));f.nonTool.push_back(f.history.arr.back().dump());
    exchange(f.history,"rate-1","tool_feedback",json(R"({"ratings":[{"activity_id":"act-rated","utility":4,"difficulty":2,"action":"Inspected object 1."}]})"),ok(json(R"({"rated_ids":["act-rated"]})")));
    write("w-motor","Motor mount");
    for(int i=0;i<laterReads;++i)read("bulk-"+std::to_string(i),10+i,20000);
    exchange(f.history,"latest-revision","doc_info",json(R"({"detail":"revision"})"),ok(json(R"({"revision":11,"response_scope":"revision_status"})")));
    return f;
}
static void ledgerUnitChecks(){
    auto f=ledgerFixture(30);const auto original=f.history.dump();
    ctx::ProjectionLedger ledger;ledger.build=true;std::size_t from=0;
    const auto wire=ctx::project(f.history,8*1024*1024,256*1024,&from,&ledger);
    check(ledger.built&&ledger.emitted&&from>0&&from<f.history.arr.size(),"ledger mode rolls up the exchanges older than the recency window");
    check(f.history.dump()==original,"ledger projection never changes host history");
    check(countHistorical(wire)==1,"one host-built message replaces every per-call excerpt older than the window");
    check(wire.dump()==ctx::project(f.history,8*1024*1024,256*1024,nullptr,&ledger).dump(),"the ledger is deterministic for one history");
    const auto text=ledgerText(wire);check(!text.empty()&&text==field(ledger.message,"content")&&field(ledger.message,"role")=="user","ledger is user-role historical data with the shared evidence prefix");
    const auto record=parseLedger(text);
    check(field(record,"schema")=="ark.task-ledger.v1"&&record.find("historical_ledger")->b,"ledger schema is ark.task-ledger.v1");
    std::size_t expected=0,writes=0;
    for(std::size_t i=3;i<from;++i)if(field(f.history.arr[i],"type")=="function_call"){++expected;if(field(f.history.arr[i],"name")=="doc_apply")++writes;}
    const auto& covers=*record.find("covers");
    check(covers.find("call_count")->num==(double)expected&&field(covers,"first_call_id")==f.guideId&&covers.find("calls_by_tool")->find("doc_apply")->num==(double)writes,"coverage names first/last call, count and counts by tool");
    check(ledger.covered.size()==expected&&!ledger.covered.count(field(f.history.arr[1],"call_id")),"covered calls exclude the host memory pair");
    // Committed writes, in order, with reported revision and created ids.
    std::vector<std::string> listed;for(const auto& row:record.find("committed_writes")->arr){listed.push_back(field(row,"call_id"));check(row.find("revision")&&row.find("created_ids")&&row.find("names"),"each committed write lists revision, created ids and names");}
    check(listed==f.writes&&record.find("committed_writes_total")->num==3&&!record.find("committed_writes_omitted"),"every committed write is listed in order; failed writes are not committed");
    // Failures: superseded retry dropped, the unresolved one kept with recovery data.
    const auto& failures=record.find("unresolved_failures")->arr;
    check(failures.size()==1&&field(failures[0],"call_id")=="f-keep","a failure superseded by a later success of the same tool/arguments is not listed");
    const auto& evidence=*failures[0].find("receipt");
    check(evidence.find("recovery")&&field(*evidence.find("recovery")->find("args"),"name")=="Profile"&&field(evidence,"error_code")=="FEATURE_INVALID"&&evidence.find("error_truncated")&&field(evidence,"error").size()<=1024,"unresolved failure keeps recovery data and bounded error text with an explicit truncation flag");
    // Feedback context for every unrated required activity; rated ones are released.
    std::set<std::string> unrated;for(const auto& row:record.find("unrated_feedback")->arr)unrated.insert(field(row,"activity_id"));
    check(unrated==std::set<std::string>{"act-unrated"},"ledger keeps feedback context for each unrated activity only");
    const auto& guides=record.find("retained_static_guides")->arr;
    check(guides.size()==1&&guides[0].find("receipt")->dump()==guidePayload().dump()&&field(guides[0],"call_id")==f.guideId,"the complete latest static guide survives the roll-up");
    check(record.find("retained_team_progress")&&field(*record.find("retained_team_progress")->find("next_action"),"action")=="author_next_editable_checkpoint","latest team progress survives the roll-up");
    const auto& order=record.find("interleaved_messages")->arr;
    check(order.size()==2&&field(order[0],"role")=="user"&&field(order[0],"after_call_id")=="f-retry"&&field(order[1],"role")=="assistant"&&field(order[1],"after_call_id")=="s-retry","interleaved messages record their order relative to covered calls");
    // User/assistant messages and memory rows verbatim, in order; tail verbatim.
    std::vector<std::string> kept;for(std::size_t i=0;i<wire.arr.size();++i){const auto role=field(wire.arr[i],"role");if((role=="user"||role=="assistant")&&ledgerText(wire.arr[i]).empty())kept.push_back(wire.arr[i].dump());}
    check(kept.size()>=3&&kept[0]==f.history.arr[0].dump()&&kept[1]==f.nonTool[0]&&kept[2]==f.nonTool[1],"user and assistant text stay verbatim and in order");
    check(wire.arr[1].dump()==f.history.arr[0].dump()&&wire.arr[2].dump()==f.history.arr[1].dump()&&wire.arr[3].dump()==f.history.arr[2].dump(),"host memory rows stay a genuine verbatim tool exchange");
    const auto tail=f.history.arr.size()-from;bool verbatim=true;for(std::size_t i=0;i<tail;++i)verbatim=verbatim&&wire.arr[wire.arr.size()-tail+i].dump()==f.history.arr[from+i].dump();
    check(verbatim,"the recency window stays verbatim after a roll-up");
    // Frozen: later epochs re-emit the same ledger byte-for-byte and excerpt only newer calls.
    auto grown=f.history;for(int i=0;i<16;++i){V data=V::makeObj();data.set("revision",V::makeNum(11));data.set("notes",str(filler(20000,500+i)));exchange(grown,"after-"+std::to_string(i),"object_context",json(R"({"ids":[)"+std::to_string(500+i)+"]}"),ok(data));}
    ctx::ProjectionLedger frozen;frozen.frozen=ledger.message;frozen.frozenCalls=ledger.covered;std::size_t laterFrom=0;
    const auto later=ctx::project(grown,8*1024*1024,256*1024,&laterFrom,&frozen);
    std::size_t same=0,excerpts=0;bool coveredExcerpt=false;
    for(const auto& item:later.arr){if(item.dump()==ledger.message.dump())++same;const auto* content=item.find("content");
        if(content&&content->t==V::Str&&content->str.rfind(ctx::historicalEvidencePrefix,0)==0&&ledgerText(item).empty()){++excerpts;V excerpt=json(content->str.substr(std::strlen(ctx::historicalEvidencePrefix)));if(ledger.covered.count(field(excerpt,"call_id")))coveredExcerpt=true;}}
    check(frozen.emitted&&!frozen.built&&same==1&&excerpts>0&&!coveredExcerpt&&laterFrom>from,"a frozen ledger stays byte-identical and newer exchanges get per-call excerpts");
    ctx::ProjectionLedger again;again.build=true;ctx::project(grown,8*1024*1024,256*1024,nullptr,&again);
    check(again.built&&parseLedger(field(again.message,"content")).find("covers")->find("call_count")->num>(double)expected,"the next roll-up covers the newer exchanges too");
    // No ledger argument: per-call projection is unchanged.
    check(ctx::project(f.history,8*1024*1024,256*1024).dump()==ctx::project(f.history,8*1024*1024,256*1024,nullptr,nullptr).dump()&&countHistorical(ctx::project(f.history,8*1024*1024,256*1024))>10,"without a ledger every old call keeps its own excerpt");
    std::cout<<"CONTEXT_EPOCHS_083D_LEDGER_UNIT {\"covered_calls\":"<<expected<<",\"ledger_bytes\":"<<text.size()<<"}\n";
}

// ---------------------------------------------------------------- projected bytes (e)
static void ledgerBytesChecks(){
    V history=json(R"([{"role":"user","content":"Detail every bracket of the frame; preserve the existing design."}])");int revision=3;std::size_t calls=0;
    for(int i=0;i<1000;++i){
        if(i%100==50)history.arr.push_back(json(R"({"role":"user","content":"Steer: keep the frame symmetric."})"));
        if(i%2==0){++revision;V data=V::makeObj();data.set("revision",V::makeNum(revision));V ids=V::makeArr();ids.arr.push_back(V::makeNum(1000+i));data.set("created_ids",ids);
            exchange(history,"w"+std::to_string(i),"doc_apply",json(R"({"expected_revision":)"+std::to_string(revision-1)+R"(,"commands":[{"op":"feature.add","type":"box","name":"Bracket )"+std::to_string(i)+R"("}]})"),ok(data));}
        else{V data=V::makeObj();data.set("revision",V::makeNum(revision));data.set("notes",str(filler(2000,i)));exchange(history,"r"+std::to_string(i),"object_context",json(R"({"ids":[)"+std::to_string(i)+"]}"),ok(data));}
        ++calls;
    }
    const auto original=history.dump();
    const auto perCall=ctx::project(history,8*1024*1024,256*1024).dump().size();
    ctx::ProjectionLedger ledger;ledger.build=true;const auto rolledWire=ctx::project(history,8*1024*1024,256*1024,nullptr,&ledger);const auto rolled=rolledWire.dump().size();
    const auto record=parseLedger(field(ledger.message,"content"));
    check(ledger.built&&rolled<perCall&&history.dump()==original,"on a several-hundred-call history the ledger projection is smaller than per-call excerpts");
    check(record.find("committed_writes")->arr.size()==ctx::ledgerWriteLimit&&record.find("committed_writes_omitted")->num==record.find("committed_writes_total")->num-(double)ctx::ledgerWriteLimit,"a bounded write list keeps the latest entries and reports the omitted count");
    const auto& kept=record.find("committed_writes")->arr;
    check(kept.back().find("revision")->num>kept.front().find("revision")->num&&kept.front().find("revision")->num>4,"the bounded list keeps the latest committed writes in order");
    std::cout<<"CONTEXT_EPOCHS_083D_BYTES {\"calls\":"<<calls<<",\"history_bytes\":"<<original.size()<<",\"projected_per_call_bytes\":"<<perCall<<",\"projected_ledger_bytes\":"<<rolled<<",\"ledger_message_bytes\":"<<field(ledger.message,"content").size()<<",\"covered_calls\":"<<ledger.covered.size()<<"}\n";
}

// ---------------------------------------------------------------- graph reads below the threshold (c)
static void graphBelowThresholdChecks(){
    const auto tools=ark::AgentSession::tools();const V first=graphReceipt(2,6000),covering=graphReceipt(3,6000);
    for(const std::size_t step:{std::size_t(128*1024),std::size_t(0)}){
        auto config=ark::assistantProviderPreset("openai");config.model="offline-083d-graph";config.projectionStepBytes=step;config.projectionResetEpochs=3;
        int graphs=0,requests=0;std::vector<std::string> breaks;std::vector<V> inputs;
        const auto run=ark::runAssistant(config,str("Inspect the linkage neighbourhood."),tools,[&](const std::string& name,const V&){return name=="context_graph"?(graphs++==0?first:covering):ok(json(R"({"revision":4,"response_scope":"revision_status"})"));},
            [&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Usage)breaks.push_back(event.performance.lastPrefixBreak);},nullptr,
            [&](const ark::AssistantConfig&,const V& request,const std::atomic_bool*){inputs.push_back(*request.find("input"));
                switch(++requests){case 1:return respond(ark::AssistantProtocol::Responses,{{"graph-a","context_graph",R"({"scope":"project","node_keys":["k1","k2"]})"}});
                    case 2:return respond(ark::AssistantProtocol::Responses,{{"graph-b","context_graph",R"({"scope":"project","node_keys":["k1","k2","k3"]})"}});
                    case 3:return respond(ark::AssistantProtocol::Responses,{{"revision","doc_info",R"({"detail":"revision"})"}});
                    default:return respond(ark::AssistantProtocol::Responses,{},"Done.");}});
        check(run.text=="Done."&&breaks.size()==4&&run.conversation.dump().size()<512*1024,"graph fixture stays below the projection threshold");
        const bool deduplicated=inputs[2].dump().find("ARK graph read deduplicated")!=std::string::npos;
        if(step){
            check(std::all_of(breaks.begin(),breaks.end(),[](const std::string& b){return b.empty();})&&!deduplicated,"with stable projection a covering graph read no longer rewrites an earlier item");
            check(!outputFor(inputs[2],"graph-a").empty()&&outputFor(inputs[2],"graph-a")==outputFor(run.conversation,"graph-a")&&outputFor(inputs[3],"graph-a")==outputFor(run.conversation,"graph-a"),"below the threshold the earlier graph receipt stays verbatim in later requests");
        }else check(deduplicated&&!breaks[2].empty()&&breaks[2].rfind("history item",0)==0,"step 0 keeps the per-round graph deduplication that rewrites an earlier item");
        std::cout<<"CONTEXT_EPOCHS_083D_GRAPH {\"step\":"<<step<<",\"prefix_break_round3\":\""<<breaks[2]<<"\",\"request3_input_bytes\":"<<inputs[2].dump().size()<<"}\n";
    }
}

// ---------------------------------------------------------------- synthetic long runs (a, b, d)
// An independent copy of the 082D per-round selection (graph deduplication if
// smaller, then the proactive projection if smaller), for the step-0 comparison.
static V legacy082DInput(const ark::AssistantConfig& config,const V& history){
    auto adapted=[&](const V& wire){V canonical=V::makeObj();canonical.set("model",str(config.model));canonical.set("instructions",str(""));canonical.set("tools",V::makeArr());canonical.set("input",ctx::internReadReceipts(wire));return *ark::assistantAdaptRequest(config,canonical).find("input");};
    const auto proactive=ark::assistantProactiveProjectionBytes(config);
    V chosen=adapted(history),source=ctx::graphProject(history);
    if(source.dump().size()<history.dump().size()){V graph=adapted(source);if(graph.dump().size()<chosen.dump().size())chosen=std::move(graph);else source=history;}else source=history;
    if(history.dump().size()>proactive){V compact=adapted(ctx::project(source,config.maxConversationBytes,proactive/2));if(compact.dump().size()<chosen.dump().size())chosen=std::move(compact);}
    return chosen;
}
struct ScenarioRun {
    std::vector<std::size_t> requestHashes;std::vector<std::string> requests; // full requests only when kept
    std::vector<ark::AssistantPerformance> usage;std::vector<std::string> statuses;std::vector<V> ledgers;
    ark::AssistantResult result;std::size_t requestCount=0,firstLedgerRequest=0,laterLedgerRequests=0;
    unsigned probesRejected=0,probesAccepted=0,legacyCompared=0,legacyMatched=0,legacyIndependent=0,nonBoundaryBreaks=0,boundaries=0,ledgerPromptVerbatim=0,internedRequests=0;
    bool hostAppendOnly=true;std::vector<std::string> ledgerIssues;
};
static const char* scenarioPrompt="Detail the mower chassis: wheelbase 240 mm, keep every existing part and rate each inspection.";
static const char* steeringText="Steer: keep the deck flat and leave the motor mount where it is.";
static ScenarioRun runScenario(const std::string& provider,std::size_t step,unsigned reset,unsigned rounds,bool compareLegacy,bool keepRequests=false,const std::string& tracePath={}){
    ScenarioRun run;const auto tools=ark::AgentSession::tools();
    auto config=ark::assistantProviderPreset(provider);config.model="offline-083d";config.projectionStepBytes=step;config.projectionResetEpochs=reset;
    const auto protocol=config.protocol;const std::size_t bulk=ark::assistantProactiveProjectionBytes(config)/20;
    const bool steering=protocol!=ark::AssistantProtocol::Messages; // Messages merges a user turn into the preceding tool_result turn.
    unsigned revision=3,probeWrites=0,graphReads=0;std::set<std::string> retried,rated;std::map<std::string,std::string> activityCall;std::map<std::string,unsigned> callRound;
    auto execute=[&](const std::string& name,const V& args)->V{
        V data=V::makeObj();
        if(name=="agent_onboard")return ok(guidePayload());
        if(name=="doc_apply"){
            std::string label;if(const auto* commands=args.find("commands");commands&&commands->t==V::Arr&&!commands->arr.empty())label=field(commands->arr[0],"name");
            if(label.rfind("FAIL-keep",0)==0||(label.rfind("RETRY-",0)==0&&retried.insert(label).second)){
                data.set("error",str("Feature rejected: "+label+" has an open profile; document unchanged."));data.set("error_code",str("FEATURE_INVALID"));data.set("document_unchanged",V::makeBool(true));data.set("revision",V::makeNum(revision));
                data.set("recovery",json(R"({"tool":"sketch_inspect","args":{"name":"Profile"},"hint":")"+filler(700,9)+R"("})"));V out=V::makeObj();out.set("isError",V::makeBool(true));out.set("structuredContent",data);return out;}
            if(label.rfind("Probe-",0)==0)++probeWrites;
            ++revision;data.set("revision",V::makeNum(revision));V ids=V::makeArr();ids.arr.push_back(V::makeNum(1000+revision));data.set("created_ids",ids);data.set("geometry_recomputed",V::makeBool(true));return ok(data);
        }
        if(name=="doc_info"){data.set("revision",V::makeNum(revision));
            if(field(args,"detail")=="digest"){data.set("schema",str("ark.design-digest.v1"));data.set("fingerprints",str(filler(2048,revision)));}else data.set("response_scope",str("revision_status"));return ok(data);}
        if(name=="object_context"){const auto id=(unsigned)args.find("ids")->arr[0].num;data.set("revision",V::makeNum(revision));data.set("scope",str("selected_objects"));
            V objects=V::makeArr(),object=V::makeObj();object.set("id",V::makeNum(id));object.set("notes",str(filler(bulk,id+100)));objects.arr.push_back(object);data.set("objects",objects);
            if(id%10==5){data.set("activity_id",str("act-"+std::to_string(id)));data.set("activity_project_id",str("p-083d"));data.set("feedback_required",V::makeBool(true));}
            return ok(data);}
        if(name=="context_graph")return graphReceipt(3,bulk/4,(int)++graphReads);
        if(name=="tool_feedback"){V ids=V::makeArr();if(const auto* ratings=args.find("ratings"))for(const auto& rating:ratings->arr){ids.arr.push_back(str(field(rating,"activity_id")));rated.insert(field(rating,"activity_id"));}data.set("rated_ids",ids);return ok(data);}
        V out=V::makeObj();out.set("isError",V::makeBool(true));out.set("error",str("unexpected tool "+name));return out;
    };
    unsigned scripted=0,probeStage=0,probeSerial=0,probeWritesBefore=0;std::string lastLedger,probeArgs;bool steered=false;const V* host=nullptr;std::vector<std::string> seen;
    auto ratingsFor=[&](bool everything){V ratings=V::makeArr();for(const auto& [activity,call]:activityCall)if(!rated.count(activity)&&(everything||callRound[call]<30)){V row=V::makeObj();row.set("activity_id",str(activity));row.set("utility",V::makeNum(4));row.set("difficulty",V::makeNum(2));row.set("action",str("Inspected the selected object."));ratings.arr.push_back(row);}V args=V::makeObj();args.set("ratings",ratings);return ratings.arr.empty()?std::string():args.dump();};
    const std::string promptJson=str(scenarioPrompt).dump();
    auto transport=[&](const ark::AssistantConfig& cfg,const V& request,const std::atomic_bool*)->V{
        const auto dump=request.dump();++run.requestCount;run.requestHashes.push_back(std::hash<std::string>{}(dump));if(keepRequests)run.requests.push_back(dump);
        if(dump.find("ark.exact-read-reference.v1")!=std::string::npos)++run.internedRequests;
        if(compareLegacy&&host){++run.legacyCompared;if(ark::assistantRequest(cfg,*host,tools).dump()==dump)++run.legacyMatched;if(request.find("input")&&request.find("input")->dump()==legacy082DInput(cfg,*host).dump())++run.legacyIndependent;}
        const auto ledger=ledgerText(request);
        if(!ledger.empty()&&!lastLedger.empty())++run.laterLedgerRequests;
        if(!ledger.empty()&&ledger!=lastLedger){
            if(lastLedger.empty())run.firstLedgerRequest=run.requestCount;else --run.laterLedgerRequests;
            lastLedger=ledger;const auto record=parseLedger(ledger);run.ledgers.push_back(record);if(dump.find(promptJson)!=std::string::npos)++run.ledgerPromptVerbatim;
            // Unrated activities of covered calls must all be present; rated ones must not.
            std::set<std::string> listed;for(const auto& row:record.find("unrated_feedback")->arr)listed.insert(field(row,"activity_id"));
            const auto lastCall=field(*record.find("covers"),"last_call_id");const auto last=callRound.count(lastCall)?callRound[lastCall]:0;
            for(const auto& [activity,call]:activityCall)if(callRound[call]<last&&!rated.count(activity)&&!listed.count(activity))run.ledgerIssues.push_back("missing unrated "+activity);
            for(const auto& activity:listed)if(rated.count(activity))run.ledgerIssues.push_back("rated listed "+activity);
            if(probeStage==0)probeStage=1;
        }
        if(probeStage==1){probeStage=2;++probeSerial;probeWritesBefore=probeWrites;const auto n=std::to_string(probeSerial);callRound["p"+n+"-a"]=scripted;
            probeArgs=R"({"expected_revision":)"+std::to_string(revision)+R"(,"commands":[{"op":"feature.add","type":"box","name":"Probe-)"+n+R"("}]})";return respond(protocol,{{"p"+n+"-a","doc_apply",probeArgs}});}
        if(probeStage==2){const auto n=std::to_string(probeSerial);if(outputFor(request,"p"+n+"-a").find("Request history was compacted. Read current doc_info successfully before any write")!=std::string::npos&&probeWrites==probeWritesBefore)++run.probesRejected;
            probeStage=3;callRound["p"+n+"-b"]=callRound["p"+n+"-c"]=scripted;
            probeArgs=R"({"expected_revision":)"+std::to_string(revision)+R"(,"commands":[{"op":"feature.add","type":"box","name":"Probe-)"+n+R"("}]})";
            return respond(protocol,{{"p"+n+"-b","doc_info",R"({"detail":"revision"})"},{"p"+n+"-c","doc_apply",probeArgs}});}
        if(probeStage==3){const auto n=std::to_string(probeSerial);V receipt;if(arkjson::parse(outputFor(request,"p"+n+"-c"),receipt)&&receipt.find("isError")&&!receipt.find("isError")->b&&probeWrites==probeWritesBefore+1)++run.probesAccepted;probeStage=0;}
        const unsigned r=scripted++;
        if(r>=rounds)return respond(protocol,{},"Done.");
        const auto id=[&](const char* kind){const auto value="c"+std::to_string(r)+"-"+kind;callRound[value]=r;return value;};
        const std::string commentary=r%9==4?"Checking chassis detail "+std::to_string(r)+".":"";
        std::vector<Planned> calls;
        if(r==0)calls.push_back({id("guide"),"agent_onboard",R"({"topic":"solids","detail":"guide"})"});
        else if(r+1==rounds||r==30){const auto args=ratingsFor(r+1==rounds);if(!args.empty())calls.push_back({id("rate"),"tool_feedback",args});else calls.push_back({id("rev"),"doc_info",R"({"detail":"revision"})"});}
        else if(r%10==2||r==23){const std::string label=r==12?"FAIL-keep-12":r==22||r==23?"RETRY-22":"Part "+std::to_string(r);
            calls.push_back({id("rev"),"doc_info",R"({"detail":"revision"})"});calls.push_back({id("write"),"doc_apply",R"({"expected_revision":)"+std::to_string(revision)+R"(,"commands":[{"op":"feature.add","type":"box","name":")"+label+R"("}]})"});}
        else if(r%10==5){const auto call=id("fb");activityCall["act-"+std::to_string(r)]=call;calls.push_back({call,"object_context",R"({"ids":[)"+std::to_string(r)+R"(],"limit":1})"});}
        else if(r%10==7)calls.push_back({id("graph"),"context_graph",R"({"scope":"project","node_keys":["k1","k2","k3"]})"});
        else if(r%10==8||r%10==9)calls.push_back({id("digest"),"doc_info",R"({"detail":"digest"})"});
        else calls.push_back({id("read"),"object_context",R"({"ids":[)"+std::to_string(r)+R"(],"limit":1})"});
        return respond(protocol,calls,commentary);
    };
    auto inbox=[&]()->V{if(!steering||steered||scripted!=40)return V{};steered=true;V messages=V::makeArr();messages.arr.push_back(json(std::string(R"({"role":"user","content":")")+steeringText+"\"}"));return messages;};
    auto history=[&](const V& conversation){host=&conversation;
        for(std::size_t i=0;i<seen.size()&&i<conversation.arr.size();i+=std::max<std::size_t>(1,seen.size()/8))if(conversation.arr[i].dump()!=seen[i])run.hostAppendOnly=false;
        for(std::size_t i=seen.size();i<conversation.arr.size();++i)seen.push_back(conversation.arr[i].dump());};
    if(!tracePath.empty()){std::filesystem::remove(std::filesystem::path(tracePath));setEnv("ARK_ASSISTANT_TRACE",tracePath);}
    run.result=ark::runAssistant(config,str(scenarioPrompt),tools,execute,[&](const ark::AssistantEvent& event){
            if(event.kind==ark::AssistantEvent::Usage)run.usage.push_back(event.performance);
            if(event.kind==ark::AssistantEvent::Status)run.statuses.push_back(event.text);},nullptr,transport,inbox,history);
    if(!tracePath.empty())setEnv("ARK_ASSISTANT_TRACE","");
    if(run.result.conversation.arr.size()!=seen.size())run.hostAppendOnly=false;
    for(std::size_t i=0;i<run.result.conversation.arr.size()&&i<seen.size();++i)if(run.result.conversation.arr[i].dump()!=seen[i])run.hostAppendOnly=false;
    for(std::size_t k=0;k<run.usage.size();++k){const bool boundary=run.usage[k].projectionEpochs>(k?run.usage[k-1].projectionEpochs:0);if(boundary)++run.boundaries;else if(!run.usage[k].lastPrefixBreak.empty())++run.nonBoundaryBreaks;}
    return run;
}
static double reuseRatio(const ark::AssistantPerformance& p){return p.prefixComparedBytes?(double)p.prefixReuseBytes/(double)p.prefixComparedBytes:0;}
static void report(const std::string& label,const ScenarioRun& run){
    const auto& p=run.result.performance;std::size_t breaks=0;for(std::size_t k=1;k<run.usage.size();++k)if(!run.usage[k].lastPrefixBreak.empty())++breaks;
    std::cout<<"CONTEXT_EPOCHS_083D_RUN {\"label\":\""<<label<<"\",\"provider_requests\":"<<p.providerRequests<<",\"projected_requests\":"<<p.projectedRequests<<",\"epochs\":"<<p.projectionEpochs<<",\"ledger_resets\":"<<p.ledgerResets
        <<",\"rounds_with_prefix_break\":"<<breaks<<",\"non_boundary_prefix_breaks\":"<<run.nonBoundaryBreaks<<",\"prefix_reuse_ratio\":"<<reuseRatio(p)<<",\"total_request_bytes\":"<<p.requestBytes<<",\"max_request_bytes\":"<<p.maxRequestBytes<<",\"final_history_bytes\":"<<run.result.conversation.dump().size()<<"}\n";
}
static void verifyStable(const std::string& label,const ScenarioRun& run,unsigned rounds,bool ledgerExpected){
    const auto& p=run.result.performance;const auto provider=label.substr(0,label.find(':'));
    check(run.result.text.find("Done.")!=std::string::npos&&run.requestCount==run.result.rounds&&run.result.rounds>=rounds+1,label+": the run completes every scripted round; context hygiene never stops or shortens it");
    check(run.result.conversation.dump().size()>3*ark::assistantProactiveProjectionBytes(ark::assistantProviderPreset(provider)),label+": the synthetic history crosses the projection threshold several times over");
    check(p.projectionEpochs>=6&&run.boundaries==p.projectionEpochs,label+": several epochs are counted, one per boundary request");
    check(run.nonBoundaryBreaks==0,label+": every non-boundary request extends the previous one byte for byte (empty prefix_break)");
    check(run.internedRequests>run.requestCount/2,label+": exact-receipt interning is active across epochs and stays prefix-stable");
    check(run.hostAppendOnly,label+": host history stays append-only and byte-identical");
    const auto host=run.result.conversation.dump();
    check(host.find(ctx::historicalEvidencePrefix)==std::string::npos&&host.find("ark.task-ledger.v1")==std::string::npos,label+": projections and ledgers never enter host history");
    check(std::count(run.statuses.begin(),run.statuses.end(),std::string("Request history compacted for transport; original receipts retained. Inspect current doc_info before writing."))==1,label+": the first projection is announced once");
    const auto ledgerStatuses=(std::size_t)std::count_if(run.statuses.begin(),run.statuses.end(),[](const std::string& s){return s.find("task ledger")!=std::string::npos;});
    const auto metrics=ark::assistantContextMetrics(p);
    check(metrics.find("projection_epochs")->num==(double)p.projectionEpochs&&metrics.find("ledger_resets")->num==(double)p.ledgerResets,label+": request-context metrics report epochs and roll-ups");
    if(!ledgerExpected){check(p.ledgerResets==0&&run.ledgers.empty()&&ledgerStatuses==0,label+": option 0 never builds a ledger");return;}
    check(p.ledgerResets>=2&&run.ledgers.size()==p.ledgerResets&&ledgerStatuses==p.ledgerResets,label+": a roll-up happens at every third epoch with a Status event each");
    check(run.probesRejected==p.ledgerResets&&run.probesAccepted==p.ledgerResets,label+": after each roll-up a write is rejected until a fresh doc_info succeeds");
    check(run.ledgerIssues.empty(),label+": each ledger lists every unrated covered activity and no rated one"+(run.ledgerIssues.empty()?std::string():": "+run.ledgerIssues.front()));
    check(run.ledgerPromptVerbatim==run.ledgers.size(),label+": the user task travels verbatim in every ledger request");
    bool deduplicated=false,unratedListed=false;
    for(std::size_t i=0;i<run.ledgers.size();++i){const auto& record=run.ledgers[i];
        check(record.find("retained_static_guides")&&field(*record.find("retained_static_guides")->arr[0].find("receipt"),"command_reference")==field(guidePayload(),"command_reference"),label+": the complete static guide survives every roll-up");
        bool failureKept=false,retryKept=false;for(const auto& row:record.find("unresolved_failures")->arr){failureKept=failureKept||field(row,"call_id")=="c12-write";retryKept=retryKept||field(row,"call_id")=="c22-write";}
        check(failureKept&&!retryKept,label+": the unresolved failure stays listed; the superseded retry does not");
        const auto& writes=record.find("committed_writes")->arr;bool ordered=!writes.empty()&&field(writes[0],"call_id")=="c2-write";
        for(std::size_t w=1;w<writes.size();++w)ordered=ordered&&writes[w].find("revision")->num>writes[w-1].find("revision")->num;
        check(ordered&&(i==0||record.find("committed_writes_total")->num>=run.ledgers[i-1].find("committed_writes_total")->num),label+": committed writes are listed in order with their reported revisions");
        unratedListed=unratedListed||!record.find("unrated_feedback")->arr.empty();
        if(i>0)check(record.find("covers")->find("call_count")->num>run.ledgers[i-1].find("covers")->find("call_count")->num,label+": each roll-up covers more of the run");
        deduplicated=deduplicated||record.find("covers")->find("graph_reads_deduplicated");
    }
    check(deduplicated,label+": graph reads deduplicated at an epoch boundary are rolled into the ledger");
    check(unratedListed,label+": unrated feedback context of covered activities reaches the ledger for the feedback gate");
    check(run.firstLedgerRequest>0&&run.laterLedgerRequests==run.requestCount-run.firstLedgerRequest-(run.ledgers.size()-1),label+": once rolled up, every later request carries the latest ledger, unchanged between roll-ups");
}
static void longRunChecks(){
    const unsigned rounds=120;
    const auto trace=(std::filesystem::temp_directory_path()/("ark-083d-trace-"+std::to_string(processId())+".jsonl")).string();
    const auto stable=runScenario("openai",128*1024,3,rounds,false,false,trace);report("openai:stable",stable);verifyStable("openai:stable",stable,rounds,true);
    // (b) Step 0: the per-round projection, equal to assistantRequest and to an
    // independent copy of the 082D selection.
    const auto legacy=runScenario("openai",0,3,rounds,true);report("openai:step0",legacy);
    check(legacy.legacyCompared>=rounds&&legacy.legacyMatched==legacy.legacyCompared&&legacy.legacyIndependent==legacy.legacyCompared,"step 0 sends exactly the per-round 082D projection");
    check(legacy.result.performance.projectionEpochs==0&&legacy.result.performance.ledgerResets==0&&legacy.ledgers.empty(),"step 0 has no epochs and no ledger");
    check(legacy.nonBoundaryBreaks>rounds/4,"the per-round projection rewrites earlier items on many rounds (moving recency cut)");
    check(reuseRatio(stable.result.performance)>reuseRatio(legacy.result.performance),"stable epochs reuse more of each previous request than per-round projection on this synthetic run");
    // Trace rows attribute epochs and roll-ups.
    {std::ifstream file{std::filesystem::path(trace)};std::string line;unsigned rows=0,boundaries=0,breaks=0;double resets=0;bool ledgerRows=false;
        while(std::getline(file,line)){V row;if(!arkjson::parse(line,row)||!row.find("provider_round"))continue;++rows;
            check(row.find("projection_epoch")&&row.find("epoch_boundary")&&row.find("ledger_resets")&&row.find("ledger_in_request"),"provider trace rows carry epoch and ledger counters");
            if(row.find("epoch_boundary")->b)++boundaries;else if(rows>1&&!field(row,"prefix_break").empty())++breaks;resets=std::max(resets,row.find("ledger_resets")->num);ledgerRows=ledgerRows||row.find("ledger_in_request")->b;}
        file.close();std::filesystem::remove(std::filesystem::path(trace));
        check(rows==stable.requestCount&&boundaries==stable.result.performance.projectionEpochs&&breaks==0&&resets==(double)stable.result.performance.ledgerResets&&ledgerRows,"trace rows match the counted epochs, roll-ups and empty non-boundary prefix breaks");}
    for(const char* provider:{"claude","ollama"}){const auto run=runScenario(provider,provider==std::string("ollama")?24*1024:128*1024,3,rounds,false);report(std::string(provider)+":stable",run);verifyStable(std::string(provider)+":stable",run,rounds,true);}
    // (d) Determinism of whole runs, and option 0.
    const auto again=runScenario("ollama",24*1024,3,rounds,false,true),twice=runScenario("ollama",24*1024,3,rounds,false,true);
    check(again.requests==twice.requests&&!again.ledgers.empty(),"identical runs send byte-identical requests, ledgers included");
    const auto off=runScenario("ollama",24*1024,0,rounds,false);report("ollama:reset0",off);verifyStable("ollama:reset0",off,rounds,false);
}
int main(){
    try{
        studioDefaultChecks();
        ledgerUnitChecks();
        ledgerBytesChecks();
        graphBelowThresholdChecks();
        longRunChecks();
        std::cout<<"CONTEXT_EPOCHS_083D checks="<<checks<<" passed\n";return 0;
    }catch(const std::exception& error){std::cerr<<"FAILED after "<<checks<<" checks: "<<error.what()<<"\n";return 1;}
}

