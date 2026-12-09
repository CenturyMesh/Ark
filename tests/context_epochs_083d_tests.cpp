// 083D context epochs (A.04/D.02): append-only provider requests between
// projection epochs, the host-built task ledger and their evidence counters.
// Offline transports only. These are local request-shape measurements on
// synthetic histories: no provider, prompt cache or model behaviour is exercised.
#include "ark/assistant.hpp"
#include "ark/assistant_connectors.hpp"
#include "ark/agent.hpp"
#include "ark/project_memory_tools.hpp"
#include "../src/assistant_context.hpp"
#include "../src/assistant_vision.hpp"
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
    check(apply("openai",{})==std::make_pair(std::size_t(256*1024),3u)&&apply("claude",{})==std::make_pair(std::size_t(256*1024),3u),"Studio default step is half the 512 KiB cloud threshold, ledger every third epoch");
    check(apply("ollama",{})==std::make_pair(std::size_t(48*1024),3u),"Studio default step is half the 96 KiB Ollama threshold");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","0"},{"ARK_PROJECTION_RESET_EPOCHS","0"}})==std::make_pair(std::size_t(0),0u),"an explicit 0 disables stable projection and the ledger");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","65536"},{"ARK_PROJECTION_RESET_EPOCHS","7"}})==std::make_pair(std::size_t(65536),7u),"explicit values are used");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","100"},{"ARK_PROJECTION_RESET_EPOCHS","5000"}})==std::make_pair(std::size_t(16*1024),1024u),"explicit values keep their bounds");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","99999999999"}}).first==4*1024*1024,"step upper bound is 4 MiB");
    check(apply("openai",{{"ARK_PROJECTION_STEP_BYTES","abc"},{"ARK_PROJECTION_RESET_EPOCHS","-1"}})==std::make_pair(std::size_t(256*1024),3u),"unparsable values keep the Studio default");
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
// ---------------------------------------------------------------- 090B context cycle
// Offline request shapes of the context cycle: three warm prompts, a compaction
// at prompts 4 and 5, the internal clear at prompt 6. Byte-identical prefixes
// are measured on the requests ARK builds; no provider cache is exercised.
static V cycleTools(){return json(R"([{"name":"doc_info","description":"Read document state","inputSchema":{"type":"object","properties":{"detail":{"type":"string"}}},"annotations":{"readOnlyHint":true}},{"name":"doc_apply","description":"Apply commands","inputSchema":{"type":"object","properties":{"expected_revision":{"type":"number"},"commands":{"type":"array"}}},"annotations":{"readOnlyHint":false}},{"name":"object_context","description":"Inspect objects","inputSchema":{"type":"object","properties":{"ids":{"type":"array"},"limit":{"type":"number"}}},"annotations":{"readOnlyHint":true}},{"name":"agent_onboard","description":"Load a guide","inputSchema":{"type":"object","properties":{"topic":{"type":"string"},"detail":{"type":"string"}}},"annotations":{"readOnlyHint":true}},{"name":"snapshot","description":"Visual inspection","inputSchema":{"type":"object","properties":{"expected_revision":{"type":"number"}}},"annotations":{"readOnlyHint":true}},{"name":"bom_inspect","description":"Inspect the BOM","inputSchema":{"type":"object","properties":{}},"annotations":{"readOnlyHint":true}},{"name":"bom_review","description":"Review the BOM","inputSchema":{"type":"object","properties":{}},"annotations":{"readOnlyHint":false}}])");}
static const char* cyclePack=R"({"topics":[{"topic":"overview","rules":["Offline 090B guide: inspect before writing."]},{"topic":"solids","rules":["Offline 090B solids guide."]}]})";
static const char* guideMarker="ARK_PREBAKED_GUIDE_V1";
static std::string cyclePrompt(unsigned p){return "Prompt "+std::to_string(p)+": detail rib "+std::to_string(p)+" and keep every committed feature.";}
// respond() plus per-response reasoning that later requests may replay.
static V cycleRespond(ark::AssistantProtocol protocol,const std::vector<Planned>& calls,const std::string& text,const std::string& tag){
    V out=respond(protocol,calls,text);
    if(protocol==ark::AssistantProtocol::Responses){V output=*out.find("output");output.arr[0].set("id",str("rs_090b_"+tag));output.arr[0].set("encrypted_content",str("opaque-090b-"+tag));out.set("output",output);}
    else if(protocol==ark::AssistantProtocol::ChatCompletions){V choices=*out.find("choices");V choice=choices.arr[0];V message=*choice.find("message");message.set("reasoning_content",str("rc-090b-"+tag));choice.set("message",message);choices.arr[0]=choice;out.set("choices",choices);}
    else{V content=*out.find("content");V thinking=V::makeObj();thinking.set("type",str("thinking"));thinking.set("thinking",str("thinking-090b-"+tag));thinking.set("signature",str("sig-090b-"+tag));content.arr.insert(content.arr.begin(),thinking);out.set("content",content);}
    return out;
}
static const V& cycleWire(const V& request){const auto* wire=request.find("input");if(!wire)wire=request.find("messages");if(!wire||wire->t!=V::Arr)throw std::runtime_error("request without a history array");return *wire;}
static std::string cycleStatic(const V& request){std::string out;for(const char* key:{"model","instructions","system","tools"})if(const auto* item=request.find(key))out+=item->dump();return out;}
// later repeats earlier's instructions, system, tools and history items byte for byte.
static bool cycleExtends(const V& earlier,const V& later){
    if(cycleStatic(earlier)!=cycleStatic(later))return false;const auto& a=cycleWire(earlier);const auto& b=cycleWire(later);if(b.arr.size()<a.arr.size())return false;
    for(std::size_t i=0;i<a.arr.size();++i)if(a.arr[i].dump()!=b.arr[i].dump())return false;return true;}
// Every text of a wire: string contents and text blocks, in order.
static std::vector<std::string> wireTexts(const V& wire){std::vector<std::string> out;for(const auto& item:wire.arr){const auto* content=item.find("content");if(!content)continue;if(content->t==V::Str)out.push_back(content->str);else if(content->t==V::Arr)for(const auto& part:content->arr){const auto* text=part.find("text");if(text&&text->t==V::Str)out.push_back(text->str);}}return out;}
// The guide pack is the first history item: input[0] (Responses), the message
// after the instructions (Chat) or the system block after them (Messages).
static bool guideFirst(const V& request,ark::AssistantProtocol protocol){
    if(protocol==ark::AssistantProtocol::Messages){const auto* system=request.find("system");return system&&system->arr.size()>=2&&field(system->arr[1],"text").rfind(guideMarker,0)==0;}
    const auto& wire=cycleWire(request);const std::size_t at=protocol==ark::AssistantProtocol::ChatCompletions?1:0;return wire.arr.size()>at&&field(wire.arr[at],"content").rfind(guideMarker,0)==0;}
struct CycleScript {
    std::string provider="openai",model="offline-090b";unsigned prompts=6;bool note=true,cycle=true,deferTools=false,snapshots=false;std::size_t maxConversationBytes=0;
    std::function<std::size_t(unsigned)> readBytes=[](unsigned){return std::size_t(30000);};
    std::function<V()> completionCheck; // when set, every round replies and the host gate decides
    std::function<void(unsigned,V&,ark::AssistantConfig&)> beforePrompt; // host changes before prompt p's run
};
static std::size_t pixelItems(const V& items){std::size_t n=0;for(const auto& item:items.arr)if(ark::assistant_vision::containsImage(item))++n;return n;}
struct CycleRuns {std::vector<std::vector<V>> requests;std::vector<ark::AssistantPerformance> perRun;std::vector<std::vector<std::string>> statuses;std::vector<V> summaries;std::vector<std::size_t> hostPixels;V conversation=V::makeArr();};
// One conversation of scripted prompts with Studio's defaults and a carried state.
// A prompt reads doc_info and a large object, writes once and replies.
static CycleRuns runCycle(const CycleScript& script){
    CycleRuns out;auto config=ark::assistantProviderPreset(script.provider);config.model=script.model;
    std::map<std::string,std::string> env;if(!script.cycle)env["ARK_CONTEXT_CYCLE"]="0";
    ark::applyAssistantProjectionDefaults(config,[&](const char* name)->const char*{const auto found=env.find(name);return found==env.end()?nullptr:found->second.c_str();});
    check(config.contextCycle==script.cycle,"ARK_CONTEXT_CYCLE selects the context cycle");
    config.onboardingPack=cyclePack;config.deferSpecialistTools=script.deferTools;if(script.maxConversationBytes)config.maxConversationBytes=script.maxConversationBytes;
    auto state=ark::makeAssistantProjectionState();config.projectionState=state;
    const auto protocol=config.protocol;const auto tools=cycleTools();unsigned revision=3,captures=0;
    const std::string png="iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4z8AAAAMBAQDJ/pLvAAAAAElFTkSuQmCC";
    for(unsigned p=1;p<=script.prompts;++p){
        V input=out.conversation;if(script.beforePrompt)script.beforePrompt(p,input,config);
        V user=V::makeObj();user.set("role",str("user"));user.set("content",str(cyclePrompt(p)));input.arr.push_back(user);
        if(script.note)ark::assistantNoteUserPrompt(*state);
        unsigned round=0;std::vector<V> requests;std::vector<std::string> statuses;
        auto transport=[&](const ark::AssistantConfig&,const V& request,const std::atomic_bool*)->V{requests.push_back(request);
            const auto tag="r"+std::to_string(p)+"-"+std::to_string(round);const auto id="c"+tag;const unsigned r=round++;const auto reply="Prompt "+std::to_string(p)+" done.";
            if(script.snapshots)return r==0?cycleRespond(protocol,{{id+"-snap","snapshot",R"({"expected_revision":7})"}},"",tag):cycleRespond(protocol,{},reply,tag);
            if(script.completionCheck||r>1)return cycleRespond(protocol,{},reply,tag);
            if(r==0)return cycleRespond(protocol,{{id+"-rev","doc_info",R"({"detail":"revision"})"},{id+"-read","object_context",R"({"ids":[)"+std::to_string(100+p)+R"(],"limit":1})"}},"",tag);
            return cycleRespond(protocol,{{id+"-write","doc_apply",R"({"expected_revision":)"+std::to_string(revision)+R"(,"commands":[{"op":"feature.add","type":"box","name":"Rib )"+std::to_string(p)+R"("}]})"}},"",tag);};
        auto execute=[&](const std::string& name,const V& args)->V{V data=V::makeObj();
            if(name=="doc_apply"){++revision;data.set("revision",V::makeNum(revision));V ids=V::makeArr();ids.arr.push_back(V::makeNum(1000+revision));data.set("created_ids",ids);return ok(data);}
            if(name=="object_context"){const auto object=(unsigned)args.find("ids")->arr[0].num;data.set("revision",V::makeNum(revision));V objects=V::makeArr(),entry=V::makeObj();entry.set("id",V::makeNum(object));entry.set("notes",str(filler(script.readBytes(p),object)));objects.arr.push_back(entry);data.set("objects",objects);return ok(data);}
            if(name=="snapshot"){V receipt=json(R"({"isError":false,"structuredContent":{"visual_evidence":{"revision":7,"current_revision":7,"view":"front"}},"content":[{"type":"image","mimeType":"image/png"}]})");
                V content=*receipt.find("content");content.arr[0].set("data",str(png));receipt.set("content",content);
                V structured=*receipt.find("structuredContent");V evidence=*structured.find("visual_evidence");evidence.set("label",str("view-"+std::to_string(++captures)));structured.set("visual_evidence",evidence);receipt.set("structuredContent",structured);return receipt;}
            data.set("revision",V::makeNum(revision));data.set("response_scope",str("revision_status"));return ok(data);};
        ark::AssistantRetryHooks hooks;if(script.completionCheck)hooks.completionCheck=script.completionCheck;
        auto run=ark::runAssistant(config,input,tools,execute,[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Status)statuses.push_back(event.text);},nullptr,transport,{},{},hooks);
        out.conversation=run.conversation;out.requests.push_back(std::move(requests));out.perRun.push_back(run.performance);out.statuses.push_back(std::move(statuses));out.summaries.push_back(ark::assistantProjectionStateSummary(*state));out.hostPixels.push_back(pixelItems(run.conversation));
    }
    return out;
}
static void cycleUnitChecks(){
    auto studio=[](std::map<std::string,std::string> env){auto config=ark::assistantProviderPreset("openai");ark::applyAssistantProjectionDefaults(config,[&](const char* name)->const char*{const auto found=env.find(name);return found==env.end()?nullptr:found->second.c_str();});return config.contextCycle;};
    check(!ark::AssistantConfig{}.contextCycle&&studio({})&&!studio({{"ARK_CONTEXT_CYCLE","0"}})&&studio({{"ARK_CONTEXT_CYCLE","1"}})&&studio({{"ARK_CONTEXT_CYCLE","off"}}),"090B: the cycle is off in the core, on in Studio, and only ARK_CONTEXT_CYCLE=0 turns it off");
    check(ark::kContextCycleWarmPrompts==3&&ark::kContextCycleCompactions==2,"090B: three warm prompts, then two compactions: five prompts per context");
    ark::AssistantUsage usage;usage.reportedResponses=1;usage.inputTokens=900;usage.outputTokens=100;usage.totalTokens=1000;
    check(ark::assistantUsageLabel(usage).find("cached")==std::string::npos,"090B: no cached count unless the provider reports one");
    usage.cachedInputTokens=640;check(ark::assistantUsageLabel(usage).find("| cached 640")!=std::string::npos,"090B: provider-reported cached input tokens are shown in the usage label");
    // recentOnly=false never rewrites an earlier snapshot item; the default keeps two.
    auto snapshotMessage=[](int n){V message=V::makeObj(),content=V::makeArr(),label=V::makeObj(),pixels=V::makeObj();message.set("role",str("user"));label.set("type",str("input_text"));label.set("text",str("ARK snapshot visual evidence "+std::to_string(n)));pixels.set("type",str("input_image"));pixels.set("image_url",str("data:image/png;base64,AAAA"));content.arr.push_back(label);content.arr.push_back(pixels);message.set("content",content);return message;};
    V history=V::makeArr();for(int n=0;n<3;++n)history.arr.push_back(snapshotMessage(n));const auto before=history.dump();
    auto kept=history;ark::assistant_vision::prune(kept,8*1024*1024,false);auto pruned=history;ark::assistant_vision::prune(pruned,8*1024*1024);
    check(kept.dump()==before&&!ark::assistant_vision::containsImage(pruned.arr[0])&&ark::assistant_vision::containsImage(pruned.arr[1])&&ark::assistant_vision::containsImage(pruned.arr[2]),"090B: recentOnly=false keeps every snapshot item; the default keeps the latest two");
    // The projection header follows the guide pack and the first user message.
    V wire=V::makeArr();wire.arr.push_back(json(R"({"role":"developer","content":"ARK_PREBAKED_GUIDE_V1\nguide"})"));wire.arr.push_back(json(R"({"role":"user","content":"Task."})"));
    for(int i=0;i<6;++i){V data=V::makeObj();data.set("revision",V::makeNum(4));data.set("notes",str(filler(20000,900+i)));exchange(wire,"u"+std::to_string(i),"object_context",json(R"({"ids":[)"+std::to_string(i)+"]}"),ok(data));}
    const auto after=ctx::project(wire,8*1024*1024,30000,nullptr,nullptr,true),legacy=ctx::project(wire,8*1024*1024,30000);
    check(field(after.arr[0],"content").rfind(guideMarker,0)==0&&after.arr[1].dump()==wire.arr[1].dump()&&field(after.arr[2],"content").rfind(ctx::projectionHeaderPrefix,0)==0,"090B: the projection header follows the guide and the first user message");
    check(field(legacy.arr[0],"content").rfind(ctx::projectionHeaderPrefix,0)==0,"090B: without headerAfterHead the 083D projection is unchanged");
    std::size_t headers=0;for(const auto& item:ctx::project(after,8*1024*1024,30000,nullptr,nullptr,true).arr)if(field(item,"content").rfind(ctx::projectionHeaderPrefix,0)==0)++headers;
    check(headers==1,"090B: projecting a projected wire keeps a single header");
    // D4: {topic,detail:"guide"} and {topic} of a preloaded topic reuse the guide; detail:"full" runs.
    auto config=ark::assistantProviderPreset("openai");config.model="offline-090b-guide";config.onboardingPack=cyclePack;std::vector<std::string> executed;unsigned round=0;
    const auto run=ark::runAssistant(config,str("Use the solids guide."),cycleTools(),[&](const std::string& name,const V& args)->V{executed.push_back(name+":"+field(args,"detail"));return ok(json(R"({"topic":"solids","detail":"full","document_state_included":true,"revision":4})"));},{},nullptr,
        [&](const ark::AssistantConfig&,const V&,const std::atomic_bool*)->V{switch(round++){
            case 0:return respond(ark::AssistantProtocol::Responses,{{"g-guide","agent_onboard",R"({"topic":"solids","detail":"guide"})"},{"g-plain","agent_onboard",R"({"topic":"solids"})"}});
            case 1:return respond(ark::AssistantProtocol::Responses,{{"g-full","agent_onboard",R"({"topic":"solids","detail":"full"})"}});
            default:return respond(ark::AssistantProtocol::Responses,{},"Guide reused.");}});
    check(outputFor(run.conversation,"g-guide").find("already_loaded")!=std::string::npos&&outputFor(run.conversation,"g-plain").find("already_loaded")!=std::string::npos,"090B: the recommended {topic,detail:guide} call of a preloaded topic reuses the preloaded guide");
    check(executed==std::vector<std::string>{"agent_onboard:full"},"090B: detail:full still reaches the host for document state");
}
static void contextCycleChecks(){
    for(const std::string provider:{"openai","deepseek","claude"}){
        // claude-sonnet-5-5 takes later host notes in place, so Messages keeps tools+system byte-identical.
        CycleScript script;script.provider=provider;script.prompts=8;if(provider=="claude")script.model="claude-sonnet-5-5";
        const auto run=runCycle(script);const auto protocol=ark::assistantProviderPreset(provider).protocol;const auto label="090B "+provider+": ";
        std::vector<std::uint64_t> compactions,clears;for(const auto& p:run.perRun){compactions.push_back(p.contextCompactions);clears.push_back(p.contextClears);}
        check(compactions==std::vector<std::uint64_t>{0,0,0,1,1,0,0,0}&&clears==std::vector<std::uint64_t>{0,0,0,0,0,1,0,0},label+"exactly two compactions (prompts 4 and 5) and one clear (prompt 6)");
        auto num=[&](unsigned p,const char* key){return run.summaries.at(p-1).find(key)->num;};
        check(num(3,"context_prompts")==3&&num(5,"context_prompts")==5&&num(5,"context_compactions")==2&&num(6,"context_prompts")==1&&num(6,"context_serial")==1&&num(6,"context_compactions")==0&&num(8,"context_prompts")==3&&num(8,"pending_user_prompts")==0&&run.summaries.at(5).find("context_handoff")->b,label+"the carried state counts prompts per context and restarts at the clear");
        for(std::size_t p=0;p<run.requests.size();++p)for(std::size_t k=1;k<run.requests[p].size();++k)check(cycleExtends(run.requests[p][k-1],run.requests[p][k]),label+"requests inside prompt "+std::to_string(p+1)+" are append-only");
        for(const unsigned p:{2u,3u,7u,8u})check(cycleExtends(run.requests[p-2].back(),run.requests[p-1].front()),label+"warm prompt "+std::to_string(p)+" repeats the previous request byte for byte before its new input");
        for(const unsigned p:{4u,5u,6u})check(!cycleExtends(run.requests[p-2].back(),run.requests[p-1].front()),label+"prompt "+std::to_string(p)+" opens a boundary");
        for(const auto& requests:run.requests)for(const auto& request:requests)check(guideFirst(request,protocol),label+"the guide pack stays the first history item");
        // A compaction keeps instructions, tools, system and the leading items.
        const std::size_t lead=protocol==ark::AssistantProtocol::Responses?2:protocol==ark::AssistantProtocol::ChatCompletions?3:0;
        for(const unsigned p:{4u,5u}){const auto& before=run.requests[p-2].back();const auto& after=run.requests[p-1].front();bool same=cycleStatic(before)==cycleStatic(after);
            for(std::size_t i=0;i<lead;++i)same=same&&cycleWire(before).arr.at(i).dump()==cycleWire(after).arr.at(i).dump();
            if(protocol==ark::AssistantProtocol::Messages)same=same&&cycleWire(before).arr.at(0).find("content")->arr.at(0).dump()==cycleWire(after).arr.at(0).find("content")->arr.at(0).dump();
            check(same&&cycleWire(after).dump().find(ctx::projectionHeaderPrefix)!=std::string::npos,label+"compaction at prompt "+std::to_string(p)+" keeps instructions, tools, guide and first user message byte-identical");}
        check(!ledgerText(run.requests[4].front()).empty()&&ledgerText(run.requests[3].front()).empty(),label+"the second compaction is the task-ledger roll-up");
        // The clear: guide pack, host-built handoff, new prompt.
        const auto texts=wireTexts(cycleWire(run.requests[5].front()));std::string handoffText;
        for(const auto& text:texts)if(text.rfind(ctx::historicalEvidencePrefix,0)==0&&text.find("ark.context-handoff.v1")!=std::string::npos)handoffText=text;
        check(!handoffText.empty(),label+"the clear opens the new context with the host-built handoff");
        const auto handoff=json(handoffText.substr(std::strlen(ctx::historicalEvidencePrefix)));
        check(field(handoff,"schema")=="ark.context-handoff.v1"&&handoff.find("task_ledger")&&handoff.find("task_ledger")->find("committed_writes")->arr.size()==5&&field(*handoff.find("last_assistant_reply"),"text")=="Prompt 5 done."&&handoff.find("last_observed_document")&&field(handoff,"note").find("doc_info")!=std::string::npos,label+"the handoff carries the task ledger, the last reply, the observed document and the doc_info rule");
        bool recent=false;for(const auto& row:handoff.find("recent_user_inputs")->arr)recent=recent||field(row,"text")==cyclePrompt(5);
        check(recent&&field(*handoff.find("first_user_input"),"text")==cyclePrompt(1),label+"the handoff keeps the user's first and latest requests verbatim");
        bool oldPrompt=false,newPrompt=false;for(const auto& text:texts){for(unsigned k=1;k<6;++k)oldPrompt=oldPrompt||text==cyclePrompt(k);newPrompt=newPrompt||text==cyclePrompt(6);}
        check(!oldPrompt&&newPrompt,label+"after the clear the wire holds the handoff and the new prompt, not the earlier turns");
        if(protocol==ark::AssistantProtocol::Responses){const auto& wire=cycleWire(run.requests[5].front());check(field(wire.arr.at(1),"content").rfind(ctx::historicalEvidencePrefix,0)==0&&field(wire.arr.at(2),"content")==cyclePrompt(6),label+"the cleared wire is the guide pack, the handoff and the new prompt");
            for(const auto& requests:run.requests)for(const auto& request:requests){std::set<std::string> calls;bool paired=true;for(const auto& item:cycleWire(request).arr){if(field(item,"type")=="function_call")calls.insert(field(item,"call_id"));if(field(item,"type")=="function_call_output")paired=paired&&calls.count(field(item,"call_id"))!=0;}check(paired,label+"every tool result follows its call on the wire");}}
        for(std::size_t p=6;p<=run.requests.size();++p)for(const auto& request:run.requests[p-1]){const auto dump=request.dump();for(unsigned k=1;k<6;++k)check(dump.find("090b-r"+std::to_string(k)+"-")==std::string::npos,label+"no reasoning or thinking from before the floor is replayed");}
        check(run.requests[5].back().dump().find("090b-r6-0")!=std::string::npos,label+"reasoning inside the new context is still replayed");
        check(std::any_of(run.statuses[5].begin(),run.statuses[5].end(),[](const std::string& s){return s.find("host-built handoff")!=std::string::npos;})&&std::any_of(run.statuses[3].begin(),run.statuses[3].end(),[](const std::string& s){return s.find("context-cycle boundary")!=std::string::npos;}),label+"each boundary is reported");
        const auto host=run.conversation.dump();
        check(host.find("ark.context-handoff.v1")==std::string::npos&&host.find(ctx::projectionHeaderPrefix)==std::string::npos&&host.find(cyclePrompt(1))!=std::string::npos,label+"host history is never truncated or rewritten by the cycle");
        // Off switch: noting prompts changes nothing, no boundary opens, and the warm prompts are identical.
        auto offScript=script;offScript.cycle=false;offScript.prompts=6;const auto off=runCycle(offScript);auto unnoted=offScript;unnoted.note=false;const auto plain=runCycle(unnoted);
        bool same=off.requests.size()==plain.requests.size();for(std::size_t p=0;same&&p<off.requests.size();++p){same=off.requests[p].size()==plain.requests[p].size();for(std::size_t k=0;same&&k<off.requests[p].size();++k)same=off.requests[p][k].dump()==plain.requests[p][k].dump();}
        bool counters=true;for(const auto& p:off.perRun)counters=counters&&!p.contextCompactions&&!p.contextClears;
        check(same&&counters&&off.summaries.back().find("context_prompts")->num==0&&off.summaries.back().find("pending_user_prompts")->num==6,label+"ARK_CONTEXT_CYCLE=0: noted prompts change no request and open no boundary");
        for(unsigned p=1;p<=3;++p){check(run.requests[p-1].size()==off.requests[p-1].size(),label+"warm prompts take the same rounds with the cycle off");for(std::size_t k=0;k<run.requests[p-1].size();++k)check(run.requests[p-1][k].dump()==off.requests[p-1][k].dump(),label+"warm prompts send exactly the requests of the off switch");}
        check(run.requests[3].front().dump()!=off.requests[3].front().dump(),label+"the scheduled compaction is the first difference from the off switch");
        std::cout<<"CONTEXT_CYCLE_090B {\"provider\":\""<<provider<<"\",\"prompt5_first_request_bytes\":"<<run.requests[4].front().dump().size()<<",\"prompt5_off_first_request_bytes\":"<<off.requests[4].front().dump().size()<<",\"prompt6_first_request_bytes\":"<<run.requests[5].front().dump().size()<<",\"handoff_bytes\":"<<handoffText.size()<<",\"host_history_bytes\":"<<run.conversation.dump().size()<<"}\n";
    }
    // A byte-limit projection in the warm phase counts as one of the two compactions.
    {CycleScript script;script.prompts=5;script.maxConversationBytes=150*1024;script.readBytes=[](unsigned p){return std::size_t(p==3?120000:20000);};
        const auto run=runCycle(script);std::vector<std::uint64_t> compactions;for(const auto& p:run.perRun)compactions.push_back(p.contextCompactions);
        check(compactions==std::vector<std::uint64_t>{0,0,1,1,0},"090B: a byte-limit projection in the warm phase counts as a compaction; prompt 4 takes the other one and prompt 5 none");
        check(run.summaries[2].find("context_compactions")->num==1&&run.summaries[3].find("context_compactions")->num==2&&run.summaries[4].find("context_compactions")->num==2&&run.summaries[4].find("context_prompts")->num==5,"090B: the carried counters record the forced compaction");
        for(const auto& requests:run.requests)for(const auto& request:requests)check(request.dump().size()<=150*1024,"090B: every request respects the byte limit");
        check(std::any_of(run.statuses[2].begin(),run.statuses[2].end(),[](const std::string& s){return s.find("context-cycle boundary")!=std::string::npos;}),"090B: the forced compaction is reported");}
    // D1: snapshot pixels leave the wire only at a boundary, never inside a phase.
    // Host history keeps the pixels the wire copies verbatim plus the latest two;
    // the frozen wire holds its own copy, so omitting older host pixels never changes it.
    for(const bool cycle:{true,false}){CycleScript script;script.prompts=4;script.snapshots=true;script.cycle=cycle;const auto run=runCycle(script);
        if(cycle){check(run.hostPixels==std::vector<std::size_t>{1,2,3,2},"090B: host history keeps snapshot pixels while the wire copies them, then only the latest two");
            check(cycleExtends(run.requests[1].back(),run.requests[2].front())&&pixelItems(cycleWire(run.requests[2].back()))==3,"090B: warm prompts carry every snapshot byte for byte");
            check(pixelItems(cycleWire(run.requests[3].front()))==2&&run.perRun[3].contextCompactions==1,"090B: the compaction keeps the pixels of the latest two snapshots");
            check(cycleExtends(run.requests[3][0],run.requests[3][1])&&pixelItems(cycleWire(run.requests[3][1]))==3,"090B: omitting older host pixels after the compaction leaves the frozen wire unchanged");}
        else check(run.hostPixels==std::vector<std::size_t>{1,2,2,2},"090B off: the host keeps the pixels of the latest two snapshots, as before");}
    // In context 2, host changes to earlier items keep the floor, the serial and
    // the handoff, and nothing from before the floor is replayed.
    for(const std::string change:{"oldest-pixels","all-pixels","guide","edit"}){
        CycleScript script;script.prompts=7;script.snapshots=true;
        script.beforePrompt=[&change](unsigned p,V& input,ark::AssistantConfig& config){if(p!=7)return;
            if(change=="oldest-pixels"){for(auto& item:input.arr)if(ark::assistant_vision::containsImage(item)){ark::assistant_vision::omitPixels(item);break;}}
            else if(change=="all-pixels"){for(auto& item:input.arr)if(ark::assistant_vision::containsImage(item))ark::assistant_vision::omitPixels(item);}
            else if(change=="guide")config.onboardingPack=R"({"topics":[{"topic":"overview","rules":["Refreshed 090B guide for a new build."]}]})";
            else for(std::size_t i=input.arr.size();i-->0;)if(field(input.arr[i],"type")=="function_call_output"){input.arr[i].set("output",str(R"({"isError":false,"structuredContent":{"host_edited_receipt":true}})"));break;}}; // after the floor, before the last request's end
        const auto run=runCycle(script);const auto label="090B context 2 after "+change+": ";
        const auto& before=run.summaries[5];const auto& after=run.summaries[6];
        check(after.find("context_serial")->num==1&&after.find("context_floor")->num==before.find("context_floor")->num&&after.find("context_handoff")->b&&after.find("context_prompts")->num==2,label+"the floor, the serial, the handoff and the prompt count are kept");
        check(after.find("clean_starts")->num==(change=="edit"?1:0)&&run.perRun[6].contextCompactions==0&&run.perRun[6].contextClears==0,label+"no boundary opens; only an edit after the floor rebuilds the frozen wire");
        for(const auto& request:run.requests[6]){const auto texts=wireTexts(cycleWire(request));const auto dump=request.dump();
            for(unsigned k=1;k<6;++k){check(std::find(texts.begin(),texts.end(),cyclePrompt(k))==texts.end()&&dump.find("090b-r"+std::to_string(k)+"-")==std::string::npos,label+"nothing from before the floor is replayed");}
            check(field(cycleWire(request).arr.at(1),"content").find("ark.context-handoff.v1")!=std::string::npos,label+"the handoff still opens the context");}
        const auto& last=cycleWire(run.requests[5].back());const auto& next=cycleWire(run.requests[6].front());
        if(change=="oldest-pixels")check(cycleExtends(run.requests[5].back(),run.requests[6].front()),label+"the next request still extends the previous one byte for byte");
        if(change=="guide"){bool same=next.arr.size()>last.arr.size();for(std::size_t i=1;same&&i<last.arr.size();++i)same=last.arr[i].dump()==next.arr[i].dump();
            check(field(next.arr.at(0),"content").find("Refreshed 090B guide")!=std::string::npos&&same,label+"the refreshed guide replaces item 0 and the rest of the frozen wire is unchanged");}
        if(change=="edit")check(run.requests[6].front().dump().find("host_edited_receipt")!=std::string::npos,label+"the rebuilt wire carries the edited item");
        // A snapshot whose pixels were omitted is never taken for user input.
        const auto texts=wireTexts(cycleWire(run.requests[5].front()));std::string handoffText;for(const auto& text:texts)if(text.find("ark.context-handoff.v1")!=std::string::npos)handoffText=text;
        const auto handoff=json(handoffText.substr(std::strlen(ctx::historicalEvidencePrefix)));bool snapshotInput=false;
        for(const auto& row:handoff.find("recent_user_inputs")->arr)snapshotInput=snapshotInput||field(row,"text").rfind(ark::assistant_vision::snapshotLabelPrefix,0)==0;
        check(!snapshotInput&&field(*handoff.find("first_user_input"),"text")==cyclePrompt(1)&&field(cycleWire(run.requests[5].front()).arr.at(2),"content")==cyclePrompt(6),label+"snapshot observations without pixels are not user input");
    }
    // Notes are tied to user inputs that reach the conversation.
    {auto config=ark::assistantProviderPreset("openai");config.model="offline-090b-notes";config.contextCycle=true;auto state=ark::makeAssistantProjectionState();config.projectionState=state;
        auto transport=[](const ark::AssistantConfig&,const V&,const std::atomic_bool*)->V{return respond(ark::AssistantProtocol::Responses,{},"Done.");};
        auto execute=[](const std::string&,const V&)->V{return ok(V::makeObj());};
        ark::assistantNoteUserPrompt(*state); // noted, then the host replaced the conversation before any request
        ark::assistantNoteUserPrompt(*state);
        auto first=ark::runAssistant(config,str("New conversation: first prompt."),cycleTools(),execute,{},nullptr,transport);
        auto summary=ark::assistantProjectionStateSummary(*state);
        check(summary.find("context_prompts")->num==1&&summary.find("pending_user_prompts")->num==0,"090B: a note left by a replaced conversation does not count in the new one");
        V input=first.conversation;input.arr.push_back(json(R"({"role":"user","content":"Second prompt."})"));
        ark::assistantNoteUserPrompt(*state);ark::assistantNoteUserPrompt(*state); // the second note's steering is later rejected
        ark::runAssistant(config,input,cycleTools(),execute,{},nullptr,transport);summary=ark::assistantProjectionStateSummary(*state);
        check(summary.find("context_prompts")->num==2&&summary.find("pending_user_prompts")->num==1,"090B: a request takes one note per unseen user input");
        ark::assistantRetractUserPrompt(*state);
        check(ark::assistantProjectionStateSummary(*state).find("pending_user_prompts")->num==0,"090B: a rejected message's note can still be retracted");}
    // D2: BOM-recovery tools, once offered, stay advertised until the next boundary.
    for(const bool cycle:{true,false}){unsigned gates=0;CycleScript script;script.prompts=4;script.cycle=cycle;script.deferTools=true;
        script.completionCheck=[&gates]{return ++gates==1?json(R"({"allowed":false,"error":"BOM review required.","progress_key":"bom-090b"})"):json(R"({"allowed":true})");};
        const auto run=runCycle(script);auto offers=[](const V& request){return request.find("tools")->dump().find("\"bom_inspect\"")!=std::string::npos;};
        check(!offers(run.requests[0].front())&&offers(run.requests[0].back()),"090B: a rejected completion offers the BOM-recovery tools");
        if(cycle){check(offers(run.requests[1].front())&&offers(run.requests[2].front())&&cycleExtends(run.requests[0].back(),run.requests[1].front())&&cycleExtends(run.requests[1].back(),run.requests[2].front()),"090B: once offered, the BOM-recovery tools stay advertised and the warm requests stay byte-identical");
            check(!offers(run.requests[3].front())&&run.perRun[3].contextCompactions==1,"090B: the next scheduled boundary drops them");}
        else check(!offers(run.requests[1].front()),"090B off: the next run drops the BOM-recovery tools, as before");}
}
int main(){
    try{
        studioDefaultChecks();
        ledgerUnitChecks();
        ledgerBytesChecks();
        graphBelowThresholdChecks();
        longRunChecks();
        cycleUnitChecks();
        contextCycleChecks();
        std::cout<<"CONTEXT_EPOCHS_083D checks="<<checks<<" passed\n";return 0;
    }catch(const std::exception& error){std::cerr<<"FAILED after "<<checks<<" checks: "<<error.what()<<"\n";return 1;}
}

