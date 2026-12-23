// 083D (A.03 / D.02): preloaded packs give each shared section once, and an
// in-app on-demand guide carries only what the role's pack does not already
// hold. Lossless means every key/value of the full guide is reconstructable
// from the pack, the provider instructions and the delta receipt.
#include "ark/assistant.hpp"
#include "ark/assistant_connectors.hpp"
#include "ark/assistant_onboarding.hpp"
#include "ark/agent.hpp"
#include "ark/agent_team.hpp"
#include "ark/onboarding.hpp"
#include "../src/assistant_context.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
using V=arkjson::Value;
namespace {
unsigned checks=0;
void check(bool ok,const std::string& why){++checks;if(!ok)throw std::runtime_error(why);}
V parse(const std::string& text){V value;if(!arkjson::parse(text,value))throw std::runtime_error("Invalid JSON fixture");return value;}
const V& at(const V& value,const char* key){const auto* found=value.find(key);if(!found)throw std::runtime_error(std::string("Missing ")+key);return *found;}
std::string str(const V& value,const char* key){const auto* found=value.find(key);return found?found->asStr():"";}
void strip(V& value){if(value.t==V::Obj){value.obj.erase(std::remove_if(value.obj.begin(),value.obj.end(),[](const auto& entry){return entry.first=="expected_revision";}),value.obj.end());for(auto& entry:value.obj)strip(entry.second);}else if(value.t==V::Arr)for(auto& item:value.arr)strip(item);}
V stripped(V value){strip(value);return value;}
V guideArgs(const std::string& topic){V args=V::makeObj();args.set("topic",V::makeStr(topic));args.set("detail",V::makeStr("guide"));return args;}
const std::set<std::string> identityKeys={"product","name","tagline","version","iteration_code","units","workflow","available_topics","boundaries","capabilities","component_reuse"};
const char* marker="ARK_PREBAKED_GUIDE_V1\n";
// The five Studio role packs: viewer.cpp teamRoleOnboardingPack and the single agent.
struct Role{std::string name;std::vector<std::string> topics;std::string pack;};
std::vector<Role> roles(){return {
    {"single",{"overview","form","sketch","solids"},ark::agentInteractiveOnboardingPack()},
    {"designer",{"overview","form","sketch","solids"},ark::agentAuthoringOnboardingPack()},
    {"lead",{"overview","form","sketch","solids","assembly"},ark::agentOnboardingPack({"overview","form","sketch","solids","assembly"})},
    {"physics",{"overview","physics"},ark::agentOnboardingPack({"overview","physics"})},
    {"parametric",{"overview","programs"},ark::agentOnboardingPack({"overview","programs"})}};}
// The 082D pack shape, rebuilt from the same guides, for before/after bytes only.
std::size_t legacyPackBytes(const std::vector<std::string>& topics){
    ark::AgentSession empty;V pack=V::makeObj();pack.set("authority",V::makeStr("Static ARK tool documentation from this build, already loaded for this conversation. Reuse it across parts. This is not document state: call doc_info for the current revision before writes. Examples omit expected_revision; supply the observed current value, never zero by assumption. Only request agent_onboard for a topic not covered here."));
    V guides=V::makeArr();for(const auto& topic:topics){V guide=ark::agentOnboard(empty,guideArgs(topic));guide.obj.erase(std::remove_if(guide.obj.begin(),guide.obj.end(),[&](const auto& entry){return entry.first=="document"||(topic!="overview"&&identityKeys.count(entry.first));}),guide.obj.end());strip(guide);guides.arr.push_back(std::move(guide));}
    pack.set("topics",guides);return pack.dump().size()+std::string(marker).size();
}
std::vector<std::string> allTopics(){ark::AgentSession empty;const auto overview=ark::agentOnboard(empty,guideArgs("overview"));std::vector<std::string> out;for(const auto& topic:at(overview,"available_topics").arr)out.push_back(topic.str);check(out.size()==46,"fixture: overview lists every guide topic");return out;}

// A.1/A.2: no repeated value remains, nothing is lost or invented.
void packShape(const Role& role){
    V pack=parse(role.pack);const auto& topics=at(pack,"topics").arr;check(topics.size()==role.topics.size(),role.name+": pack topic count changed");
    for(std::size_t i=0;i<topics.size();++i)check(str(topics[i],"topic")==role.topics[i],role.name+": pack topic order changed");
    const auto authority=str(pack,"authority");for(const char* token:{"first topic that lists it","applies to every loaded topic","design_start is omitted","provider instructions","shared_sections_omitted","expected_revision"})check(authority.find(token)!=std::string::npos,role.name+": authority lacks "+token);
    check(role.pack.find("\"expected_revision\":")==std::string::npos,role.name+": pack bakes a revision");
    check(role.pack.find("The first concept is a checkpoint")==std::string::npos,role.name+": pack repeats the design-brief policy");
    if(role.name=="single")check(str(pack,"interaction").find("needs_input:")!=std::string::npos,"single-agent interaction note lost");
    ark::AgentSession empty;
    for(std::size_t i=0;i<topics.size();++i){const auto& guide=topics[i];check(!guide.find("document")&&!guide.find("design_start"),role.name+": pack carries live state or design_start");
        for(const auto& entry:guide.obj){if(entry.first=="topic")continue;
            for(std::size_t j=0;j<i;++j)if(const auto* earlier=topics[j].find(entry.first.c_str()))check(earlier->dump()!=entry.second.dump(),role.name+": "+role.topics[i]+"."+entry.first+" repeats "+role.topics[j]);}
        V full=stripped(ark::agentOnboard(empty,guideArgs(role.topics[i])));
        for(const auto& entry:guide.obj){const auto* source=full.find(entry.first.c_str());check(source&&source->dump()==entry.second.dump(),role.name+": pack invents or alters "+role.topics[i]+"."+entry.first);}
        for(const auto& entry:full.obj){const auto bytes=entry.second.dump();
            if(entry.first=="design_start"){check(entry.second.str==ark::agentDesignBriefPolicy(),"design_start is no longer the instruction policy");continue;}
            if(role.topics[i]!="overview"&&identityKeys.count(entry.first)){const auto* overview=str(topics[0],"topic")=="overview"?topics[0].find(entry.first.c_str()):nullptr;check(overview&&overview->dump()==bytes,role.name+": identity strip loses "+role.topics[i]+"."+entry.first);continue;}
            bool given=false;for(std::size_t j=0;j<=i&&!given;++j)if(const auto* value=topics[j].find(entry.first.c_str()))given=value->dump()==bytes;
            check(given,role.name+": pack loses "+role.topics[i]+"."+entry.first);}
    }
}

struct Bytes{std::size_t full=0,delta=0;};
// A.3: every topic, every role pack; the union reconstructs the full guide.
Bytes deltaLossless(const Role& role,std::map<std::string,Bytes>* perTopic){
    V pack=parse(role.pack);const auto& topics=at(pack,"topics").arr;Bytes total;ark::AgentSession session;
    for(const auto& topic:allTopics()){
        const auto args=guideArgs(topic);const auto receipt=session.call("agent_onboard",args);check(!at(receipt,"isError").b,"guide rejected: "+topic);
        const auto delta=ark::assistantOnboardingDelta083D("agent_onboard",args,receipt,role.pack);
        const auto& full=at(receipt,"structuredContent");
        const bool applies=topic!="commands"&&std::find(role.topics.begin(),role.topics.end(),topic)==role.topics.end();
        if(!applies){check(delta.dump()==receipt.dump(),role.name+": preloaded/unidentified topic changed: "+topic);continue;}
        const auto& data=at(delta,"structuredContent");
        check(at(delta,"content").arr.size()==1&&str(at(delta,"content").arr[0],"text")==data.dump(),role.name+": MCP text no longer mirrors structuredContent: "+topic);
        for(const char* key:{"product","version","iteration_code","topic","detail","document_state_included"})check(data.find(key)&&data.find(key)->dump()==at(full,key).dump(),role.name+": identity field lost: "+topic+"."+key);
        check(ark::assistant_context::staticGuide(args,delta),role.name+": delta is no longer a retained static guide: "+topic);
        const auto& omitted=at(data,"shared_sections_omitted");check(str(omitted,"location")=="ARK_PREBAKED_GUIDE_V1 developer message",role.name+": marker lacks location");
        std::map<std::string,std::string> listed;
        if(const auto* keys=omitted.find("keys"))for(const auto& [source,names]:keys->obj){check(std::find(role.topics.begin(),role.topics.end(),source)!=role.topics.end(),role.name+": marker names a topic outside the pack");for(const auto& name:names.arr)check(listed.emplace(name.str,source).second,role.name+": key listed twice");}
        if(const auto* names=omitted.find("provider_instructions"))for(const auto& name:names->arr)check(listed.emplace(name.str,"").second,role.name+": key listed twice");
        check(!listed.empty(),role.name+": marker without omitted keys: "+topic);
        for(const auto& entry:full.obj){
            if(const auto* kept=data.find(entry.first.c_str())){check(kept->dump()==entry.second.dump(),role.name+": delta alters "+topic+"."+entry.first);continue;}
            const auto found=listed.find(entry.first);check(found!=listed.end(),role.name+": "+topic+"."+entry.first+" dropped without being named");
            if(found->second.empty()){check(entry.first=="design_start"&&entry.second.str==ark::agentDesignBriefPolicy(),role.name+": instruction omission is not the policy");continue;}
            const V* source=nullptr;for(const auto& guide:topics)if(str(guide,"topic")==found->second)source=guide.find(entry.first.c_str());
            check(source&&source->dump()==stripped(entry.second).dump(),role.name+": named pack section differs: "+topic+"."+entry.first);
        }
        for(const auto& entry:data.obj)if(entry.first!="shared_sections_omitted")check(full.find(entry.first.c_str()),role.name+": delta invents "+entry.first);
        for(const auto& [key,source]:listed)check(full.find(key.c_str())&&!data.find(key.c_str()),role.name+": marker names a key that was not omitted: "+key);
        total.full+=full.dump().size();total.delta+=data.dump().size();if(perTopic)(*perTopic)[topic]={full.dump().size(),data.dump().size()};
    }
    return total;
}

// query_batch rows: only rows that match their query and select no fields.
void batchRows(const std::string& pack){
    ark::AgentSession session;
    const auto args=parse(R"({"queries":[{"tool":"agent_onboard","args":{"topic":"containers","detail":"guide"}},{"tool":"agent_onboard","args":{"topic":"physics","detail":"guide"},"fields":["topic","rules"]},{"tool":"doc_info","args":{"detail":"revision"}},{"tool":"agent_onboard","args":{"topic":"sketch","detail":"guide"}}]})");
    const auto receipt=session.call("query_batch",args);check(!at(receipt,"isError").b,"batch rejected");
    const auto delta=ark::assistantOnboardingDelta083D("query_batch",args,receipt,pack);
    const auto& data=at(delta,"structuredContent");check(str(at(delta,"content").arr[0],"text")==data.dump(),"batch MCP text no longer mirrors structuredContent");
    const auto& before=at(at(receipt,"structuredContent"),"results").arr;const auto& rows=at(data,"results").arr;check(rows.size()==4,"batch rows changed");
    const auto& row=at(rows[0],"structuredContent");check(row.find("shared_sections_omitted")&&!row.find("workflow")&&str(at(rows[0],"content").arr[0],"text")==row.dump(),"matching batch guide row not reduced or text not mirrored");
    check(ark::assistant_context::staticGuide(at(at(args,"queries").arr[0],"args"),rows[0]),"batch delta row is no longer a retained static guide");
    for(std::size_t i=1;i<4;++i)check(rows[i].dump()==before[i].dump(),"field-selected, non-guide or preloaded row changed");
    for(const char* key:{"revision","error_count"})check(at(data,key).dump()==at(at(receipt,"structuredContent"),key).dump(),"batch metadata changed");
    V shorter=args;auto queries=at(args,"queries");queries.arr.pop_back();shorter.set("queries",queries);
    check(ark::assistantOnboardingDelta083D("query_batch",shorter,receipt,pack).dump()==receipt.dump(),"unmatched batch association was rewritten");
}

void unchangedCases(const std::string& pack){
    ark::AgentSession session;const auto args=guideArgs("containers");const auto receipt=session.call("agent_onboard",args);
    auto same=[&](const V& value,const std::string& tool,const V& callArgs,const std::string& withPack,const char* why){check(ark::assistantOnboardingDelta083D(tool,callArgs,value,withPack).dump()==value.dump(),why);};
    same(receipt,"agent_onboard",args,"","no pack (ark-mcp, external clients, isolated specialists) keeps the complete guide");
    same(receipt,"agent_onboard",args,"not json","unreadable pack keeps the complete guide");
    same(receipt,"doc_info",args,pack,"other tools are untouched");
    const auto live=session.call("agent_onboard",parse(R"({"topic":"containers"})"));check(at(at(live,"structuredContent"),"document_state_included").b,"fixture: default detail is live");
    same(live,"agent_onboard",parse(R"({"topic":"containers"})"),pack,"live full guide is untouched");
    V failed=receipt;failed.set("isError",V::makeBool(true));same(failed,"agent_onboard",args,pack,"error receipt is untouched");
    V diverging=receipt;auto content=at(receipt,"content");content.arr[0].set("text",V::makeStr("different text"));diverging.set("content",content);same(diverging,"agent_onboard",args,pack,"receipt whose text is not the structured duplicate is untouched");
    V unidentified=receipt;auto data=at(receipt,"structuredContent");data.set("version",V::makeStr(""));unidentified.set("structuredContent",data);unidentified.set("content",V::makeArr());same(unidentified,"agent_onboard",args,pack,"unidentified build guide is untouched");
    const auto preloaded=session.call("agent_onboard",guideArgs("solids"));same(preloaded,"agent_onboard",guideArgs("solids"),pack,"preloaded topic is untouched");
    const auto once=ark::assistantOnboardingDelta083D("agent_onboard",args,receipt,pack);check(ark::assistantOnboardingDelta083D("agent_onboard",args,once,pack).dump()==once.dump(),"delta is not idempotent");
}

// A.2: every protocol that can carry a pack sends the policy in its instructions.
void instructionsCarryPolicy(const std::string& pack){
    const std::string policy=ark::agentDesignBriefPolicy();const auto conversation=parse(R"([{"role":"user","content":"Inspect."}])");
    for(const char* preset:{"openai","claude","deepseek","ollama","claude-code","grok-build"}){auto config=ark::assistantProviderPreset(preset);if(std::string(preset)!="claude-code"&&std::string(preset)!="grok-build")config.model="offline-policy";config.onboardingPack=pack;
        const auto request=ark::assistantRequest(config,conversation,ark::AgentSession::tools());std::string instructions;
        if(const auto* text=request.find("instructions"))instructions=text->asStr();
        else if(const auto* system=request.find("system"))instructions=system->dump();
        else if(const auto* messages=request.find("messages");messages&&!messages->arr.empty()&&str(messages->arr[0],"role")=="system")instructions=str(messages->arr[0],"content");
        check(instructions.find(policy)!=std::string::npos||instructions.find("The first concept is a checkpoint, not automatic completion.")!=std::string::npos,std::string(preset)+": provider instructions lack the design-brief policy");}
}

// HTTP route (single agent): the round loop stores and re-sends the delta.
std::pair<std::size_t,std::size_t> httpRoute(const std::string& pack){
    std::size_t withPack=0,withoutPack=0;
    for(bool preloaded:{true,false}){
        ark::AgentSession session;ark::AssistantConfig config;config.model="offline-delta-083d";if(preloaded)config.onboardingPack=pack;unsigned requests=0;bool seen=false;
        auto result=ark::runAssistant(config,V::makeStr("Load the containers guide."),ark::AgentSession::tools(),[&](const std::string& name,const V& args){return session.call(name,args);},{},nullptr,[&](const auto&,const V& request,const auto*){
            if(++requests==1)return parse(R"({"status":"completed","output":[{"type":"function_call","call_id":"guide-083d","name":"agent_onboard","arguments":"{\"topic\":\"containers\",\"detail\":\"guide\"}"}]})");
            for(const auto& item:at(request,"input").arr)if(str(item,"type")=="function_call_output"&&str(item,"call_id")=="guide-083d"){const auto output=str(item,"output");const auto receipt=parse(output);
                check(!receipt.find("content"),"duplicate MCP text was not compacted");const auto& data=at(receipt,"structuredContent");check((data.find("shared_sections_omitted")!=nullptr)==preloaded&&(data.find("workflow")==nullptr)==preloaded,"HTTP route delta presence does not follow the pack");
                (preloaded?withPack:withoutPack)=output.size();seen=true;}
            return parse(R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Guide read."}]}]})");});
        check(seen&&requests==2&&result.performance.toolCalls==1,"HTTP route did not return the guide receipt to the provider");
        check((result.conversation.dump().find("shared_sections_omitted")!=std::string::npos)==preloaded,"retained HTTP history does not match the sent receipt");
    }
    return {withPack,withoutPack};
}

// Team role: same round loop behind the team executor (detail guide filled by the team).
void teamRoute(const std::string& pack){
    ark::AgentTeam team;ark::AgentTeamConfig config;ark::AgentTeamRole lead;lead.id="engineer";lead.label="engineer";lead.instructions="Load the guide only.";lead.assistant.model="offline-team-083d";lead.canWrite=true;lead.discipline=ark::AgentTeamDiscipline::Orchestrator;lead.assistant.onboardingPack=pack;
    std::atomic_int round=0;std::atomic_bool reduced=false,answered=false;ark::AgentSession session;
    lead.transport=[&](const auto&,const V& request,const auto*){
        if(++round==1)return parse(R"({"status":"completed","output":[{"type":"function_call","call_id":"team-guide-083d","name":"agent_onboard","arguments":"{\"topic\":\"containers\"}"}]})");
        for(const auto& item:at(request,"input").arr)if(str(item,"type")=="function_call_output"&&str(item,"call_id")=="team-guide-083d"){answered=true;const auto receipt=parse(str(item,"output"));if(const auto* data=receipt.find("structuredContent"))reduced=data->find("shared_sections_omitted")&&str(*data,"topic")=="containers"&&!data->find("workflow");}
        return parse(R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Guide read."}]}]})");};
    config.roles.push_back(lead);
    team.start(config,"Read the containers guide",ark::AgentSession::tools(),[&](const std::string& name,const V& args){return session.call(name,args);});
    check(team.waitIdleFor(std::chrono::seconds(10)),"team role did not finish");check(answered&&reduced,"team role did not receive the on-demand guide as a delta");
}
}
int main(){try{
    const auto all=roles();std::map<std::string,Bytes> single;
    std::cout<<"ONBOARDING_DELTA_083D packs (bytes incl. ARK_PREBAKED_GUIDE_V1 marker):";
    // The single-agent pack adds the same interaction note before and after.
    const auto interaction=ark::agentInteractiveOnboardingPack().size()-ark::agentAuthoringOnboardingPack().size();
    for(const auto& role:all){packShape(role);std::cout<<" "<<role.name<<" "<<legacyPackBytes(role.topics)+(role.name=="single"?interaction:0)<<"->"<<role.pack.size()+std::string(marker).size();}
    std::cout<<"\n";
    for(const auto& role:all){const auto bytes=deltaLossless(role,role.name=="single"?&single:nullptr);std::cout<<"ONBOARDING_DELTA_083D on-demand "<<role.name<<" structuredContent bytes "<<bytes.full<<"->"<<bytes.delta<<"\n";}
    std::cout<<"ONBOARDING_DELTA_083D single-pack receipts:";for(const char* topic:{"containers","assembly","automation","physics","programs","surfacing","bom"})std::cout<<" "<<topic<<" "<<single.at(topic).full<<"->"<<single.at(topic).delta;std::cout<<"\n";
    const auto singlePack=ark::agentInteractiveOnboardingPack();
    {ark::AgentSession session;const auto receipt=ark::assistantOnboardingDelta083D("agent_onboard",guideArgs("containers"),session.call("agent_onboard",guideArgs("containers")),singlePack);std::cout<<"ONBOARDING_DELTA_083D containers marker "<<at(at(receipt,"structuredContent"),"shared_sections_omitted").dump()<<"\n";}
    batchRows(singlePack);unchangedCases(singlePack);instructionsCarryPolicy(singlePack);
    const auto http=httpRoute(singlePack);std::cout<<"ONBOARDING_DELTA_083D HTTP function_call_output bytes containers with pack "<<http.first<<", without pack "<<http.second<<"\n";
    teamRoute(ark::agentOnboardingPack({"overview","form","sketch","solids","assembly"}));
    std::cout<<"Onboarding delta 083D: "<<checks<<" pack, lossless delta, batch, route and no-pack checks passed\n";return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
