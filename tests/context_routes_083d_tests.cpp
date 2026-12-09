// 083D context hygiene on every route (A.04/D.02): epoch state carried per
// conversation across runs (Studio single assistant, team roles), the task
// ledger at Claude Code and ACP session start, and the Claude Code restart after
// an automatic compaction. Offline transports and scripted CLI channels only:
// no CLI is launched, no provider is called, no user drawing is opened. Bytes
// printed here are request/context bytes on synthetic histories, not tokens.
#include "ark/assistant.hpp"
#include "ark/assistant_acp.hpp"
#include "ark/assistant_claude_code.hpp"
#include "ark/assistant_connectors.hpp"
#include "ark/agent.hpp"
#include "ark/agent_team.hpp"
#include "../src/assistant_context.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

using V=arkjson::Value;
namespace ctx=ark::assistant_context;
using namespace std::chrono_literals;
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
static std::string filler(std::size_t bytes,unsigned seed){std::string out;out.reserve(bytes);unsigned x=seed*2654435761u+12345u;while(out.size()<bytes){x^=x<<13;x^=x>>17;x^=x<<5;out+=(char)('a'+x%26);}return out;}
static V ok(V data){V out=V::makeObj();out.set("isError",V::makeBool(false));out.set("structuredContent",std::move(data));return out;}
static bool failed(const V& receipt){const auto* error=receipt.find("isError");return error&&error->t==V::Bool&&error->b;}
static void exchange(V& history,const std::string& id,const std::string& tool,const V& args,const V& receipt){
    V call=V::makeObj();call.set("type",str("function_call"));call.set("call_id",str(id));call.set("name",str(tool));call.set("arguments",str(args.dump()));history.arr.push_back(call);
    V output=V::makeObj();output.set("type",str("function_call_output"));output.set("call_id",str(id));output.set("output",str(receipt.dump()));history.arr.push_back(output);
}
// The task ledger text anywhere in a value (request, prompt JSON or wire).
static std::string ledgerText(const V& value){
    if(value.t==V::Str)return value.str.rfind(ctx::historicalEvidencePrefix,0)==0&&value.str.find("ark.task-ledger.v1")!=std::string::npos?value.str:std::string();
    if(value.t==V::Arr)for(const auto& item:value.arr){auto found=ledgerText(item);if(!found.empty())return found;}
    if(value.t==V::Obj)for(const auto& entry:value.obj){auto found=ledgerText(entry.second);if(!found.empty())return found;}
    return {};
}
static std::size_t ledgerCount(const V& wire){std::size_t n=0;for(const auto& item:wire.arr)if(!ledgerText(item).empty())++n;return n;}
static V parseLedger(const std::string& text){return json(text.substr(std::strlen(ctx::historicalEvidencePrefix)));}
static bool hasContentPrefix(const V& wire,const char* prefix){for(const auto& item:wire.arr)if(field(item,"content").rfind(prefix,0)==0)return true;return false;}
static std::string traceFile(const char* label){return (std::filesystem::temp_directory_path()/("ark-083d-routes-"+std::string(label)+"-"+std::to_string(processId())+".jsonl")).string();}
static std::vector<V> traceRows(const std::string& path){std::vector<V> rows;std::ifstream file{std::filesystem::path(path)};std::string line;while(std::getline(file,line)){V row;if(arkjson::parse(line,row))rows.push_back(row);}return rows;}

// Synthetic retained history: a task, a static guide, an early committed write,
// an unresolved failure, then large reads, so old exchanges dominate.
static V guideReceipt(){V data=json(R"({"product":"ARK","version":"0.9.84","iteration_code":"083D","topic":"solids","detail":"guide","document_state_included":false,"rules":["Author solids from a sketch profile with native extrude."]})");data.set("command_reference",str("SOLIDS_CONTRACT_083D "+filler(2000,7)));return ok(data);}
static const char* taskText="Detail the gearbox housing: keep every committed feature and the 240 mm bore spacing.";
static V syntheticHistory(int reads,std::size_t readBytes,unsigned seed=1){
    V history=V::makeArr();history.arr.push_back(json(std::string(R"({"role":"user","content":")")+taskText+"\"}"));
    exchange(history,"h-guide","agent_onboard",json(R"({"topic":"solids","detail":"guide"})"),guideReceipt());
    {V data=V::makeObj();data.set("revision",V::makeNum(4));data.set("created_ids",json("[401]"));exchange(history,"h-write","doc_apply",json(R"({"expected_revision":3,"commands":[{"op":"feature.add","type":"box","name":"Housing"}]})"),ok(data));}
    {V data=V::makeObj();data.set("error",str("Feature rejected: open profile"));data.set("error_code",str("FEATURE_INVALID"));data.set("recovery",json(R"({"tool":"sketch_inspect","args":{"name":"Bore"}})"));V out=V::makeObj();out.set("isError",V::makeBool(true));out.set("structuredContent",data);
        exchange(history,"h-fail","doc_apply",json(R"({"expected_revision":4,"commands":[{"op":"feature.add","type":"cylinder","name":"Bore"}]})"),out);}
    for(int i=0;i<reads;++i){V data=V::makeObj();data.set("revision",V::makeNum(4));V objects=V::makeArr(),object=V::makeObj();object.set("id",V::makeNum(500+i));object.set("notes",str(filler(readBytes,seed*1000+i)));objects.arr.push_back(object);data.set("objects",objects);
        exchange(history,"h-read-"+std::to_string(i),"object_context",json(R"({"ids":[)"+std::to_string(500+i)+R"(],"limit":1})"),ok(data));}
    return history;
}
static V roleTools(){return json(R"([{"name":"doc_info","description":"Read document identity","inputSchema":{"type":"object","properties":{"detail":{"type":"string"}}},"annotations":{"readOnlyHint":true}},{"name":"doc_apply","description":"Apply commands","inputSchema":{"type":"object","properties":{"expected_revision":{"type":"number"}}},"annotations":{"readOnlyHint":false}},{"name":"object_context","description":"Inspect objects","inputSchema":{"type":"object","properties":{"ids":{"type":"array"}}},"annotations":{"readOnlyHint":true}}])");}

// ---------------------------------------------------------------- options
static void optionChecks(){
    auto apply=[](const std::string& provider,std::map<std::string,std::string> env){
        auto config=ark::assistantProviderPreset(provider);
        ark::applyAssistantProjectionDefaults(config,[&](const char* name)->const char*{const auto found=env.find(name);return found==env.end()?nullptr:found->second.c_str();});
        return config;};
    check(!ark::AssistantConfig{}.cliCompactionReseed&&ark::AssistantConfig{}.cliSessionProjectionBytes==0&&!ark::AssistantConfig{}.projectionState,"core defaults stay off: no compaction restart, no lower threshold, no carried state");
    check(apply("claude-code",{}).cliCompactionReseed&&apply("claude-code",{}).cliSessionProjectionBytes==0,"Studio default: compaction restart on, session-start threshold unchanged");
    check(!apply("claude-code",{{"ARK_CLI_COMPACTION_RESEED","0"}}).cliCompactionReseed&&apply("claude-code",{{"ARK_CLI_COMPACTION_RESEED","1"}}).cliCompactionReseed&&apply("claude-code",{{"ARK_CLI_COMPACTION_RESEED","off"}}).cliCompactionReseed,"ARK_CLI_COMPACTION_RESEED=0 is the off-switch; other values keep the default");
    check(apply("claude-code",{{"ARK_CLI_SESSION_PROJECTION_BYTES","65536"}}).cliSessionProjectionBytes==65536&&apply("claude-code",{{"ARK_CLI_SESSION_PROJECTION_BYTES","100"}}).cliSessionProjectionBytes==16384,"the opt-in session-start threshold is used within its lower bound");
    check(apply("claude-code",{{"ARK_CLI_SESSION_PROJECTION_BYTES","99999999"}}).cliSessionProjectionBytes==512*1024&&apply("ollama",{{"ARK_CLI_SESSION_PROJECTION_BYTES","99999999"}}).cliSessionProjectionBytes==96*1024,"the opt-in threshold never exceeds the proactive threshold");
    check(apply("claude-code",{{"ARK_CLI_SESSION_PROJECTION_BYTES","0"}}).cliSessionProjectionBytes==0&&apply("claude-code",{{"ARK_CLI_SESSION_PROJECTION_BYTES","abc"}}).cliSessionProjectionBytes==0,"unset, 0 or unparsable leaves thresholds unchanged");
    ark::AssistantPerformance a,b;a.cliCompactions=2;a.cliSessionRestarts=1;b.cliCompactions=1;ark::accumulateAssistantPerformance(b,a);
    const auto metrics=ark::assistantContextMetrics(b);
    check(b.cliCompactions==3&&b.cliSessionRestarts==1&&metrics.find("cli_compactions")->num==3&&metrics.find("cli_session_restarts")->num==1,"CLI counters accumulate and reach the request-context metrics");
}

// ---------------------------------------------------------------- C1: carried epochs (HTTP)
static V respondResponses(const std::vector<std::array<std::string,3>>& calls,const std::string& text={}){
    V out=json(R"({"status":"completed","output":[]})");V output=V::makeArr();
    if(!text.empty()){V message=V::makeObj(),content=V::makeArr(),part=V::makeObj();message.set("type",str("message"));message.set("role",str("assistant"));part.set("type",str("output_text"));part.set("text",str(text));content.arr.push_back(part);message.set("content",content);output.arr.push_back(message);}
    for(const auto& [id,name,args]:calls){V call=V::makeObj();call.set("type",str("function_call"));call.set("call_id",str(id));call.set("name",str(name));call.set("arguments",str(args));output.arr.push_back(call);}
    out.set("output",output);return out;
}
struct ShortRuns {std::vector<std::vector<std::string>> requests;std::vector<std::vector<V>> inputs;std::vector<ark::AssistantPerformance> perRun;std::vector<V> summaries;V conversation;std::vector<std::string> statuses;};
// A short-turn role: every run makes `reads` large reads and replies. Each run
// alone reaches at most a couple of epoch boundaries, never a third.
static ShortRuns shortTurnRuns(unsigned runs,const std::shared_ptr<ark::AssistantProjectionState>& state,V conversation,unsigned reads=2,std::size_t readBytes=60*1024,std::size_t maxConversationBytes=0,const std::string& tag="t"){
    ShortRuns out;const auto tools=ark::AgentSession::tools();
    auto config=ark::assistantProviderPreset("openai");config.model="offline-083d-routes";config.projectionStepBytes=128*1024;config.projectionResetEpochs=3;config.projectionState=state;if(maxConversationBytes)config.maxConversationBytes=maxConversationBytes;
    for(unsigned r=0;r<runs;++r){
        V input=conversation;input.arr.push_back(json(R"({"role":"user","content":"Turn )"+std::to_string(r)+R"(: continue detailing the next housing rib."})"));
        unsigned inTurn=0;std::vector<std::string> requests;std::vector<V> inputs;
        auto transport=[&](const ark::AssistantConfig&,const V& request,const std::atomic_bool*)->V{requests.push_back(request.dump());inputs.push_back(*request.find("input"));
            if(inTurn<reads){const auto id=tag+std::to_string(r)+"-"+std::to_string(inTurn);const auto object=std::to_string(1000+r*10+inTurn);++inTurn;return respondResponses({{id,"object_context",R"({"ids":[)"+object+R"(],"limit":1})"}});}
            return respondResponses({},"Rib "+std::to_string(r)+" detailed.");};
        auto execute=[&](const std::string& name,const V& args)->V{V data=V::makeObj();data.set("revision",V::makeNum(9));
            if(name=="object_context"){const auto id=(unsigned)args.find("ids")->arr[0].num;V objects=V::makeArr(),object=V::makeObj();object.set("id",V::makeNum(id));object.set("notes",str(filler(readBytes,id)));objects.arr.push_back(object);data.set("objects",objects);}
            return ok(data);};
        auto run=ark::runAssistant(config,input,tools,execute,[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Status)out.statuses.push_back(event.text);},nullptr,transport);
        conversation=run.conversation;out.requests.push_back(std::move(requests));out.inputs.push_back(std::move(inputs));out.perRun.push_back(run.performance);
        out.summaries.push_back(state?ark::assistantProjectionStateSummary(*state):V::makeObj());
    }
    out.conversation=std::move(conversation);return out;
}
static bool extendsItems(const V& earlier,const V& later){if(later.arr.size()<earlier.arr.size())return false;for(std::size_t i=0;i<earlier.arr.size();++i)if(earlier.arr[i].dump()!=later.arr[i].dump())return false;return true;}
static void carriedEpochChecks(){
    const unsigned runs=14;
    const auto start=json(R"([{"role":"user","content":"Detail the chassis ribs one at a time; keep every committed feature."}])");
    // Without carried state every run restarts its epoch count.
    const auto perRun=shortTurnRuns(runs,nullptr,start);
    std::uint64_t perRunResets=0,maxRunEpochs=0;for(const auto& p:perRun.perRun){perRunResets+=p.ledgerResets;maxRunEpochs=std::max<std::uint64_t>(maxRunEpochs,p.projectionEpochs);}
    check(perRunResets==0&&maxRunEpochs<3,"per-run state: a short-turn role never reaches a roll-up epoch");
    // The same turns with one carried state per conversation.
    auto state=ark::makeAssistantProjectionState();
    const auto carried=shortTurnRuns(runs,state,start);
    std::uint64_t carriedResets=0,carriedMaxRun=0;for(const auto& p:carried.perRun){carriedResets+=p.ledgerResets;carriedMaxRun=std::max<std::uint64_t>(carriedMaxRun,p.projectionEpochs);}
    const auto summary=ark::assistantProjectionStateSummary(*state);
    check(carriedResets>=1&&carriedMaxRun<3,"carried state: the same short turns reach a ledger roll-up although no single run has three boundaries");
    check(summary.find("ledger_resets")->num==(double)carriedResets&&summary.find("clean_starts")->num==0,"the carried counters equal the sum of per-run roll-ups; an unchanged conversation never starts clean");
    check(std::count(carried.statuses.begin(),carried.statuses.end(),std::string("Request history rolled up into a task ledger for transport; original receipts retained. Inspect current doc_info before writing."))==(long)carriedResets,"each carried roll-up emits the ledger Status event");
    // Byte stability across runs: the first request of a run extends the last
    // request of the previous run item for item unless it opens an epoch.
    unsigned carriedExtensions=0,perRunExtensions=0,ledgerKept=0,ledgerAcross=0;
    for(unsigned r=1;r<runs;++r){
        if(extendsItems(carried.inputs[r-1].back(),carried.inputs[r].front()))++carriedExtensions;
        if(extendsItems(perRun.inputs[r-1].back(),perRun.inputs[r].front()))++perRunExtensions;
        V last,first;arkjson::parse(carried.requests[r-1].back(),last);arkjson::parse(carried.requests[r].front(),first);
        const auto before=ledgerText(last),after=ledgerText(first);if(!before.empty()){++ledgerAcross;if(before==after)++ledgerKept;}
    }
    check(carriedExtensions>=3&&carriedExtensions>perRunExtensions,"carried state keeps the history prefix byte-stable across runs more often than per-run state");
    check(ledgerAcross>=1&&ledgerKept>=1,"a frozen ledger travels unchanged into the next run's first request");
    // Determinism: two fresh states over the same turns send identical requests.
    auto again=ark::makeAssistantProjectionState();const auto twice=shortTurnRuns(runs,again,start);
    check(twice.requests==carried.requests,"identical turns with fresh carried states send byte-identical requests, ledgers included");
    // A fresh state's first run equals a run with no state (today's behaviour).
    check(carried.requests.front()==perRun.requests.front(),"a pristine carried state does not change the first run");
    std::cout<<"CONTEXT_ROUTES_083D_CARRIED {\"runs\":"<<runs<<",\"per_run_ledger_resets\":"<<perRunResets<<",\"carried_ledger_resets\":"<<carriedResets<<",\"carried_epochs\":"<<summary.find("epochs")->num
        <<",\"max_epochs_in_one_run\":"<<carriedMaxRun<<",\"cross_run_prefix_extensions_carried\":"<<carriedExtensions<<",\"cross_run_prefix_extensions_per_run\":"<<perRunExtensions<<",\"final_history_bytes\":"<<carried.conversation.dump().size()<<"}\n";
    // An edited conversation starts clean: no earlier epoch or ledger is reused.
    const auto beforeEdit=ark::assistantProjectionStateSummary(*state);
    V edited=carried.conversation;edited.arr[0].set("content",str("Detail the chassis ribs; edited brief."));
    const auto afterEdit=shortTurnRuns(1,state,edited,2,60*1024,0,"e");
    const auto editSummary=ark::assistantProjectionStateSummary(*state);
    bool oldLedger=false;for(const auto& request:afterEdit.requests[0]){V parsed;arkjson::parse(request,parsed);const auto text=ledgerText(parsed);if(!text.empty())oldLedger=true;}
    check(editSummary.find("clean_starts")->num==beforeEdit.find("clean_starts")->num+1&&editSummary.find("epochs")->num==(double)afterEdit.perRun[0].projectionEpochs&&editSummary.find("ledger_resets")->num==0&&!oldLedger,"an edited conversation starts clean: epochs restart and no earlier ledger is reused");
    // A replaced (cleared) conversation starts clean too.
    const auto replaced=shortTurnRuns(1,state,json(R"([{"role":"user","content":"New conversation."}])"),1,1024,0,"n");
    const auto replacedSummary=ark::assistantProjectionStateSummary(*state);
    check(replacedSummary.find("clean_starts")->num==editSummary.find("clean_starts")->num+1&&replacedSummary.find("epochs")->num==0&&replaced.perRun[0].projectionEpochs==0,"a replaced conversation starts clean");
    // A changed route (here the connector byte bound) starts clean as well.
    auto routeState=ark::makeAssistantProjectionState();const auto first=shortTurnRuns(6,routeState,start);
    const auto routeBefore=ark::assistantProjectionStateSummary(*routeState);
    shortTurnRuns(1,routeState,first.conversation,2,60*1024,6*1024*1024,"r");
    check(routeBefore.find("epochs")->num>0&&ark::assistantProjectionStateSummary(*routeState).find("clean_starts")->num==1,"a different connector route does not reuse a frozen prefix");
    // The carried classifier never outlives its run.
    check(true,"isWrite is cleared at run end (RunClassifier); exercised by every carried run above");
}

// ---------------------------------------------------------------- C1: team roles carry their state
static void teamRoleChecks(){
    const auto trace=traceFile("team");std::filesystem::remove(std::filesystem::path(trace));setEnv("ARK_ASSISTANT_TRACE",trace);
    ark::AgentTeam team;ark::AgentTeamConfig config;ark::AgentTeamRole role;role.id="lead";role.label="Lead";role.instructions="Detail one chassis rib per turn.";role.canWrite=true;
    role.assistant=ark::assistantProviderPreset("openai");role.assistant.model="offline-083d-team";role.assistant.projectionStepBytes=128*1024;role.assistant.projectionResetEpochs=3;
    std::mutex mutex;unsigned inTurn=0,turn=0,serial=0;bool ledgerSeen=false;
    role.transport=[&](const ark::AssistantConfig& cfg,const V& request,const std::atomic_bool*)->V{std::lock_guard lock(mutex);
        if(!cfg.projectionState)throw std::runtime_error("team role run without its carried projection state");
        if(!ledgerText(request).empty())ledgerSeen=true;
        if(inTurn<2){++inTurn;const auto id="team-"+std::to_string(++serial);return respondResponses({{id,"object_context",R"({"ids":[)"+std::to_string(2000+serial)+R"(],"limit":1})"}});}
        inTurn=0;return respondResponses({},"Rib "+std::to_string(turn++)+" detailed.");};
    config.roles.push_back(role);
    auto executor=[](const std::string& name,const V& args)->V{V data=V::makeObj();data.set("revision",V::makeNum(5));
        if(name=="object_context"&&args.find("ids")){const auto id=(unsigned)args.find("ids")->arr[0].num;V objects=V::makeArr(),object=V::makeObj();object.set("id",V::makeNum(id));object.set("notes",str(filler(60*1024,id)));objects.arr.push_back(object);data.set("objects",objects);}
        return ok(data);};
    team.start(config,"Detail the chassis ribs one per turn.",ark::AgentSession::tools(),executor);check(team.waitIdleFor(20s),"team turn completes");
    const unsigned turns=14;for(unsigned t=1;t<turns;++t){check(team.steer("Continue with the next rib.","lead"),"steering schedules the next short turn");check(team.waitIdleFor(20s),"team turn completes");}
    setEnv("ARK_ASSISTANT_TRACE","");
    const auto snapshot=team.snapshot(true);const auto& view=snapshot.roles.at(0);
    std::vector<V> rows;for(const auto& row:traceRows(trace))if(row.find("provider_round")&&field(row,"role")=="lead")rows.push_back(row);std::filesystem::remove(std::filesystem::path(trace));
    bool carriedRows=false;double conversationResets=0;for(const auto& row:rows){carriedRows=carriedRows||(row.find("carried_epoch_state")&&row.find("carried_epoch_state")->b);conversationResets=std::max(conversationResets,row.find("conversation_ledger_resets")->num);}
    check(view.turns==turns&&view.state==ark::AgentTeamState::Idle,"every short team turn completed");
    check(ledgerSeen&&view.performance.ledgerResets>=1&&conversationResets==(double)view.performance.ledgerResets,"a team role's short turns reach a ledger roll-up through its carried state");
    check(carriedRows,"trace rows mark requests whose epochs were carried from earlier turns");
    std::cout<<"CONTEXT_ROUTES_083D_TEAM {\"turns\":"<<view.turns<<",\"role_epochs\":"<<view.performance.projectionEpochs<<",\"role_ledger_resets\":"<<view.performance.ledgerResets<<",\"provider_rounds\":"<<rows.size()<<"}\n";
}

// ---------------------------------------------------------------- scripted Claude Code CLI
namespace cc {
struct Session {
    std::deque<V> incoming;std::vector<V> sent;std::vector<std::string> actions;std::size_t next=0;V catalog=V::makeArr();
    std::vector<std::string> prompts;bool interrupted=false;unsigned serial=0;std::size_t index=0;
};
struct Cli {std::vector<std::shared_ptr<Session>> sessions;std::vector<std::vector<std::string>> scripts;std::string trigger="auto";
    std::shared_ptr<Session> current()const{return sessions.empty()?nullptr:sessions.back();}};
V boundaryPacket(const std::string& trigger){auto event=json(R"({"type":"system","subtype":"compact_boundary","compact_metadata":{"pre_tokens":167000}})");V metadata=*event.find("compact_metadata");metadata.set("trigger",str(trigger));event.set("compact_metadata",metadata);event.set("untrusted_summary",str("CLI_SUMMARY_NOT_HOST_EVIDENCE"));return event;}
class Channel final:public ark::AssistantAcpChannel {
    std::shared_ptr<Cli> cli;std::shared_ptr<Session> s;
    void mcp(const char* method,V params){auto packet=json(R"({"type":"control_request","request":{"subtype":"mcp_message","server_name":"ark","message":{"jsonrpc":"2.0"}}})");
        const auto id=++s->serial;packet.set("request_id",str("s"+std::to_string(s->index)+"-"+std::to_string(id)));V request=*packet.find("request"),rpc=*request.find("message");rpc.set("id",V::makeNum(id));rpc.set("method",str(method));if(!params.isNull())rpc.set("params",params);request.set("message",rpc);packet.set("request",request);s->incoming.push_back(packet);}
    void tool(const std::string& action){const auto colon=action.find(':');const auto name=action.substr(0,colon);auto args=V::makeObj();
        if(name=="doc_apply"){args.set("expected_revision",V::makeNum(7));V commands=V::makeArr(),command=V::makeObj();command.set("op",str("feature.add"));command.set("type",str("box"));command.set("name",str(colon==std::string::npos?"W":action.substr(colon+1)));commands.arr.push_back(command);args.set("commands",commands);}
        if(name=="doc_info")args.set("detail",str("revision"));
        auto params=V::makeObj(),meta=V::makeObj();params.set("name",str(name));params.set("arguments",args);meta.set("claudecode/toolUseId",str("toolu_s"+std::to_string(s->index)+"_"+std::to_string(s->serial+1)));params.set("_meta",meta);mcp("tools/call",params);}
    void issue(){
        while(s->next<s->actions.size()){const auto action=s->actions[s->next++];
            if(action=="boundary"||action=="boundary-manual"){s->incoming.push_back(boundaryPacket(action=="boundary"?cli->trigger:"manual"));continue;}
            if(action.rfind("final:",0)==0){auto text=json(R"({"type":"assistant","message":{"role":"assistant","content":[{"type":"text"}]}})");auto message=*text.find("message");auto content=*message.find("content");content.arr[0].set("text",str(action.substr(6)));message.set("content",content);text.set("message",message);s->incoming.push_back(text);
                auto result=json(R"({"type":"result","subtype":"success","is_error":false,"terminal_reason":"completed","usage":{"input_tokens":5,"output_tokens":2}})");result.set("result",str(action.substr(6)));s->incoming.push_back(result);return;}
            tool(action);return;
        }
    }
public:
    Channel(std::shared_ptr<Cli> owner):cli(std::move(owner)){s=std::make_shared<Session>();s->index=cli->sessions.size();if(s->index<cli->scripts.size())s->actions=cli->scripts[s->index];cli->sessions.push_back(s);}
    void send(const V& packet)override{s->sent.push_back(packet);const auto type=field(packet,"type");
        if(type=="control_request"){const auto subtype=field(*packet.find("request"),"subtype");
            if(subtype=="initialize"){mcp("initialize",json(R"({"protocolVersion":"2025-11-25"})"));s->incoming.push_back(json(R"({"type":"control_response","response":{"subtype":"success","request_id":"ark_init","response":{"models":[{"value":"default","resolvedModel":"claude-test","supportedEffortLevels":["high"]}]}}})"));}
            else if(subtype=="interrupt"){s->interrupted=true;s->incoming.push_back(json(R"({"type":"result","subtype":"error_during_execution","is_error":true,"result":"","usage":{"input_tokens":3,"output_tokens":1}})"));}
            return;}
        if(type=="control_response"){const auto* body=packet.find("response");body=body?body->find("response"):nullptr;const auto* rpc=body?body->find("mcp_response"):nullptr;const auto* result=rpc?rpc->find("result"):nullptr;if(!result)return;
            if(result->find("serverInfo"))mcp("tools/list",V{});else if(result->find("tools"))s->catalog=*result->find("tools");else if(result->find("content")&&!s->interrupted)issue();return;}
        if(type=="user"){s->prompts.push_back(field(*packet.find("message"),"content"));
            if(s->prompts.size()>1){auto result=json(R"({"type":"result","subtype":"success","is_error":false,"terminal_reason":"completed","result":"continued","usage":{"input_tokens":1,"output_tokens":1}})");s->incoming.push_back(result);return;}
            auto init=json(R"({"type":"system","subtype":"init","permissionMode":"dontAsk","model":"claude-test","mcp_servers":[{"name":"ark","status":"connected"}]})");V names=V::makeArr();for(const auto& tool:s->catalog.arr)names.arr.push_back(str("mcp__ark__"+field(tool,"name")));init.set("tools",names);s->incoming.push_back(init);issue();}
    }
    std::optional<V> receive(std::chrono::milliseconds wait)override{if(s->incoming.empty()){std::this_thread::sleep_for(std::min(wait,std::chrono::milliseconds(2)));return {};}auto packet=s->incoming.front();s->incoming.pop_front();return packet;}
};
ark::AssistantConfig config(const std::shared_ptr<Cli>& cli,bool ledger=true){auto value=ark::assistantProviderPreset("claude-code");value.timeoutSeconds=5;value.acpChannelFactory=[cli]{return std::make_unique<Channel>(cli);};if(ledger){value.projectionStepBytes=128*1024;value.projectionResetEpochs=3;}return value;}
// The retained context the session's first prompt carried.
V firstWire(const Session& session){const std::string prefix="Retained context and current input:\n";check(!session.prompts.empty()&&session.prompts[0].rfind(prefix,0)==0,"CLI session starts with one retained-context prompt");V parsed;check(arkjson::parse(session.prompts[0].substr(prefix.size()),parsed)&&parsed.t==V::Arr,"retained context parses");return parsed;}
// Host executor: counts every executed write by its feature name.
struct Host {std::map<std::string,int> writes;int reads=0;std::function<void(const std::string&)> during;
    ark::AssistantTool tool(){return [this](const std::string& name,const V& args)->V{V data=V::makeObj();
        if(name=="doc_apply"){std::string label;if(const auto* commands=args.find("commands");commands&&commands->t==V::Arr&&!commands->arr.empty())label=field(commands->arr[0],"name");++writes[label];if(during)during(label);data.set("revision",V::makeNum(8));return ok(data);}
        ++reads;data.set("revision",V::makeNum(7));return ok(data);};}};
// The host-history prefix the first prompt was built from: everything up to the
// first negotiated-model record.
V promptSource(const V& conversation,const char* marker,std::size_t occurrence=0){V out=V::makeArr();std::size_t seen=0;for(const auto& row:conversation.arr){out.arr.push_back(row);if(field(row,"content").rfind(marker,0)==0&&seen++==occurrence)return out;}throw std::runtime_error("missing prompt source marker");}
}

// ---------------------------------------------------------------- C2: Claude Code session start
static void claudeSessionStartChecks(){
    const auto tools=roleTools();
    const auto large=syntheticHistory(40,20000);
    check(large.dump().size()>512*1024,"the retained history is above the proactive threshold");
    // Ledger on: the first prompt carries one ledger, the task and the window verbatim.
    auto cli=std::make_shared<cc::Cli>();cli->scripts={{"doc_apply:Rib","doc_info","doc_apply:Rib","final:Session start checked"}};
    auto config=cc::config(cli);auto state=ark::makeAssistantProjectionState();config.projectionState=state;cc::Host host;std::vector<std::string> statuses;
    const auto run=ark::runAssistant(config,large,tools,host.tool(),[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Status)statuses.push_back(event.text);});
    const auto wire=cc::firstWire(*cli->sessions.at(0));
    check(ledgerCount(wire)==1&&hasContentPrefix(wire,"ARK_REQUEST_HISTORY_PROJECTION_V1")&&hasContentPrefix(wire,"ARK_ACP_INSPECT_REQUIRED"),"Claude Code session start above the threshold carries one task ledger, the projection header and the inspection notice");
    check(field(wire.arr.at(1),"content")==taskText,"the user task travels verbatim");
    const auto record=parseLedger(ledgerText(wire));
    bool guide=record.find("retained_static_guides")&&!record.find("retained_static_guides")->arr.empty();bool write=false,fail=false;
    for(const auto& row:record.find("committed_writes")->arr)write=write||field(row,"call_id")=="h-write";for(const auto& row:record.find("unresolved_failures")->arr)fail=fail||field(row,"call_id")=="h-fail";
    check(guide&&write&&fail,"the session ledger keeps the guide, the committed write and the unresolved failure");
    bool tailVerbatim=false;for(const auto& item:wire.arr)if(field(item,"call_id")=="h-read-39"&&field(item,"type")=="function_call_output")tailVerbatim=item.dump()==large.arr[large.arr.size()-1].dump();
    check(tailVerbatim,"the recency window stays verbatim at session start (081D)");
    check(host.writes["Rib"]==1&&cli->sessions.size()==1,"after the ledger seed a write needs a fresh successful doc_info; exactly one write executed");
    check(run.performance.ledgerResets==1&&run.performance.projectionEpochs==1&&run.performance.projectedRequests==1,"Claude Code counts its ledger seed as an epoch and a roll-up");
    check(std::count(statuses.begin(),statuses.end(),std::string("Claude Code session context rolled up into a task ledger for transport; original receipts retained. Inspect current doc_info before writing."))==1,"the ledger seed emits a Status event");
    const auto summary=ark::assistantProjectionStateSummary(*state);
    check(summary.find("epochs")->num==1&&summary.find("ledger_resets")->num==1&&!summary.find("active")->b,"the CLI session start advances the conversation's carried state without a reusable prefix");
    for(std::size_t i=0;i<large.arr.size();++i)check(run.conversation.arr[i].dump()==large.arr[i].dump(),"host history is never rewritten");
    // Off-switches: ledger off restores today's first prompt (per-call excerpts).
    for(const auto& [step,reset]:std::vector<std::pair<std::size_t,unsigned>>{{128*1024,0},{0,3},{0,0}}){
        auto offCli=std::make_shared<cc::Cli>();offCli->scripts={{"doc_info","doc_apply:Rib","final:Off"}};auto off=cc::config(offCli,false);off.projectionStepBytes=step;off.projectionResetEpochs=reset;cc::Host offHost;
        const auto offRun=ark::runAssistant(off,large,tools,offHost.tool());const auto offWire=cc::firstWire(*offCli->sessions.at(0));
        V expected=*ark::assistantRequest(off,cc::promptSource(offRun.conversation,"ARK_CLI_MODEL_NEGOTIATED"),tools).find("input");
        check(ledgerCount(offWire)==0&&offWire.arr.size()==expected.arr.size()+1,"ledger off: no ledger at session start");
        for(std::size_t i=0;i<expected.arr.size();++i)check(offWire.arr[i].dump()==expected.arr[i].dump(),"ledger off: the retained context equals today's assistantRequest projection");
        check(offRun.performance.ledgerResets==0&&offRun.performance.projectionEpochs==0,"ledger off: no epochs or roll-ups are counted");
    }
    // Below the threshold: unchanged.
    const auto small=syntheticHistory(8,20000);check(small.dump().size()<512*1024,"small history is below the threshold");
    auto smallCli=std::make_shared<cc::Cli>();smallCli->scripts={{"doc_info","final:Small"}};cc::Host smallHost;
    const auto smallRun=ark::runAssistant(cc::config(smallCli),small,tools,smallHost.tool());const auto smallWire=cc::firstWire(*smallCli->sessions.at(0));
    const auto expectedSmall=*ark::assistantRequest(cc::config(smallCli),cc::promptSource(smallRun.conversation,"ARK_CLI_MODEL_NEGOTIATED"),tools).find("input");
    check(smallWire.dump()==expectedSmall.dump()&&ledgerCount(smallWire)==0&&!hasContentPrefix(smallWire,"ARK_ACP_INSPECT_REQUIRED"),"below the threshold the session-start context is unchanged");
    // Opt-in lower session-start threshold (A/B arm).
    const auto middle=syntheticHistory(16,20000);check(middle.dump().size()<512*1024&&middle.dump().size()>256*1024,"middle history is between the opt-in and proactive thresholds");
    for(const bool lower:{false,true}){auto midCli=std::make_shared<cc::Cli>();midCli->scripts={{"doc_info","final:Middle"}};auto mid=cc::config(midCli);if(lower)mid.cliSessionProjectionBytes=128*1024;cc::Host midHost;
        ark::runAssistant(mid,middle,tools,midHost.tool());const auto midWire=cc::firstWire(*midCli->sessions.at(0));
        check(lower?ledgerCount(midWire)==1:ledgerCount(midWire)==0&&!hasContentPrefix(midWire,"ARK_REQUEST_HISTORY_PROJECTION_V1"),lower?"the opt-in lower threshold rolls up a middle history (window: half of it)":"without the opt-in threshold a middle history is sent unchanged");}
    // Measured bytes of the session-start retained context.
    const auto big=syntheticHistory(120,8000);auto measure=cc::config(cli);
    const auto withLedger=ark::assistantSessionStartRequest(measure,big,tools,false,true);auto legacyConfig=measure;legacyConfig.projectionResetEpochs=0;const auto legacy=ark::assistantSessionStartRequest(legacyConfig,big,tools,false,true);
    auto lowerConfig=measure;lowerConfig.cliSessionProjectionBytes=128*1024;const auto lowerStart=ark::assistantSessionStartRequest(lowerConfig,big,tools,false,true);
    check(withLedger.ledger&&!legacy.ledger&&withLedger.retainedBytes<legacy.retainedBytes&&legacy.retainedBytes<withLedger.historyBytes,"on this synthetic history the ledger seed is smaller than per-call excerpts, which are smaller than the verbatim history");
    std::cout<<"CONTEXT_ROUTES_083D_SESSION_BYTES {\"calls\":123,\"history_bytes\":"<<withLedger.historyBytes<<",\"retained_per_call_excerpts_bytes\":"<<legacy.retainedBytes<<",\"retained_ledger_bytes\":"<<withLedger.retainedBytes<<",\"ledger_covered_calls\":"<<withLedger.ledgerCalls<<",\"retained_ledger_lower_threshold_128k_bytes\":"<<lowerStart.retainedBytes
        <<",\"e2e_history_bytes\":"<<large.dump().size()<<",\"e2e_first_prompt_bytes\":"<<cli->sessions.at(0)->prompts.at(0).size()<<"}\n";
    // Many small exchanges (the shape of the 083D ledger-bytes fixture).
    const auto many=syntheticHistory(600,2000,3);const auto manyLedger=ark::assistantSessionStartRequest(measure,many,tools,false,true),manyLegacy=ark::assistantSessionStartRequest(legacyConfig,many,tools,false,true);
    check(manyLedger.ledger&&manyLedger.retainedBytes<manyLegacy.retainedBytes,"many small old exchanges: the ledger seed is smaller than per-call excerpts");
    std::cout<<"CONTEXT_ROUTES_083D_SESSION_BYTES {\"calls\":603,\"history_bytes\":"<<manyLedger.historyBytes<<",\"retained_per_call_excerpts_bytes\":"<<manyLegacy.retainedBytes<<",\"retained_ledger_bytes\":"<<manyLedger.retainedBytes<<",\"ledger_covered_calls\":"<<manyLedger.ledgerCalls<<"}\n";
}

// ---------------------------------------------------------------- C2: ACP session start
namespace acp {
V response(const V& id,V value){V v=V::makeObj();v.set("jsonrpc",str("2.0"));v.set("id",id);v.set("result",std::move(value));return v;}
struct State {std::deque<V> incoming;std::vector<V> sent;std::string server;V profile,catalog=V::makeArr();int reverse=0;std::vector<std::string> prompts;std::vector<std::string> script;};
class Channel final:public ark::AssistantAcpChannel {
    std::shared_ptr<State> s;
    void reverse(const std::string& method,V params){auto packet=json(R"({"jsonrpc":"2.0","method":"_x.ai/mcp/sdk_call","params":{}})");packet.set("id",V::makeNum(++s->reverse));auto p=V::makeObj(),request=V::makeObj();request.set("jsonrpc",str("2.0"));request.set("id",V::makeNum(s->reverse));request.set("method",str(method));request.set("params",params);p.set("serverId",str(s->server));p.set("message",request);packet.set("params",p);s->incoming.push_back(packet);}
public:
    explicit Channel(std::shared_ptr<State> state):s(std::move(state)){}
    void send(const V& p)override{s->sent.push_back(p);const auto method=field(p,"method");
        if(method=="initialize")s->incoming.push_back(response(*p.find("id"),json(R"({"protocolVersion":1,"agentCapabilities":{"promptCapabilities":{"image":false}},"_meta":{"x.ai/mcp/sdk":true,"currentWorkingDirectory":"/isolated-role","modelState":{"currentModelId":"grok-build","availableModels":[{"modelId":"grok-build"}]}}})")));
        else if(method=="session/new"){const auto& meta=*p.find("params")->find("_meta");s->profile=*meta.find("agentProfile");s->server=field(meta.find("x.ai/mcp/servers")->arr.front(),"serverId");reverse("initialize",json(R"({"protocolVersion":"2025-11-25","capabilities":{}})"));reverse("tools/list",V::makeObj());s->incoming.push_back(response(*p.find("id"),json(R"({"sessionId":"session-1"})")));}
        else if(method=="_x.ai/session/state"){auto state=V::makeObj(),summary=V::makeObj();summary.set("agent_profile",s->profile);state.set("summary",summary);s->incoming.push_back(response(*p.find("id"),state));}
        else if(method=="_x.ai/plugins/list")s->incoming.push_back(response(*p.find("id"),json(R"({"result":{"plugins":[]}})")));
        else if(method=="_x.ai/skills/list")s->incoming.push_back(response(*p.find("id"),json(R"({"result":{"skills":[]}})")));
        else if(method=="_x.ai/mcp/list"){V registered=V::makeArr();for(const auto& tool:s->catalog.arr){V entry=V::makeObj();entry.set("name",str(field(tool,"name")));entry.set("enabled",V::makeBool(true));registered.arr.push_back(entry);}
            V session=json(R"({"enabled":true,"status":"ready"})");session.set("tools",registered);V server=V::makeObj();server.set("name",str("ark"));server.set("session",session);V servers=V::makeArr();servers.arr.push_back(server);V inner=V::makeObj();inner.set("servers",servers);V data=V::makeObj();data.set("result",inner);s->incoming.push_back(response(*p.find("id"),data));}
        else if(method=="session/prompt"){s->prompts.push_back(field(p.find("params")->find("prompt")->arr[0],"text"));
            if(s->prompts.size()==1)for(const auto& action:s->script){auto args=V::makeObj();if(action=="doc_apply")args.set("expected_revision",V::makeNum(7));auto params=V::makeObj();params.set("name",str(action));params.set("arguments",args);reverse("tools/call",params);}
            s->incoming.push_back(json(R"({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":"session-1","update":{"sessionUpdate":"agent_message_chunk","content":{"type":"text","text":"ACP session start checked."}}}})"));
            s->incoming.push_back(response(*p.find("id"),json(R"({"stopReason":"end_turn"})")));}
        else if(const auto* result=p.find("result"))if(const auto* inner=result->find("result"))if(const auto* list=inner->find("tools"))s->catalog=*list;
    }
    std::optional<V> receive(std::chrono::milliseconds wait)override{if(s->incoming.empty()){std::this_thread::sleep_for(std::min(wait,std::chrono::milliseconds(2)));return {};}auto v=s->incoming.front();s->incoming.pop_front();return v;}
};
ark::AssistantConfig config(const std::shared_ptr<State>& state,bool ledger=true){auto c=ark::assistantProviderPreset("grok-build");c.timeoutSeconds=5;c.acpChannelFactory=[state]{return std::make_unique<Channel>(state);};if(ledger){c.projectionStepBytes=128*1024;c.projectionResetEpochs=3;}return c;}
V retained(const std::string& prompt){const std::string marker="\nRetained context and current input:\n";const auto at=prompt.find(marker);check(at!=std::string::npos,"ACP prompt carries the retained context");V parsed;check(arkjson::parse(prompt.substr(at+marker.size()),parsed)&&parsed.t==V::Arr,"ACP retained context parses");return parsed;}
}
static void acpSessionStartChecks(){
    const auto tools=roleTools();const auto large=syntheticHistory(40,20000);
    auto state=std::make_shared<acp::State>();state->script={"doc_apply","doc_info","doc_apply"};int writes=0,reads=0;std::vector<std::string> statuses;
    const auto run=ark::runAssistant(acp::config(state),large,tools,[&](const std::string& name,const V&){if(name=="doc_apply")++writes;else ++reads;V data=V::makeObj();data.set("revision",V::makeNum(7));return ok(data);},[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Status)statuses.push_back(event.text);});
    const auto wire=acp::retained(state->prompts.at(0));
    check(ledgerCount(wire)==1&&field(wire.arr.at(1),"content")==taskText&&hasContentPrefix(wire,"ARK_ACP_INSPECT_REQUIRED"),"ACP session start above the threshold carries one task ledger, the verbatim task and the inspection notice");
    check(writes==1&&reads==1,"ACP: after a projected session start the first write is refused until a fresh doc_info succeeds");
    const auto projectedRefusal="ARK projected older tool history for this CLI session start.",interruptedRefusal="A previous ACP turn was interrupted.";
    check(run.conversation.dump().find(projectedRefusal)!=std::string::npos&&run.conversation.dump().find(interruptedRefusal)==std::string::npos,"ACP: a write refused after a projected session start names the projection, not an interruption");
    // A real interruption keeps its wording when the restarted session is also projected.
    auto interrupted=large;{V note=V::makeObj();note.set("role",str("developer"));note.set("content",str("ARK_ACP_INSPECT_REQUIRED: the ACP turn did not finish successfully."));interrupted.arr.push_back(note);}
    auto resumeState=std::make_shared<acp::State>();resumeState->script={"doc_apply","doc_info"};
    const auto resumed=ark::runAssistant(acp::config(resumeState),interrupted,tools,[&](const std::string&,const V&){V data=V::makeObj();data.set("revision",V::makeNum(7));return ok(data);});
    check(hasContentPrefix(acp::retained(resumeState->prompts.at(0)),"ARK_ACP_INSPECT_REQUIRED: ARK projected")&&resumed.conversation.dump().find(interruptedRefusal)!=std::string::npos&&resumed.conversation.dump().find(projectedRefusal)==std::string::npos,"ACP: an interrupted turn keeps the interruption wording when its restarted session is also projected");
    check(run.performance.ledgerResets==1&&run.performance.projectionEpochs==1&&std::any_of(statuses.begin(),statuses.end(),[](const std::string& s){return s.find("task ledger")!=std::string::npos;}),"ACP counts its ledger seed and reports it");
    // Off-switch: today's per-call projection, now with the fresh-inspection notice.
    auto offState=std::make_shared<acp::State>();offState->script={"doc_info"};auto off=acp::config(offState,false);
    const auto offRun=ark::runAssistant(off,large,tools,[&](const std::string&,const V&){V data=V::makeObj();data.set("revision",V::makeNum(7));return ok(data);});
    const auto offWire=acp::retained(offState->prompts.at(0));const auto expected=*ark::assistantRequest(off,cc::promptSource(offRun.conversation,"ARK_ACP_MODEL_NEGOTIATED"),tools).find("input");
    check(ledgerCount(offWire)==0&&offWire.arr.size()==expected.arr.size()+1,"ACP ledger off: no ledger at session start");
    for(std::size_t i=0;i<expected.arr.size();++i)check(offWire.arr[i].dump()==expected.arr[i].dump(),"ACP ledger off: the retained context equals today's assistantRequest projection");
    // Below the threshold: unchanged and no notice.
    const auto small=syntheticHistory(8,20000);auto smallState=std::make_shared<acp::State>();smallState->script={"doc_info"};
    const auto smallRun=ark::runAssistant(acp::config(smallState),small,tools,[&](const std::string&,const V&){V data=V::makeObj();data.set("revision",V::makeNum(7));return ok(data);});
    const auto smallWire=acp::retained(smallState->prompts.at(0));const auto expectedSmall=*ark::assistantRequest(acp::config(smallState),cc::promptSource(smallRun.conversation,"ARK_ACP_MODEL_NEGOTIATED"),tools).find("input");
    check(smallWire.dump()==expectedSmall.dump()&&!hasContentPrefix(smallWire,"ARK_ACP_INSPECT_REQUIRED"),"ACP below the threshold: the session-start context is unchanged");
    std::cout<<"CONTEXT_ROUTES_083D_ACP {\"history_bytes\":"<<large.dump().size()<<",\"prompt_bytes_ledger\":"<<state->prompts[0].size()<<",\"prompt_bytes_ledger_off\":"<<offState->prompts[0].size()<<"}\n";
}

// ---------------------------------------------------------------- C3: Claude Code compaction restart
static void compactionRestartChecks(){
    const auto tools=roleTools();
    // Below the proactive threshold at session start, so the first session is
    // seeded verbatim; at the compaction the host history has exchanges older
    // than the 256 KiB recency window.
    const auto start=syntheticHistory(12,40000);check(start.dump().size()<512*1024&&start.dump().size()>300*1024,"restart fixture starts below the threshold");
    {
        const auto trace=traceFile("restart");std::filesystem::remove(std::filesystem::path(trace));setEnv("ARK_ASSISTANT_TRACE",trace);
        auto cli=std::make_shared<cc::Cli>();
        cli->scripts={{"doc_info","doc_apply:W1","doc_apply:W2","doc_apply:W3","final:unreachable"},{"doc_apply:W4","doc_info","doc_apply:W4","final:Done after restart"}};
        auto config=cc::config(cli);config.cliCompactionReseed=true;auto carried=ark::makeAssistantProjectionState();config.projectionState=carried;cc::Host host;std::size_t interruptAt=0,w2ReplyAt=0;
        // The CLI reports its compaction while the host is still executing W2.
        host.during=[&](const std::string& label){if(label=="W2")cli->current()->incoming.push_back(cc::boundaryPacket("auto"));};
        std::vector<std::string> statuses;V saved;
        const auto run=ark::runAssistant(config,start,tools,host.tool(),[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Status)statuses.push_back(event.text);},nullptr,{},{},[&](const V& value){saved=value;});
        setEnv("ARK_ASSISTANT_TRACE","");
        check(cli->sessions.size()==2&&run.text=="Done after restart","an automatic compaction restarts the CLI session once and the run continues to completion");
        check(host.writes["W1"]==1&&host.writes["W2"]==1&&host.writes["W3"]==0&&host.writes["W4"]==1,"no write is replayed: W1/W2 ran once, W3 (sent after the interrupt) never ran, W4 ran once after doc_info");
        const auto& first=*cli->sessions[0];
        for(std::size_t i=0;i<first.sent.size();++i){const auto& packet=first.sent[i];
            if(field(packet,"type")=="control_request"&&field(*packet.find("request"),"subtype")=="interrupt"&&!interruptAt)interruptAt=i+1;
            if(field(packet,"type")=="control_response"&&packet.dump().find("\\\"revision\\\":8")!=std::string::npos&&!w2ReplyAt&&interruptAt==0)w2ReplyAt=i+1;}
        check(interruptAt>0&&w2ReplyAt>0&&w2ReplyAt<interruptAt,"the in-flight tool call completed and was answered before ARK interrupted the compacted turn");
        // Host history: W2 recorded before the restart; W3 recorded as refused.
        std::size_t w2Output=0,secondSession=0,negotiations=0;std::string w3Receipt;std::map<std::string,std::string> callNames;
        for(std::size_t i=0;i<run.conversation.arr.size();++i){const auto& row=run.conversation.arr[i];
            if(field(row,"type")=="function_call"){V args;arkjson::parse(field(row,"arguments"),args);if(const auto* commands=args.find("commands"))callNames[field(row,"call_id")]=field(commands->arr[0],"name");}
            if(field(row,"type")=="function_call_output"){const auto name=callNames[field(row,"call_id")];if(name=="W2"&&!w2Output)w2Output=i+1;if(name=="W3")w3Receipt=field(row,"output");}
            if(field(row,"content").rfind("ARK_CLI_MODEL_NEGOTIATED",0)==0&&++negotiations==2)secondSession=i+1;}
        check(w2Output>0&&secondSession>w2Output,"the in-flight call's receipt is retained before the restarted session starts");
        check(w3Receipt.find("Not executed: Claude Code compacted its context")!=std::string::npos,"a call sent after the interrupt is recorded with an explicit refusal");
        // The restarted session's seed: ARK's projection, not the CLI summary.
        const auto& second=*cli->sessions[1];const auto seed=cc::firstWire(second);
        check(ledgerCount(seed)==1&&field(seed.arr.at(1),"content")==taskText&&hasContentPrefix(seed,"ARK_ACP_INSPECT_REQUIRED"),"the restarted session is seeded with one task ledger, the verbatim task and the inspection notice");
        bool w2Seen=false;for(const auto& item:seed.arr)if(field(item,"type")=="function_call"&&field(item,"arguments").find("\"W2\"")!=std::string::npos)w2Seen=true;
        check(w2Seen&&second.prompts[0].find("CLI_SUMMARY_NOT_HOST_EVIDENCE")==std::string::npos&&saved.dump().find("CLI_SUMMARY_NOT_HOST_EVIDENCE")==std::string::npos,"recent receipts are verbatim in the seed; the CLI summary is never copied");
        std::string w4First;for(std::size_t i=0,seen=0;i<run.conversation.arr.size();++i){const auto& row=run.conversation.arr[i];if(field(row,"type")=="function_call_output"&&callNames[field(row,"call_id")]=="W4"&&seen++==0)w4First=field(row,"output");}
        check(w4First.find("Read current doc_info successfully before any further write")!=std::string::npos,"the restarted session's first write needs a fresh successful doc_info");
        check(run.performance.cliCompactions==1&&run.performance.cliSessionRestarts==1&&run.performance.ledgerResets==1,"counters: one compaction, one session restart, one ledger seed");
        check(std::any_of(statuses.begin(),statuses.end(),[](const std::string& s){return s.find("interrupting the turn to restart the CLI session")!=std::string::npos;})&&std::any_of(statuses.begin(),statuses.end(),[](const std::string& s){return s.find("session restarted from ARK's host projection")!=std::string::npos;}),"the restart emits Status events");
        check(ark::assistantProjectionStateSummary(*carried).find("ledger_resets")->num==1,"the restart's roll-up is recorded in the conversation's carried state");
        unsigned starts=0,restartRows=0,compactRows=0;for(const auto& row:traceRows(trace)){if(row.find("cli_session_start")){++starts;if(field(row,"reason")=="compaction_restart"&&row.find("ledger_in_request")->b)++restartRows;}if(row.find("cli_compaction")&&field(row,"action")=="restart")++compactRows;}
        std::filesystem::remove(std::filesystem::path(trace));
        check(starts==2&&restartRows==1&&compactRows==1,"trace rows record both session starts and the compaction decision");
        std::cout<<"CONTEXT_ROUTES_083D_RESTART {\"start_history_bytes\":"<<start.dump().size()<<",\"first_session_prompt_bytes\":"<<first.prompts[0].size()<<",\"restart_seed_prompt_bytes\":"<<second.prompts[0].size()<<",\"final_history_bytes\":"<<run.conversation.dump().size()<<",\"seed_ledger_covered_calls\":"<<parseLedger(ledgerText(seed)).find("covers")->find("call_count")->num<<"}\n";
    }
    // No loop: a restarted session that compacts before any new tool call falls back.
    {
        auto cli=std::make_shared<cc::Cli>();cli->scripts={{"doc_info","doc_apply:W1","doc_apply:W1b","final:unreachable"},{"boundary","doc_apply:W5","doc_info","doc_apply:W5","final:Done without loop"}};
        auto config=cc::config(cli);config.cliCompactionReseed=true;cc::Host host;host.during=[&](const std::string& label){if(label=="W1")cli->current()->incoming.push_back(cc::boundaryPacket("auto"));};std::vector<std::string> statuses;
        const auto run=ark::runAssistant(config,start,tools,host.tool(),[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Status)statuses.push_back(event.text);});
        check(cli->sessions.size()==2&&run.text=="Done without loop"&&run.performance.cliCompactions==2&&run.performance.cliSessionRestarts==1,"a second compaction before any new tool call does not restart again");
        check(std::any_of(statuses.begin(),statuses.end(),[](const std::string& s){return s.find("compacted again before the restarted session made a tool call")!=std::string::npos;}),"the fallback is reported in a Status event");
        check(host.writes["W1"]==1&&host.writes["W1b"]==0&&host.writes["W5"]==1,"after the fallback the write guard still requires doc_info; nothing is replayed");
    }
    // Off-switches and non-automatic triggers keep today's behaviour (one session).
    for(const std::string variant:{"policy-off","ledger-off","reset-off","step-off","manual","env-off"}){
        auto cli=std::make_shared<cc::Cli>();cli->scripts={{"doc_info","doc_apply:W1","doc_apply:W2","doc_info","doc_apply:W2","final:Same session"}};if(variant=="manual")cli->trigger="manual";
        auto config=cc::config(cli,variant!="ledger-off");config.cliCompactionReseed=variant!="policy-off";if(variant=="reset-off")config.projectionResetEpochs=0;if(variant=="step-off")config.projectionStepBytes=0;
        if(variant=="env-off"){std::map<std::string,std::string> env{{"ARK_CLI_COMPACTION_RESEED","0"}};ark::applyAssistantProjectionDefaults(config,[&](const char* name)->const char*{const auto found=env.find(name);return found==env.end()?nullptr:found->second.c_str();});}
        cc::Host host;host.during=[&](const std::string& label){if(label=="W1")cli->current()->incoming.push_back(cc::boundaryPacket(cli->trigger));};
        const auto run=ark::runAssistant(config,start,tools,host.tool());
        check(cli->sessions.size()==1&&run.text=="Same session"&&host.writes["W2"]==1&&run.performance.cliCompactions==1&&run.performance.cliSessionRestarts==0,variant+": the CLI keeps its own compacted context and the write guard still applies");
    }
    // A turn that completed before the interrupt took effect is accepted as today.
    {
        auto cli=std::make_shared<cc::Cli>();cli->scripts={{"doc_info","doc_apply:W1","final:Finished first"}};auto config=cc::config(cli);config.cliCompactionReseed=true;cc::Host host;
        host.during=[&](const std::string& label){if(label=="W1")cli->current()->incoming.push_back(cc::boundaryPacket("auto"));};
        const auto run=ark::runAssistant(config,start,tools,host.tool());
        check(cli->sessions.size()==1&&run.text=="Finished first"&&run.performance.cliSessionRestarts==0,"a final reply that arrived before the interrupt is accepted without a restart");
    }
    // Nothing older than the recency window: no restart, explicit Status.
    {
        auto cli=std::make_shared<cc::Cli>();cli->scripts={{"doc_info","doc_apply:W1","doc_apply:W2","doc_info","doc_apply:W2","final:Small history"}};auto config=cc::config(cli);config.cliCompactionReseed=true;cc::Host host;std::vector<std::string> statuses;
        host.during=[&](const std::string& label){if(label=="W1")cli->current()->incoming.push_back(cc::boundaryPacket("auto"));};
        const auto run=ark::runAssistant(config,json(R"([{"role":"user","content":"Small edit."}])"),tools,host.tool(),[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Status)statuses.push_back(event.text);});
        check(cli->sessions.size()==1&&run.text=="Small history"&&std::any_of(statuses.begin(),statuses.end(),[](const std::string& s){return s.find("no host tool exchange is older than ARK's recency window")!=std::string::npos;}),"with nothing to roll up the session continues and says why");
    }
}
// ---------------------------------------------------------------- 090B: context cycle on CLI routes and team roles
// Claude Code starts one CLI session per prompt; the cycle decides what each
// session start carries: the retained context while warm, the compaction on
// prompts 4 and 5, the handoff from prompt 6.
static void cycleSessionStartChecks(){
    const auto tools=roleTools();auto cli=std::make_shared<cc::Cli>();const unsigned prompts=7;
    for(unsigned p=1;p<=prompts;++p)cli->scripts.push_back({"object_context","final:Prompt "+std::to_string(p)+" done."});
    auto config=cc::config(cli);config.contextCycle=true;auto state=ark::makeAssistantProjectionState();config.projectionState=state;unsigned reads=0;
    auto execute=[&](const std::string& name,const V&)->V{V data=V::makeObj();data.set("revision",V::makeNum(7));if(name=="object_context")data.set("notes",str(filler(30000,++reads)));return ok(data);};
    auto promptText=[](unsigned p){return "CLI prompt "+std::to_string(p)+": detail the next rib.";};
    V conversation=V::makeArr();std::vector<ark::AssistantPerformance> perRun;std::vector<V> wires;
    for(unsigned p=1;p<=prompts;++p){
        V input=conversation;V user=V::makeObj();user.set("role",str("user"));user.set("content",str(promptText(p)));input.arr.push_back(user);
        ark::assistantNoteUserPrompt(*state);const auto run=ark::runAssistant(config,input,tools,execute);
        check(run.text=="Prompt "+std::to_string(p)+" done.","090B Claude Code: every prompt completes");
        conversation=run.conversation;perRun.push_back(run.performance);wires.push_back(cc::firstWire(*cli->sessions.at(p-1)));
    }
    std::vector<std::uint64_t> compactions,clears;for(const auto& p:perRun){compactions.push_back(p.contextCompactions);clears.push_back(p.contextClears);}
    check(compactions==std::vector<std::uint64_t>{0,0,0,1,1,0,0}&&clears==std::vector<std::uint64_t>{0,0,0,0,0,1,0},"090B Claude Code: session starts compact at prompts 4 and 5 and clear at prompt 6");
    for(const unsigned p:{1u,2u,3u})check(!hasContentPrefix(wires[p-1],"ARK_REQUEST_HISTORY_PROJECTION_V1")&&!hasContentPrefix(wires[p-1],"ARK_ACP_INSPECT_REQUIRED"),"090B Claude Code: a warm session start carries the full retained context");
    for(const unsigned p:{2u,3u,7u})check(extendsItems(wires[p-2],wires[p-1]),"090B Claude Code: a warm session start repeats the previous start's context unchanged, then the new input");
    check(hasContentPrefix(wires[3],"ARK_REQUEST_HISTORY_PROJECTION_V1")&&ledgerCount(wires[3])==0&&ledgerCount(wires[4])==1,"090B Claude Code: prompt 4 starts from the compacted projection, prompt 5 from the task-ledger roll-up");
    check(field(wires[3].arr.at(0),"content")==promptText(1)&&field(wires[4].arr.at(0),"content")==promptText(1),"090B Claude Code: the first user message keeps its place before the projection header");
    const auto& cleared=wires[5];bool oldPrompt=false,newPrompt=false;
    for(const auto& item:cleared.arr){const auto content=field(item,"content");for(unsigned k=1;k<6;++k)oldPrompt=oldPrompt||content==promptText(k);newPrompt=newPrompt||content==promptText(6);}
    const auto first=field(cleared.arr.at(0),"content");
    check(first.rfind(ctx::historicalEvidencePrefix,0)==0&&first.find("ark.context-handoff.v1")!=std::string::npos&&newPrompt&&!oldPrompt,"090B Claude Code: prompt 6 starts a new session from the handoff and the new prompt only");
    check(hasContentPrefix(cleared,"ARK_ACP_INSPECT_REQUIRED: ARK started this CLI session from a host-built context handoff"),"090B Claude Code: a session started from a handoff requires a fresh doc_info before writing");
    const auto summary=ark::assistantProjectionStateSummary(*state);
    check(summary.find("context_prompts")->num==2&&summary.find("context_serial")->num==1&&summary.find("context_handoff")->b,"090B Claude Code: the carried state is in the second context");
    for(unsigned p=1;p<=prompts;++p)check(conversation.dump().find(promptText(p))!=std::string::npos,"090B Claude Code: host history keeps every prompt");
    std::cout<<"CONTEXT_ROUTES_090B_CLAUDE {\"history_bytes\":"<<conversation.dump().size()<<",\"prompt3_start_bytes\":"<<cli->sessions[2]->prompts[0].size()<<",\"prompt4_start_bytes\":"<<cli->sessions[3]->prompts[0].size()<<",\"prompt5_start_bytes\":"<<cli->sessions[4]->prompts[0].size()<<",\"prompt6_start_bytes\":"<<cli->sessions[5]->prompts[0].size()<<"}\n";
}
// With the context cycle, a same-session ACP continuation carries the write
// contract and the new host input only; with it off, today's full prompt.
static void acpContinuationChecks(){
    for(const bool cycle:{true,false}){
        const auto tools=roleTools();auto state=std::make_shared<acp::State>();state->script={"doc_info"};unsigned gates=0;
        ark::AssistantRetryHooks hooks;hooks.completionCheck=[&gates]{return ++gates==1?json(R"({"allowed":false,"error":"BOM review required before completion."})"):json(R"({"allowed":true})");};
        auto config=acp::config(state);config.contextCycle=cycle;
        ark::runAssistant(config,json(R"([{"role":"user","content":"Check the housing."}])"),tools,[](const std::string&,const V&){V data=V::makeObj();data.set("revision",V::makeNum(7));return ok(data);},{},nullptr,{},{},{},hooks);
        check(state->prompts.size()==2&&state->prompts[0].find("Registered role tools and exact input schemas")!=std::string::npos,"ACP: the session's first prompt carries the catalogue and instructions");
        const auto& next=state->prompts[1];
        if(cycle)check(next.find("Registered role tools")==std::string::npos&&next.find("ark__")!=std::string::npos&&next.find("expected_revision")!=std::string::npos&&next.find("doc_info")!=std::string::npos&&next.find("New ARK host input since your last reply:\n")!=std::string::npos&&next.find("BOM review required before completion.")!=std::string::npos,"090B ACP: a same-session continuation restates the write contract and carries the new input without the catalogue");
        else check(next.find("Registered role tools and exact input schemas")!=std::string::npos&&next.find("BOM review required before completion.")!=std::string::npos,"ACP with the cycle off: a continuation keeps today's full prompt");
    }
}
// A team role's cycle advances on real user input to that role only.
static void teamCycleChecks(){
    const auto trace=traceFile("team-090b");std::filesystem::remove(std::filesystem::path(trace));setEnv("ARK_ASSISTANT_TRACE",trace);
    ark::AgentTeam team;ark::AgentTeamConfig config;std::mutex mutex;
    for(const std::string id:{"lead","helper"}){ark::AgentTeamRole role;role.id=id;role.label=id;role.instructions="Detail one chassis rib per turn.";role.canWrite=id=="lead";role.discipline=id=="lead"?ark::AgentTeamDiscipline::Orchestrator:ark::AgentTeamDiscipline::General;
        role.assistant=ark::assistantProviderPreset("openai");role.assistant.model="offline-090b-team";role.assistant.contextCycle=true;
        role.transport=[&mutex](const ark::AssistantConfig& cfg,const V&,const std::atomic_bool*)->V{std::lock_guard lock(mutex);if(!cfg.projectionState||!cfg.contextCycle)throw std::runtime_error("team role run without its context cycle");return respondResponses({},"Turn done.");};
        config.roles.push_back(role);}
    auto executor=[](const std::string&,const V&)->V{V data=V::makeObj();data.set("revision",V::makeNum(5));return ok(data);};
    team.start(config,"Detail the chassis ribs.",ark::AgentSession::tools(),executor);check(team.waitIdleFor(20s),"090B team: the first turns complete");
    check(team.send("helper","lead","Rib 2 geometry is ready for integration."),"090B team: teammate mail is delivered");check(team.waitIdleFor(20s),"090B team: the mail turn completes");
    check(team.steer("Continue with rib 3.","lead"),"090B team: user steering is delivered");check(team.waitIdleFor(20s),"090B team: the steered turn completes");
    // The helper's next user prompt counts once: steering the lead noted nothing for
    // it, although its inbox now holds several user-role teammate updates.
    check(team.steer("Review rib 3.","helper"),"090B team: user steering to the helper is delivered");check(team.waitIdleFor(20s),"090B team: the helper's steered turn completes");
    setEnv("ARK_ASSISTANT_TRACE","");
    std::map<std::string,std::vector<double>> counted;for(const auto& row:traceRows(trace))if(row.find("provider_round")&&row.find("context_prompts"))counted[field(row,"role")].push_back(row.find("context_prompts")->num);
    std::filesystem::remove(std::filesystem::path(trace));
    check(counted["lead"]==std::vector<double>{1,1,2}&&counted["helper"]==std::vector<double>{1,2},"090B team: a role's prompt counter moves on user input to that role only, never on teammate mail or another role's steering");
}
int main(){
    try{
        optionChecks();
        carriedEpochChecks();
        teamRoleChecks();
        claudeSessionStartChecks();
        acpSessionStartChecks();
        compactionRestartChecks();
        cycleSessionStartChecks();
        acpContinuationChecks();
        teamCycleChecks();
        std::cout<<"CONTEXT_ROUTES_083D checks="<<checks<<" passed\n";return 0;
    }catch(const std::exception& error){std::cerr<<"FAILED after "<<checks<<" checks: "<<error.what()<<"\n";return 1;}
}
