#include "ark/assistant.hpp"
#include "ark/assistant_connectors.hpp"
#include "ark/io.hpp"
#include "ark/agent.hpp"
#include "ark/agent_activity.hpp"
#include "../src/assistant_feedback.hpp"
#include "ark/onboarding.hpp"
#include "ark/chatgpt_auth.hpp"
#include <algorithm>
#include <limits>
#include <iostream>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>
#include <functional>
#include <set>
#include <cstdlib>
#include <filesystem>
#include <fstream>
using V=arkjson::Value;
static int checks=0;
static void check(bool ok,const char* why){++checks;if(!ok)throw std::runtime_error(why);}
static V json(const std::string& s){V v;if(!arkjson::parse(s,v))throw std::runtime_error("bad test JSON");return v;}
static V& member(V& value,const char* key){for(auto& item:value.obj)if(item.first==key)return item.second;throw std::runtime_error("missing mutable test member");}
template<class F>static void fails(F action,const char* why){bool caught=false;try{action();}catch(const std::runtime_error&){caught=true;}check(caught,why);}
static V toolResponse(const char* id="call_1",const char* name="doc_info",const char* args="{}"){
    V response=json(R"({"status":"completed","output":[{"type":"reasoning","id":"rs_1","summary":[],"encrypted_content":"opaque-reasoning"}]})");
    V call=V::makeObj();call.set("type",V::makeStr("function_call"));call.set("call_id",V::makeStr(id));call.set("name",V::makeStr(name));call.set("arguments",V::makeStr(args));
    V output=*response.find("output");output.arr.push_back(call);response.set("output",output);return response;
}
static V finalResponse(){return json(R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Done."}]}]})");}
#include "assistant_context_tests.inl"
#include "assistant_image_tests.inl"
#include "assistant_steering_tests.inl"
static void unratedFeedbackProjectionChecks(){
    V history=json(R"([{"role":"user","content":"Inspect the selected editable design; retain all geometry."}])");
    V inventory=json(R"({"isError":false,"structuredContent":{"revision":7}})");member(inventory,"structuredContent").set("inventory",V::makeStr(std::string(300*1024,'x')));
    contextExchange(history,"feedback_large_inventory","doc_info",V::makeObj(),inventory);
    const auto docArgs=json(R"({"detail":"design","ids":[1],"sections":["features"]})");
    auto objectArgs=json(R"({"ids":[1],"limit":1,"known_fingerprints":{}})");
    for(int i=0;i<8;++i)member(objectArgs,"known_fingerprints").set("object:"+std::to_string(i),V::makeStr(std::string(64,'a')));
    check(objectArgs.dump().size()>512,"synthetic object read reproduces selector arguments larger than generic excerpt threshold");
    auto doc=json(R"({"isError":false,"structuredContent":{"activity_id":"synthetic:doc","activity_project_id":"synthetic:project","feedback_required":true,"revision":7,"response_scope":"design","partial":true,"total_counts":{"features":12},"features":[]}})");
    member(doc,"structuredContent").set("inventory",V::makeStr("RAW_FEEDBACK_GEOMETRY_MUST_BE_OMITTED"+std::string(1800,'g')));
    auto object=json(R"({"isError":false,"structuredContent":{"activity_id":"synthetic:object","activity_project_id":"synthetic:project","feedback_required":true,"revision":7,"scope":"selected_objects","partial":true,"total_counts":{"objects":3},"objects":[{"id":1}]}})");
    member(member(object,"structuredContent"),"objects").arr[0].set("geometry",V::makeStr("RAW_FEEDBACK_OBJECT_BODY_MUST_BE_OMITTED"+std::string(1800,'b')));
    auto failed=object;failed.set("isError",V::makeBool(true));member(failed,"structuredContent").set("activity_id",V::makeStr("synthetic:failed"));member(failed,"structuredContent").set("error_code",V::makeStr("OBJECT_CONTEXT_UNAVAILABLE"));member(failed,"structuredContent").set("error",V::makeStr(std::string(1200,'e')));
    contextExchange(history,"feedback_doc_read","doc_info",docArgs,doc);contextExchange(history,"feedback_object_read","object_context",objectArgs,object);contextExchange(history,"feedback_failed_read","object_context",json(R"({"ids":[2],"limit":1})"),failed);
    // A large later read moves the rated reads out of the verbatim recency window.
    auto finish=[&](V candidate){contextExchange(candidate,"feedback_later_large_read","doc_info",json(R"({"detail":"summary"})"),inventory);contextExchange(candidate,"feedback_current_revision","doc_info",json(R"({"detail":"revision"})"),json(R"({"isError":false,"structuredContent":{"revision":8}})"));return candidate;};
    ark::AssistantConfig config;config.model="offline-feedback-projection";config.authMode=ark::AssistantAuthMode::ChatGptPlan;
    auto project=[&](const V& candidate){const auto before=candidate.dump();bool projected=false;const auto request=ark::assistantRequest(config,candidate,ark::AgentSession::tools(),&projected);check(projected&&candidate.dump()==before,"real request projection retains all original read and rating receipts");return *request.find("input");};
    const auto initial=project(finish(history));
    for(const char* id:{"feedback_doc_read","feedback_object_read","feedback_failed_read"}){const auto record=contextHistoricalRecord(initial,id);const auto* feedback=record.find("feedback_context");check(feedback&&feedback->dump().size()<=1024&&feedback->find("detail_omitted")->b,"every projected unrated action retains at most one KiB of attributed feedback context");check(feedback->dump().find("RAW_FEEDBACK_")==std::string::npos&&feedback->find("revision")->num==7&&feedback->find("authority")->str.find("Historical")!=std::string::npos,"retained feedback describes the observed historical revision without geometry or current edit authority");}
    const auto docContext=*contextHistoricalRecord(initial,"feedback_doc_read").find("feedback_context");
    check(docContext.find("tool")->str=="doc_info"&&docContext.find("outcome")->str=="success"&&docContext.find("selectors")->dump()==docArgs.dump()&&docContext.find("counts")->find("features")->num==12&&docContext.find("partial")->b,"document feedback retains actual selectors, successful tool outcome, scope/counts and partial status");
    const auto objectContext=*contextHistoricalRecord(initial,"feedback_object_read").find("feedback_context");
    check(objectContext.find("selectors")->find("ids")->dump()=="[1]"&&objectContext.find("selectors")->find("limit")->num==1&&!objectContext.find("selectors")->find("known_fingerprints")&&objectContext.find("counts")->find("objects_returned")->num==1,"large object-read arguments preserve concise selected IDs and actual returned counts without copying fingerprint inventories");
    const auto failedContext=*contextHistoricalRecord(initial,"feedback_failed_read").find("feedback_context");check(failedContext.find("outcome")->str=="failed"&&failedContext.find("error_code")->str=="OBJECT_CONTEXT_UNAVAILABLE"&&!failedContext.find("error"),"failed read retains categorical outcome/code without copying raw error bodies");
    const auto ratings=json(R"({"ratings":[{"activity_id":"synthetic:doc","utility":4,"difficulty":2,"action":"Inspected selected design metadata."}]})");
    for(int variant=0;variant<4;++variant){auto candidate=history;auto receipt=json(R"({"isError":false,"structuredContent":{"rated_ids":["synthetic:doc"]}})");const char* tool="tool_feedback";
        if(variant==0)receipt.set("isError",V::makeBool(true));
        if(variant==1)member(receipt,"structuredContent").set("error",V::makeStr("Rejected synthetic feedback"));
        if(variant==2){auto& fields=receipt.obj;fields.erase(std::remove_if(fields.begin(),fields.end(),[](const auto& field){return field.first=="isError";}),fields.end());}
        if(variant==3)tool="doc_info";
        contextExchange(candidate,"feedback_rejected_or_unrelated",tool,ratings,receipt);const auto projected=project(finish(candidate));
        check(contextHistoricalRecord(projected,"feedback_doc_read").find("feedback_context")!=nullptr,"failed, malformed or unrelated rated_ids cannot release unscored action context");
    }
    auto rated=history;contextExchange(rated,"feedback_committed","tool_feedback",ratings,json(R"({"isError":false,"structuredContent":{"rated_ids":["synthetic:doc"]}})"));const auto after=project(finish(rated));
    check(!contextHistoricalRecord(after,"feedback_doc_read").find("feedback_context")&&contextHistoricalRecord(after,"feedback_object_read").find("feedback_context")&&contextHistoricalRecord(after,"feedback_failed_read").find("feedback_context"),"only successfully rated action releases its extra feedback context; other unscored reads remain attributable");
}
static void visionChecks(){
    const std::string png="iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4z8AAAAMBAQDJ/pLvAAAAAElFTkSuQmCC";
    auto receipt=json(R"({"isError":false,"structuredContent":{"visual_evidence":{"revision":7,"current_revision":7,"view":"front","feature_id":19,"occurrence_id":23,"copy":1,"reference":"face.front","label":"before"}},"content":[{"type":"image","mimeType":"image/png"}]})");member(receipt,"content").arr[0].set("data",V::makeStr(png));
    const auto tools=json(R"([{"name":"snapshot","description":"Visual inspection","inputSchema":{"type":"object"}}])");
    for(const char* provider:{"openai","grok","ollama","claude"}){auto config=ark::assistantProviderPreset(provider);config.model="offline-vision";int requests=0,calls=0;
        const auto run=ark::runAssistant(config,V::makeStr("Inspect selected CAD appearance"),tools,[&](auto&,auto&){++calls;return receipt;},{},nullptr,[&](const auto&,const V& request,auto*){
            if(++requests==1){if(config.protocol==ark::AssistantProtocol::Responses)return toolResponse("visual","snapshot",R"({"expected_revision":7})");if(config.protocol==ark::AssistantProtocol::ChatCompletions)return json(R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"visual","type":"function","function":{"name":"snapshot","arguments":"{\"expected_revision\":7}"}}]}}]})");return json(R"({"type":"message","role":"assistant","stop_reason":"tool_use","content":[{"type":"tool_use","id":"visual","name":"snapshot","input":{"expected_revision":7}}]})");}
            const auto& rows=request.find(config.protocol==ark::AssistantProtocol::Responses?"input":"messages")->arr;const auto& parts=rows.back().find("content")->arr;
            const V* image=nullptr;for(const auto& part:parts)if(part.find("type")&&(part.find("type")->str=="input_image"||part.find("type")->str=="image_url"||part.find("type")->str=="image"))image=&part;
            check(image!=nullptr,"actual provider request includes multimodal image content");
            if(config.protocol==ark::AssistantProtocol::Messages)check(image->find("source")->find("media_type")->str=="image/png"&&image->find("source")->find("data")->str==png,"Claude receives actual base64 pixels in native image source");
            else{const auto url=config.protocol==ark::AssistantProtocol::Responses?image->find("image_url")->str:image->find("image_url")->find("url")->str;check(url=="data:image/png;base64,"+png,"Responses/Chat local/remote connectors receive identical actual PNG bytes");}
            check(request.dump().find("face.front")!=std::string::npos&&request.dump().find("occurrence_id")!=std::string::npos,"image retains semantic reference and selected CAD identity metadata");
            if(config.protocol==ark::AssistantProtocol::Responses)return finalResponse();if(config.protocol==ark::AssistantProtocol::ChatCompletions)return json(R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Done."}}]})");return json(R"({"type":"message","role":"assistant","stop_reason":"end_turn","content":[{"type":"text","text":"Done."}]})");
        });check(requests==2&&calls==1&&run.text=="Done.","vision tool/provider loop completes offline");
    }
    ark::AssistantConfig config;config.model="offline-vision";
    for(int variant=0;variant<5;++variant){auto invalid=receipt;if(variant==0)invalid.set("isError",V::makeBool(true));if(variant==1)member(member(invalid,"structuredContent"),"visual_evidence").set("current_revision",V::makeNum(8));if(variant==2)member(invalid,"content").arr[0].set("data",V::makeStr("not an image"));if(variant==3)member(invalid,"structuredContent").set("visual_evidence",V{});if(variant==4)member(member(invalid,"structuredContent"),"visual_evidence").set("stale",V::makeBool(true));int requests=0;
        auto run=ark::runAssistant(config,V::makeStr("Reject invalid/stale pixels"),tools,[&](auto&,auto&){return invalid;},{},nullptr,[&](auto&,const V& request,auto*){if(++requests==1)return toolResponse("invalid","snapshot",R"({"expected_revision":7})");check(request.dump().find("input_image")==std::string::npos,"error/stale/malformed/missing provenance supplies no image observation");check(request.dump().find(png)==std::string::npos,"rejected image bytes are removed from text tool result too");return finalResponse();});
    }
    int requests=0;auto repeated=ark::runAssistant(config,V::makeStr("Reuse the same snapshot"),tools,[&](auto&,auto&){return receipt;},{},nullptr,[&](auto&,auto&,auto*){++requests;if(requests<4)return toolResponse(requests==1?"a":requests==2?"b":"c","snapshot",R"({"expected_revision":7})");return finalResponse();});
    int images=0;for(const auto& item:repeated.conversation.arr)if(const auto* content=item.find("content");content&&content->t==V::Arr)for(const auto& part:content->arr)if(part.find("type")&&part.find("type")->str=="input_image")++images;check(images==1,"unchanged image plus metadata deduplicates without another host/provider image observation");
    requests=0;int captures=0;auto changing=ark::runAssistant(config,V::makeStr("Keep latest before/after views"),tools,[&](auto&,auto&){auto next=receipt;member(member(next,"structuredContent"),"visual_evidence").set("label",V::makeStr("view-"+std::to_string(++captures)));return next;},{},nullptr,[&](auto&,auto&,auto*){++requests;if(requests<4)return toolResponse(requests==1?"d":requests==2?"e":"f","snapshot",R"({"expected_revision":7})");return finalResponse();});images=0;for(const auto& item:changing.conversation.arr)if(const auto* content=item.find("content");content&&content->t==V::Arr)for(const auto& part:content->arr)if(part.find("type")&&part.find("type")->str=="input_image")++images;check(images==2&&changing.conversation.dump().find("view-1")!=std::string::npos,"latest two image observations retain before/after pixels and all old metadata");
    auto external=json(R"([{"role":"user","content":[{"type":"input_image","image_url":"C:/private/secret.png"}]}])");fails([&]{ark::assistantRequest(config,external,tools);},"model text/path is never fetched as an image");
    std::atomic_bool cancelled=false;requests=0;fails([&]{ark::runAssistant(config,V::makeStr("Cancel snapshot"),tools,[&](auto&,auto&){cancelled=true;return receipt;},{},&cancelled,[&](auto&,auto&,auto*){++requests;return toolResponse("cancel","snapshot");});},"cancellation after capture stops image delivery");check(requests==1,"cancelled capture sends no image request");
    ark::Image pixel;pixel.w=1;pixel.h=1;pixel.px={255,0,0};const auto encoded=ark::encodePNG(pixel);check(encoded.size()>24&&encoded[0]==137,"PNG memory encoding produces actual image bytes");
    ark::AgentSession session;auto created=session.call("doc_apply",json(R"({"expected_revision":0,"commands":[{"op":"feature.add","type":"box","name":"Vision box","p":{"dx":10,"dy":8,"dz":4}}]})"));check(!created.find("isError")->b,"disposable snapshot geometry created");auto actual=session.call("snapshot",json(R"({"id":1,"view":"right","expected_revision":1,"label":"after"})"));check(!actual.find("isError")->b&&actual.find("content")->arr.size()==2&&actual.find("content")->arr[1].find("data")->str.rfind("iVBOR",0)==0,"public MCP snapshot returns actual inline PNG without requiring path");check(actual.find("structuredContent")->find("visual_evidence")->find("feature_id")->num==1,"snapshot identity records selected stable CAD ID");auto stale=session.call("snapshot",json(R"({"id":1,"expected_revision":0})"));check(stale.find("isError")->b&&stale.find("content")->arr.size()==1,"stale revision rejects before returning any pixels");
    const std::string cameraBaseline=ark::documentToJson(session.document);
    auto front=session.call("snapshot",json(R"({"id":1,"view":"front","expected_revision":1})"));
    auto top=session.call("snapshot",json(R"({"id":1,"view":"top","expected_revision":1})"));
    auto custom=session.call("snapshot",json(R"({"id":1,"view":"custom","camera":{"direction":[0,-1,0],"up":[0,0,1]},"expected_revision":1})"));
    auto imageData=[](const V& response){for(const auto& part:response.find("content")->arr)if(part.find("type")&&part.find("type")->str=="image")return part.find("data")->str;return std::string{};};
    check(!front.find("isError")->b&&!top.find("isError")->b&&!custom.find("isError")->b&&imageData(front)==imageData(custom)&&!imageData(front).empty(),"explicit front camera reproduces the Z-up preset pixels");
    const auto* frontState=front.find("structuredContent")->find("visual_evidence")->find("view_state"),*topState=top.find("structuredContent")->find("visual_evidence")->find("view_state");
    check(frontState->find("direction_target_to_eye")->arr[1].num==-1&&frontState->find("up")->arr[2].num==1&&topState->find("direction_target_to_eye")->arr[2].num==1&&topState->find("up")->arr[1].num==1,"snapshot presets report actual Z-up front and top orientation");
    for(const auto* invalid:{R"({"id":1,"view":"custom","camera":{"direction":[0,-1,0],"up":[0,1,0]},"expected_revision":1})",R"({"id":1,"view":"custom","camera":{"direction":[0,-1,0]},"expected_revision":1})",R"({"id":1,"view":"front","camera":{"direction":[0,-1,0],"up":[0,0,1]},"expected_revision":1})"})check(session.call("snapshot",json(invalid)).find("isError")->b,"invalid or conflicting camera rejects without pixels");
    check(session.revision==1&&ark::documentToJson(session.document)==cameraBaseline,"camera inspection never changes the drawing");
    auto preview=session.call("doc_preview",json(R"({"expected_revision":1,"commands":[{"op":"feature.edit","id":1,"p":{"dx":20}}]})"));check(!preview.find("isError")->b&&preview.find("structuredContent")->find("candidate_cached")->b,"disposable evaluated preview candidate retained");V capture=json(R"({"id":1,"view":"front","expected_revision":1})");capture.set("candidate_id",*preview.find("structuredContent")->find("candidate_id"));auto previewImage=session.call("snapshot",capture);check(!previewImage.find("isError")->b&&!previewImage.find("structuredContent")->find("visual_evidence")->find("committed")->b&&session.revision==1,"prepared candidate snapshot renders actual uncommitted pixels without changing document");session.call("doc_apply",json(R"({"expected_revision":1,"commands":[{"op":"param.set","name":"changed","expr":1}]})"));capture.set("expected_revision",V::makeNum(2));auto expired=session.call("snapshot",capture);check(expired.find("isError")->b&&expired.find("content")->arr.size()==1,"changed baseline invalidates prepared preview pixels explicitly");
}
// Specialist tools are advertised after their topic is loaded; execution still
// accepts every tool of the host catalogue.
// Readable reasoning per provider shape. Only text the provider returned is
// surfaced; encrypted/redacted state is opaque and never paraphrased.
static void reasoningChecks(){
    auto readable=ark::assistantReasoningText(json(R"({"type":"reasoning","id":"rs_1","summary":[{"type":"summary_text","text":"Checked the hinge clearance."},{"type":"summary_text","text":"Chose a 4 mm offset."}],"encrypted_content":"opaque-state"})"));
    check(readable.present&&readable.text=="Checked the hinge clearance.\n\nChose a 4 mm offset.","Responses summary_text parts are joined verbatim");
    auto encrypted=ark::assistantReasoningText(json(R"({"type":"reasoning","id":"rs_2","summary":[],"encrypted_content":"opaque-state"})"));
    check(encrypted.present&&encrypted.text.empty(),"encrypted-only reasoning is present but never decoded");
    check(ark::assistantReasoningText(json(R"({"type":"reasoning","content":[{"type":"reasoning_text","text":"Raw readable step."}]})")).text=="Raw readable step.","Responses reasoning_text content is readable");
    check(!ark::assistantReasoningText(finalResponse().find("output")->arr[0]).present,"messages are not reasoning");
    ark::AssistantConfig chat=ark::assistantProviderPreset("deepseek");chat.model="offline-chat";
    auto normalized=ark::assistantNormalizeResponse(chat,json(R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","reasoning_content":"Compared two bracket options.","content":"Done."}}]})"));
    check(ark::assistantReasoningText(normalized.find("output")->arr[0]).text=="Compared two bracket options.","chat reasoning_content survives normalization as readable reasoning");
    ark::AssistantConfig messages=ark::assistantProviderPreset("claude");messages.model="offline-messages";
    normalized=ark::assistantNormalizeResponse(messages,json(R"({"type":"message","role":"assistant","stop_reason":"end_turn","content":[{"type":"thinking","thinking":"Visible thinking summary.","signature":"sig"},{"type":"redacted_thinking","data":"opaque-redacted"},{"type":"text","text":"Done."}]})"));
    const auto& out=normalized.find("output")->arr;check(out.size()==3,"Messages thinking blocks are retained for replay");
    check(ark::assistantReasoningText(out[0]).text=="Visible thinking summary."&&ark::assistantReasoningText(out[1]).present&&ark::assistantReasoningText(out[1]).text.empty(),"Messages thinking is readable; redacted thinking is not");
    // Summaries are requested only where the route is known to accept them.
    ark::AssistantConfig api;api.model="offline-responses";api.apiKeyEnv="";
    check(!ark::assistantRequestsReasoningSummary(api),"API-key provider-default effort does not assume a reasoning model");
    api.reasoningEffort="low";check(ark::assistantRequestsReasoningSummary(api),"explicit API-key effort requests readable summaries");
    api.reasoningEffort="none";check(!ark::assistantRequestsReasoningSummary(api),"effort none requests no summary");
    auto plan=api;plan.reasoningEffort.clear();plan.authMode=ark::AssistantAuthMode::ChatGptPlan;check(ark::assistantRequestsReasoningSummary(plan),"ChatGPT plan requests readable summaries");
    auto grok=ark::assistantProviderPreset("grok");grok.model="offline-grok";grok.reasoningEffort="low";check(!ark::assistantRequestsReasoningSummary(grok),"other Responses providers are not asked for summaries");
    auto custom=ark::assistantProviderPreset("custom");custom.model="offline-custom";custom.reasoningEffort="low";check(!ark::assistantRequestsReasoningSummary(custom),"custom endpoints are not asked for summaries");
    V conversation=json(R"([{"role":"user","content":"Inspect"}])");V tools=json(R"([{"name":"doc_info","description":"Document","inputSchema":{"type":"object"}}])");
    auto planRequest=ark::assistantRequest(plan,conversation,tools);check(planRequest.find("reasoning")->find("summary")->str=="auto"&&!planRequest.find("reasoning")->find("effort"),"plan Auto effort still requests summaries without inventing an effort");
    check(planRequest.find("include")->arr[0].str=="reasoning.encrypted_content","encrypted reasoning round-tripping is unchanged");
    api.reasoningEffort="high";auto apiRequest=ark::assistantRequest(api,conversation,tools);check(apiRequest.find("reasoning")->find("effort")->str=="high"&&apiRequest.find("reasoning")->find("summary")->str=="auto","explicit effort keeps its value and adds the summary request");
    api.reasoningEffort.clear();check(ark::assistantRequest(api,conversation,tools).find("reasoning")==nullptr,"provider-default API request remains unchanged");
    // Runtime: one Reasoning event per response with readable text, none for encrypted-only.
    V summarized=toolResponse();member(member(summarized,"output").arr[0],"summary").arr.push_back(json(R"({"type":"summary_text","text":"Need the current revision first."})"));
    std::vector<std::string> reasoning;int rounds=0;
    auto run=ark::runAssistant(plan,V::makeStr("Inspect"),tools,[&](auto&,auto&){return json(R"({"revision":1})");},[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Reasoning)reasoning.push_back(event.text);},nullptr,[&](auto&,auto&,auto*){return ++rounds==1?summarized:finalResponse();});
    check(reasoning.size()==1&&reasoning[0]=="Need the current revision first."&&run.text=="Done.","summary text is emitted once and never mixed into the reply");
    check(run.conversation.arr[1].find("encrypted_content")->str=="opaque-reasoning","the reasoning item, including encrypted state, is retained for replay");
    reasoning.clear();rounds=0;ark::runAssistant(plan,V::makeStr("Inspect"),tools,[&](auto&,auto&){return json(R"({"revision":1})");},[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Reasoning)reasoning.push_back(event.text);},nullptr,[&](auto&,auto&,auto*){return ++rounds==1?toolResponse():finalResponse();});
    check(reasoning.empty(),"encrypted-only reasoning emits no readable event");
    // Plan catalogue: summaries are dropped only when explicitly unsupported.
    auto models=ark::parseChatGptModelCatalog(json(R"({"models":[{"slug":"m-a","display_name":"A","visibility":"list","supports_reasoning_summaries":false},{"slug":"m-b","display_name":"B","visibility":"list"}]})"));
    check(models.size()==2&&!models[0].reasoningSummaries&&models[1].reasoningSummaries,"catalog summary support is explicit-false only");
}
static void deferredToolChecks(){
    const auto full=ark::AgentSession::tools();
    auto names=[](const V& tools){std::vector<std::string> out;for(const auto& tool:tools.arr)out.push_back(tool.find("name")->asStr());return out;};
    auto has=[&](const V& tools,const char* name){const auto list=names(tools);return std::find(list.begin(),list.end(),name)!=list.end();};
    const auto core=ark::assistantActiveTools(full,V::makeArr(),"");
    check(has(core,"classification_info")&&!has(core,"schematic_export"),"part classification is core; sheet export waits for its topic");
    const auto schematics=ark::assistantActiveTools(full,V::makeArr(),ark::agentOnboardingPack({"schematics"}));check(has(schematics,"schematic_inspect")&&has(schematics,"schematic_export"),"schematic onboarding exposes the editable sheet tools");
    check(!has(core,"bom_inspect")&&!has(core,"library_source_search")&&!has(core,"drawing_export")&&has(core,"doc_apply")&&has(core,"doc_info")&&has(core,"agent_onboard")&&has(core,"collision_inspect"),"core tools stay advertised while specialist tools wait for their topic");
    std::string onboard;for(const auto& tool:core.arr)if(tool.find("name")->asStr()=="agent_onboard")onboard=tool.find("description")->asStr();
    check(onboard.find("bom: bom_inspect")!=std::string::npos&&onboard.find("drawings: drawing_inspect, drawing_export")!=std::string::npos,"agent_onboard lists which topic offers each deferred tool");
    std::cout<<"ASSISTANT_DEFERRED_TOOLS {\"full_tools\":"<<full.arr.size()<<",\"full_bytes\":"<<full.dump().size()<<",\"core_tools\":"<<core.arr.size()<<",\"core_bytes\":"<<core.dump().size()<<"}\n";
    check(core.dump().size()*10<full.dump().size()*8,"deferring specialist tools removes at least a fifth of the catalogue bytes");
    V history=V::makeArr();V call=V::makeObj();call.set("type",V::makeStr("function_call"));call.set("call_id",V::makeStr("load_bom"));call.set("name",V::makeStr("agent_onboard"));call.set("arguments",V::makeStr(R"({"topic":"bom"})"));history.arr.push_back(call);
    const auto bom=ark::assistantActiveTools(full,history,"");
    check(has(bom,"bom_inspect")&&has(bom,"bom_export")&&has(bom,"library_source_search")&&has(bom,"library_source_page")&&has(bom,"library_vendors")&&!has(bom,"drawing_export"),"loading a topic offers exactly its specialist tools");
    bool prefix=bom.arr.size()>core.arr.size();for(std::size_t i=0;prefix&&i<core.arr.size();++i)prefix=bom.arr[i].dump()==core.arr[i].dump();
    check(prefix,"a topic load appends to the advertised tools, keeping the earlier list as a cacheable prefix");
    V batch=V::makeObj();batch.set("type",V::makeStr("function_call"));batch.set("call_id",V::makeStr("batch_guides"));batch.set("name",V::makeStr("query_batch"));batch.set("arguments",V::makeStr(R"({"queries":[{"tool":"agent_onboard","args":{"topic":"drawings","detail":"guide"}}]})"));history.arr.push_back(batch);
    check(has(ark::assistantActiveTools(full,history,""),"drawing_inspect"),"onboarding rows inside query_batch load their topic");
    check(has(ark::assistantActiveTools(full,V::makeArr(),ark::agentOnboardingPack({"overview","physics"})),"physics_inspect"),"topics in the preloaded guide are loaded from the start");
    V custom=json(R"([{"name":"future_tool","description":"Not mapped","inputSchema":{"type":"object"}}])");check(ark::assistantActiveTools(custom,V::makeArr(),"").arr.size()==1,"a tool without a topic stays core");
    // Through the real loop: the second request offers bom tools, and a tool
    // that was not yet advertised still executes from the host catalogue.
    ark::AssistantConfig config;config.model="offline-deferred";config.deferSpecialistTools=true;int rounds=0;std::vector<std::string> executed;bool firstLacks=false,secondHas=false;
    ark::runAssistant(config,V::makeStr("Review the drawing exports"),full,[&](const std::string& name,const V&){executed.push_back(name);return json(R"({"isError":false,"structuredContent":{"revision":0}})");},{},nullptr,
        [&](auto&,const V& request,auto*){const auto& tools=*request.find("tools");++rounds;
            if(rounds==1){firstLacks=!has(tools,"bom_inspect");return toolResponse("early_drawing","drawing_inspect",R"({})");}
            if(rounds==2)return toolResponse("load_bom","agent_onboard",R"({"topic":"bom"})");
            if(rounds==3){secondHas=has(tools,"bom_inspect");return toolResponse("inspect_bom","bom_inspect",R"({})");}
            return finalResponse();});
    check(firstLacks&&secondHas&&std::count(executed.begin(),executed.end(),std::string("drawing_inspect"))==1&&std::count(executed.begin(),executed.end(),std::string("bom_inspect"))==1,"the loop advertises loaded topics and still executes any catalogue tool");
}
// Real runs looped on identical reads for hundreds of thousands of tokens.
// The loop tells the model, without stopping it or imposing a budget.
static void repeatedReadChecks(){
    ark::AssistantConfig config;config.model="offline-repeat";int rounds=0,serial=0;std::vector<V> requests;
    const auto tools=ark::AgentSession::tools();
    auto result=ark::runAssistant(config,V::makeStr("Edit the bracket"),tools,[&](const std::string& name,const V&){
            V out=json(R"({"isError":false,"structuredContent":{"revision":4,"units":"mm"}})");member(out,"structuredContent").set("activity_id",V::makeStr("act-"+std::to_string(++serial)));member(out,"structuredContent").set("recompute_ms",V::makeNum(serial*1.5));
            if(name=="doc_apply")member(out,"structuredContent").set("revision",V::makeNum(5));return out;},{},nullptr,
        [&](auto&,const V& request,auto*){requests.push_back(request);++rounds;
            if(rounds<=4){
                auto response=toolResponse(("read_"+std::to_string(rounds)).c_str(),"doc_info",R"({"detail":"revision"})");
                auto rating=toolResponse(("rate_"+std::to_string(rounds)).c_str(),"tool_feedback",R"({"ratings":[{"activity_id":"fixture-read","utility":4,"difficulty":1,"action":"Inspect the current revision"}]})");
                member(response,"output").arr.push_back(member(rating,"output").arr.front());
                return response;
            }
            if(rounds==5)return toolResponse("write","doc_apply",R"({"expected_revision":4,"commands":[{"op":"param.set","name":"w","expr":"2"}]})");
            if(rounds==6)return toolResponse("read_after_write","doc_info",R"({"detail":"revision"})");
            return finalResponse();});
    auto output=[&](const char* id){for(const auto& item:result.conversation.arr)if(item.find("call_id")&&item.find("call_id")->asStr()==id&&item.find("output"))return item.find("output")->asStr();return std::string();};
    check(output("read_1").find("ark_repeat_notice")==std::string::npos&&output("read_2").find("ark_repeat_notice")!=std::string::npos&&output("read_4").find("ark_repeat_notice")!=std::string::npos,"an identical repeated read is marked even when bookkeeping fields differ");
    check(output("read_after_write").find("ark_repeat_notice")==std::string::npos,"a successful write clears repeated-read evidence");
    std::size_t notes=0;for(const auto& item:result.conversation.arr)if(item.find("role")&&item.find("role")->asStr()=="developer"&&item.find("content")&&item.find("content")->t==V::Str&&item.find("content")->str.find("three consecutive rounds")!=std::string::npos)++notes;
    check(notes==1&&rounds==7,"three rounds of repeated reads add one plain notice and the loop still runs to completion");
}
// One response may batch independent calls; document writes stay one per
// response so the next write is authored after the previous result.
static void setTraceEnvironment(const std::string& value){
#ifdef _WIN32
    _putenv_s("ARK_ASSISTANT_TRACE",value.c_str());
#else
    if(value.empty())unsetenv("ARK_ASSISTANT_TRACE");else setenv("ARK_ASSISTANT_TRACE",value.c_str(),1);
#endif
}
// 042D: provider rounds are attributable to model, role and round kind.
static void traceAttributionChecks(){
    const auto path=std::filesystem::temp_directory_path()/("ark-trace-042d-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".jsonl");
    setTraceEnvironment(path.string());
    ark::AssistantConfig config;config.model="offline-trace";config.traceRole="lead";int rounds=0;
    try{ark::runAssistant(config,V::makeStr("Inspect the revision"),ark::AgentSession::tools(),[](const std::string&,const V&){return json(R"({"isError":false,"structuredContent":{"revision":4}})");},{},nullptr,
        [&](auto&,auto&,auto*){return ++rounds==1?toolResponse("trace_read","doc_info",R"({"detail":"revision"})"):finalResponse();});}
    catch(...){setTraceEnvironment("");throw;}
    setTraceEnvironment("");
    std::vector<V> provider,tool;{std::ifstream file(path);for(std::string line;std::getline(file,line);){auto row=json(line);(row.find("provider_round")?provider:tool).push_back(std::move(row));}}
    std::filesystem::remove(path);
    check(provider.size()==2&&tool.size()==1,"trace records both provider rounds and the tool call");
    const auto& first=provider[0];
    check(first.find("model")->asStr()=="offline-trace"&&first.find("provider")->asStr()=="openai"&&first.find("role")->asStr()=="lead","provider rounds name model, provider and role");
    check(first.find("round_kind")->asStr()=="read"&&first.find("calls")->arr.size()==1&&first.find("calls")->arr[0].asStr()=="doc_info"&&provider[1].find("round_kind")->asStr()=="text","rounds are classified by the calls they made");
    check(first.find("tools_bytes")->num>0&&first.find("input_composition_bytes")->find("user")&&provider[1].find("input_composition_bytes")->find("tool_results")&&provider[1].find("input_composition_bytes")->find("tool_calls"),"trace splits request bytes by schema and history kind");
    check(tool[0].find("role")->asStr()=="lead","tool rows carry the role");
}
// 085A: a provider round records the effort asked for and the labels the
// provider reported, and leaves an unreported label absent.
static void traceEffortChecks085a(){
    const auto path=std::filesystem::temp_directory_path()/("ark-trace-085a-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".jsonl");
    setTraceEnvironment(path.string());
    ark::AssistantConfig config;config.model="offline-trace";config.reasoningEffort="high";int rounds=0;
    try{ark::runAssistant(config,V::makeStr("Inspect the revision"),ark::AgentSession::tools(),[](const std::string&,const V&){return json(R"({"isError":false,"structuredContent":{"revision":4}})");},{},nullptr,
        [&](auto&,auto&,auto*){if(++rounds>1)return finalResponse();auto response=toolResponse("effort_read","doc_info",R"({"detail":"revision"})");response.set("reasoning",json(R"({"effort":"low","summary":null})"));response.set("model",V::makeStr("served-model"));response.set("service_tier",V::makeStr("default"));return response;});}
    catch(...){setTraceEnvironment("");throw;}
    setTraceEnvironment("");
    std::vector<V> provider;{std::ifstream file(path);for(std::string line;std::getline(file,line);){auto row=json(line);if(row.find("provider_round"))provider.push_back(std::move(row));}}
    std::filesystem::remove(path);
    check(provider.size()==2&&provider[0].find("reasoning_effort_requested")->asStr()=="high"&&provider[1].find("reasoning_effort_requested")->asStr()=="high","each provider round records the requested effort");
    check(provider[0].find("reasoning_effort_reported")->asStr()=="low"&&provider[0].find("response_model")->asStr()=="served-model"&&provider[0].find("service_tier")->asStr()=="default","the labels a provider reports are recorded as returned");
    check(!provider[1].find("reasoning_effort_reported")&&!provider[1].find("response_model")&&!provider[1].find("service_tier"),"a label the provider did not report stays absent");
}
static V lastToolOutput(const V& request){const auto& input=request.find("input")->arr;for(auto it=input.rbegin();it!=input.rend();++it)if(it->find("type")&&it->find("type")->asStr()=="function_call_output")return json(it->find("output")->asStr());return V{};}
static const V& payloadOf(const V& result){const auto* data=result.find("structuredContent");return data?*data:result;}
// 042D A/B option: a large read enters history as a handle that result_get reads.
static void heldResultChecks(){
    ark::AssistantConfig config;config.model="offline-held";config.resultHandleBytes=4096;int rounds=0,executed=0;std::string handle;bool advertised=false,shaped=false,selected=false,expired=false;
    V big=V::makeObj(),features=V::makeArr();for(int i=0;i<200;++i){V feature=V::makeObj();feature.set("id",V::makeNum(i+1));feature.set("name",V::makeStr("Feature "+std::to_string(i+1)));features.arr.push_back(feature);}big.set("revision",V::makeNum(7));big.set("features",features);
    ark::runAssistant(config,V::makeStr("Inspect the frame"),ark::AgentSession::tools(),[&](const std::string&,const V&){++executed;V out=V::makeObj();out.set("isError",V::makeBool(false));out.set("structuredContent",big);return out;},{},nullptr,
        [&](auto&,const V& request,auto*){
            switch(++rounds){
            case 1:for(const auto& tool:request.find("tools")->arr)if(tool.find("name")->asStr()=="result_get")advertised=true;return toolResponse("held_read","doc_info","{}");
            case 2:{const auto out=lastToolOutput(request);const auto& data=payloadOf(out);handle=data.find("ark_result_handle")?data.find("ark_result_handle")->asStr():"";
                shaped=!handle.empty()&&!data.find("features")&&data.find("revision")->num==7&&data.find("held_shape")->find("features")->find("count")->num==200&&out.dump().size()<2048;
                const std::string args=R"({"handle":")"+handle+R"(","paths":["features[0:2].name"]})";return toolResponse("held_get","result_get",args.c_str());}
            case 3:{const auto output=lastToolOutput(request);const auto& data=payloadOf(output);const auto* values=data.find("values");selected=values&&values->find("features[0:2].name")&&values->find("features[0:2].name")->dump()==R"(["Feature 1","Feature 2"])";if(!selected)std::cerr<<"result_get receipt: "<<output.dump().substr(0,600)<<'\n';
                return toolResponse("held_unknown","result_get",R"({"handle":"rh-unknown-1","paths":["revision"]})");}
            case 4:{const auto output=lastToolOutput(request);const auto& data=payloadOf(output);expired=data.find("error_code")&&data.find("error_code")->asStr()=="RESULT_HANDLE_EXPIRED";return finalResponse();}
            default:return finalResponse();}});
    check(advertised,"result_get is advertised when results are held");
    check(shaped,"a large read enters history as its shape, scalars and a handle");
    check(selected&&executed==1,"result_get selects paths from the held result without another tool call");
    check(expired,"an unknown handle is rejected explicitly");
}
// 042D: a reply held only for required feedback is final once a feedback-only
// round records the ratings; no extra provider round repeats the reply.
static void heldReplyAfterFeedbackChecks(){
    ark::AssistantConfig config;config.model="offline-feedback";int rounds=0;
    auto result=ark::runAssistant(config,V::makeStr("Inspect the bracket"),ark::AgentSession::tools(),[](const std::string& name,const V&){
            if(name=="tool_feedback")return json(R"({"isError":false,"structuredContent":{"rated_ids":["held-a1"],"pending_feedback_ids":[]}})");
            return json(R"({"isError":false,"structuredContent":{"revision":2,"activity_id":"held-a1","feedback_required":true}})");},{},nullptr,
        [&](auto&,auto&,auto*){switch(++rounds){
            case 1:return toolResponse("held_read","doc_info",R"({"detail":"revision"})");
            case 2:return json(R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Bracket inspected at revision 2."}]}]})");
            case 3:return toolResponse("held_rating","tool_feedback",R"({"ratings":[{"activity_id":"held-a1","utility":4,"difficulty":1,"action":"Read the revision"}]})");
            default:return finalResponse();}});
    check(rounds==3,"no provider round follows a feedback-only round that releases the held reply");
    check(result.text.find("Bracket inspected at revision 2.")!=std::string::npos&&result.text.find("Done.")==std::string::npos,"the held reply is the final reply");
}
// 076A: the feedback gate covers this run's actions. Unrated rows that earlier
// conversations left under the same actor id are non-blocking backlog. Another
// reminder follows only while this run's unrated count falls; otherwise the run
// ends with its reply and an explicit note, keeping the rows pending.
static void runScopedFeedbackChecks076a(){
    // Every scenario runs, so one report names each failed contract.
    std::string failures;auto scenario=[&](const std::function<void()>& body){try{body();}catch(const std::exception& error){failures+=std::string(failures.empty()?"":" | ")+error.what();}};
    scenario([&]{using ark::assistant_feedback::withHeldReply;using Step=ark::assistant_feedback::RunGate::Step;
        check(withHeldReply("Summary.","Done.")=="Summary.\n\nDone."&&withHeldReply("Same.","Same.")=="Same."&&withHeldReply("","Done.")=="Done.","the reply held for feedback precedes a different final reply");
        check(withHeldReply("Summary.","needs_input: Which material?")=="needs_input: Summary.\n\nWhich material?","a final needs_input state stays first");
        ark::assistant_feedback::RunGate gate;check(gate.step(true)==Step::Finish,"a run without recorded actions needs no feedback");
        gate.observe(json(R"({"structuredContent":{"activity_project_id":"p","activity_id":"a1","feedback_required":true,"pending_feedback_ids":["a1","older"],"pending_feedback_count":3}})"));
        check(gate.pending.size()==1&&gate.backlog()==2&&gate.step(false)==Step::Finish,"backlog IDs never enter the run gate, which needs tool_feedback to be offered");
        check(gate.step(true)==Step::Remind&&gate.step(true)==Step::Unresolved,"a reminder round without an accepted rating is unresolved");
        gate.observe(json(R"({"structuredContent":{"rated_ids":["older"],"pending_feedback_count":2}})"));check(gate.step(true)==Step::Unresolved&&gate.pending.size()==1,"a rating of a row outside this run is not progress");
        gate.observe(json(R"({"isError":true,"structuredContent":{"already_rated_ids":["a1"]}})"));check(gate.step(true)==Step::Finish&&gate.summary().find("state")->asStr()=="complete"&&gate.summary().find("run_rated")->num==1,"an action reported as already rated is resolved");
        // IDs dropped at a project boundary are recorded, never reported as rated.
        ark::assistant_feedback::RunGate moved;for(const char* id:{"a1","a2"}){V receipt=json(R"({"structuredContent":{"activity_project_id":"p","feedback_required":true}})");V data=*receipt.find("structuredContent");data.set("activity_id",V::makeStr(id));receipt.set("structuredContent",data);moved.observe(receipt);}
        check(moved.step(true)==Step::Remind,"two actions of this run are reminded");
        moved.observe(json(R"({"structuredContent":{"activity_project_id":"q","activity_boundary":true,"activity_id":"b1","feedback_required":true}})"));
        check(moved.pending==std::vector<std::string>{"b1"}&&moved.summary().find("run_boundary_dropped")&&moved.summary().find("run_boundary_dropped")->num==2&&moved.summary().find("state")->asStr()=="pending","a project boundary drops the earlier IDs from the gate and counts them");
        check(moved.step(true)==Step::Remind,"one action of the new project is fewer than the two at the previous reminder");
        moved.observe(json(R"({"structuredContent":{"rated_ids":["b1"]}})"));const auto dropped=moved.summary();
        check(moved.step(true)==Step::Finish&&dropped.find("state")->asStr()=="boundary_dropped"&&dropped.find("run_actions")->num==3&&dropped.find("run_rated")->num==1&&dropped.find("run_boundary_dropped_ids")&&dropped.find("run_boundary_dropped_ids")->arr.size()==2,"a run whose IDs were dropped at a boundary is not reported complete");
        // Verification reads nested in team receipts belong to the run like top-level actions.
        ark::assistant_feedback::RunGate nested;nested.observe(json(R"({"structuredContent":{"reported":true,"revision_verification":{"structuredContent":{"activity_project_id":"p","activity_id":"v1","feedback_required":true}}}})"));
        nested.observe(json(R"({"structuredContent":{"applied":true},"initial_checkpoint_verification":{"inspection":{"structuredContent":{"activity_id":"v2","feedback_required":true}}}})"));
        check(nested.pending==std::vector<std::string>{"v1","v2"},"nested verification reads enter the run gate");
        nested.team=true;check(nested.note().find("cannot be completed until they are rated")!=std::string::npos&&nested.summary().find("blocks_completion")&&nested.summary().find("blocks_completion")->b,"in a team the pending note and summary state that completion stays blocked");});
    const V actor=json(R"({"kind":"agent","id":"assistant","model":"offline-feedback"})");V tools=V::makeArr();
    for(const auto& tool:ark::AgentSession::tools().arr){const auto name=tool.find("name")->asStr();if(name=="doc_info"||name=="tool_feedback"||name=="activity_info")tools.arr.push_back(tool);}
    auto text=[](const std::string& value){V response=finalResponse();auto output=*response.find("output");auto item=output.arr[0];auto content=*item.find("content");content.arr[0].set("text",V::makeStr(value));item.set("content",content);output.arr[0]=item;response.set("output",output);return response;};
    auto rate=[](const std::vector<std::string>& own,std::set<std::string>& rated){V ratings=V::makeArr();for(const auto& id:own)if(rated.insert(id).second){V item=json(R"({"utility":4,"difficulty":1,"action":"Read the scratch document revision"})");item.set("activity_id",V::makeStr(id));ratings.arr.push_back(item);}V args=V::makeObj();args.set("ratings",ratings);return args.dump();};
    struct Run {ark::AgentSession session;std::vector<std::string> backlog,own;std::set<std::string> rated;std::vector<std::string> statuses;int rounds=0;ark::AssistantResult result;};
    auto execute=[&](Run& run,const std::function<V(Run&,const V&)>& script){
        for(int i=0;i<2;++i){V args=V::makeObj();args.set("actor",actor);run.backlog.push_back(run.session.call("doc_info",args).find("structuredContent")->find("activity_id")->asStr());}
        ark::AssistantConfig config;config.model="offline-feedback";
        try{run.result=ark::runAssistant(config,V::makeStr("Inspect the scratch document"),tools,[&](const std::string& name,const V& args){V scoped=args;scoped.set("actor",actor);auto receipt=run.session.call(name,scoped);if(const auto* id=receipt.find("structuredContent")->find("activity_id"))run.own.push_back(id->asStr());return receipt;},
            [&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Status)run.statuses.push_back(event.text);},nullptr,[&](auto&,const V& request,auto*){++run.rounds;return script(run,request);});}
        catch(const std::exception& error){throw std::runtime_error(std::string("run-scoped HTTP feedback gate failed: ")+error.what());}
    };
    auto rated=[](const Run& run,const std::string& id){for(const auto& row:run.session.document.agentActivity->entries)if(row.find("id")->asStr()==id)return row.find("feedback")!=nullptr;return false;};
    auto reminders=[](const Run& run){std::vector<std::string> out;for(const auto& row:run.result.conversation.arr)if(row.find("role")&&row.find("role")->asStr()=="developer"&&row.find("content")&&row.find("content")->asStr().rfind("Before finishing, submit tool_feedback",0)==0)out.push_back(row.find("content")->asStr());return out;};
    auto mentions=[](const std::string& value,const std::vector<std::string>& ids){for(const auto& id:ids)if(value.find(id)!=std::string::npos)return true;return false;};
    // Own actions rated before the final reply: earlier rows demand no reminder.
    scenario([&]{Run run;execute(run,[&](Run& r,const V&){switch(r.rounds){case 1:return toolResponse("own_read","doc_info","{}");case 2:return toolResponse("own_rating","tool_feedback",rate(r.own,r.rated).c_str());case 3:return text("Inspected and rated.");default:return text("Unexpected reminder round.");}});
        check(run.rounds==3&&run.result.text=="Inspected and rated."&&reminders(run).empty(),"earlier unrated rows of the same actor id do not trigger a reminder");
        check(rated(run,run.own[0])&&!rated(run,run.backlog[0])&&!rated(run,run.backlog[1]),"only this run's action is rated");});
    // Appends a doc_info call to a scripted response, so one round rates and reads.
    auto withRead=[](V response,const std::string& id){auto output=*response.find("output");auto read=output.arr.back();read.set("call_id",V::makeStr(id));read.set("name",V::makeStr("doc_info"));read.set("arguments",V::makeStr(R"({"detail":"revision"})"));output.arr.push_back(read);response.set("output",output);return response;};
    // Ratings plus a verification read after the reminder: the unrated count fell
    // from two to one, so one more reminder lists exactly that read.
    scenario([&]{Run run;execute(run,[&](Run& r,const V&){switch(r.rounds){
            case 1:return withRead(toolResponse("first_read","doc_info","{}"),"second_read");case 2:return text("Summary: the scratch document is empty.");
            case 3:return withRead(toolResponse("first_rating","tool_feedback",rate(r.own,r.rated).c_str()),"verify_read");
            case 4:return text("Feedback recorded.");case 5:return toolResponse("second_rating","tool_feedback",rate(r.own,r.rated).c_str());default:return text("Unexpected extra round.");}});
        const auto sent=reminders(run);check(run.rounds==5&&sent.size()==2,"a reminder follows once more because this run's unrated count fell");
        check(sent[0].find(run.own[0])!=std::string::npos&&sent[0].find(run.own[1])!=std::string::npos&&!mentions(sent[0],run.backlog)&&sent[0].find("2 older unrated")!=std::string::npos,"the first reminder lists this run's actions and only counts the backlog");
        check(sent[1].find(run.own[2])!=std::string::npos&&sent[1].find(run.own[0])==std::string::npos&&!mentions(sent[1],run.backlog),"the next reminder lists exactly the still-pending read of this run");
        check(run.result.text.find("Summary: the scratch document is empty.")!=std::string::npos&&run.result.text.find("Feedback recorded.")!=std::string::npos,"the reply held for feedback remains visible");
        check(rated(run,run.own[0])&&rated(run,run.own[1])&&rated(run,run.own[2])&&!rated(run,run.backlog[0]),"ratings stay confined to this run's actions");});
    // Review finding: a model that rates the listed IDs and makes one new read in
    // every reminder round kept the run reminding forever (Studio has no turn
    // budget). A reminder continues only while the count falls, so this ends.
    scenario([&]{Run run;execute(run,[&](Run& r,const V&){
            if(r.rounds>40)return text("Gave up after repeated reminders.");
            if(r.rounds==1)return withRead(toolResponse("loop_read_1","doc_info","{}"),"loop_read_2");
            if(r.rounds%2==0)return text(r.rounds==2?"Summary: inspected revision 0.":"Rated and verified.");
            const auto suffix=std::to_string(r.rounds);return withRead(toolResponse(("loop_rating_"+suffix).c_str(),"tool_feedback",rate(r.own,r.rated).c_str()),"loop_verify_"+suffix);});
        const auto sent=reminders(run);
        check(sent.size()==2&&run.rounds==6,"rating plus one new read in every round ends once the unrated count stops falling");
        check(run.result.text.find("Gave up")==std::string::npos&&run.result.text.find("tool feedback is still pending for 1 action of this run")!=std::string::npos,"the run ends with its reply and the explicit pending note");
        const auto& outcome=run.result.feedback;check(outcome.t==V::Obj&&outcome.find("state")->asStr()=="pending"&&outcome.find("reminders")->num==2&&outcome.find("run_actions")->num==4&&outcome.find("run_rated")->num==3&&outcome.find("run_pending")->num==1,"the run receipt records the bounded reminders and the read left unrated");
        check(std::any_of(run.statuses.begin(),run.statuses.end(),[](const std::string& s){return s.find("Feedback pending for 1 action of this run")!=std::string::npos;}),"a non-error status reports the pending read");});
    // A reminder answered without any rating: reply shown, rows kept pending.
    scenario([&]{Run run;execute(run,[&](Run& r,const V&){switch(r.rounds){case 1:return toolResponse("silent_read","doc_info","{}");case 2:return text("Summary: inspected revision 0.");default:return text("I did not rate the read.");}});
        check(run.rounds==3&&reminders(run).size()==1,"without an accepted rating the reminder is not repeated");
        check(run.result.text.find("Summary: inspected revision 0.")!=std::string::npos&&run.result.text.find("I did not rate the read.")!=std::string::npos&&run.result.text.find("tool feedback is still pending for 1 action of this run")!=std::string::npos,"the final reply is accepted with an explicit pending-feedback note");
        check(std::any_of(run.statuses.begin(),run.statuses.end(),[](const std::string& s){return s.find("Feedback pending for 1 action of this run")!=std::string::npos;}),"a non-error status reports the pending feedback");
        check(!rated(run,run.own[0])&&run.session.document.agentActivity->entries.size()==3,"pending rows are retained without fabricated ratings");
        check(run.result.feedback.t==V::Obj&&run.result.feedback.find("state")->asStr()=="pending"&&run.result.feedback.find("run_pending")->num==1,"the run receipt records the missing feedback");
    });
    // A retained unrated receipt from an earlier run of the conversation is backlog, never this run's gate.
    scenario([&]{V history=json(R"([{"role":"user","content":"Inspect"},{"type":"function_call","call_id":"earlier","name":"doc_info","arguments":"{}"},{"type":"function_call_output","call_id":"earlier","output":"{\"isError\":false,\"structuredContent\":{\"revision\":0,\"activity_id\":\"earlier-run\",\"activity_project_id\":\"p\",\"feedback_required\":true,\"pending_feedback_ids\":[\"earlier-run\"]}}"},{"role":"user","content":"Thanks"}])");
        ark::AssistantConfig config;config.model="offline-feedback";int rounds=0;
        const auto result=ark::runAssistant(config,history,tools,[](const std::string&,const V&){return json(R"({"isError":false,"structuredContent":{}})");},{},nullptr,[&](auto&,const V&,auto*){++rounds;return text("You are welcome.");});
        check(rounds==1&&result.text=="You are welcome."&&result.feedback.find("state")->asStr()=="no_actions","an earlier run's retained unrated receipt does not gate a later run");});
    if(!failures.empty())throw std::runtime_error(failures);
}
// 042D A/B option: once projected, the request prefix stays byte-identical.
static void stableProjectionChecks(){
    V history=json(R"([{"role":"user","content":"Inspect every bracket."}])");const std::string bulk(8000,'x');
    for(int i=0;i<80;++i){const auto id="old_"+std::to_string(i);V call=V::makeObj();call.set("type",V::makeStr("function_call"));call.set("call_id",V::makeStr(id));call.set("name",V::makeStr("doc_info"));call.set("arguments",V::makeStr("{\"detail\":\"revision\",\"n\":"+std::to_string(i)+"}"));history.arr.push_back(call);
        V output=V::makeObj();output.set("type",V::makeStr("function_call_output"));output.set("call_id",V::makeStr(id));output.set("output",V::makeStr(R"({"isError":false,"structuredContent":{"revision":4,"notes":")"+bulk+std::to_string(i)+R"("}})"));history.arr.push_back(output);}
    ark::AssistantConfig config;config.model="offline-stable";config.projectionStepBytes=64*1024;std::vector<V> inputs;int rounds=0;
    ark::runAssistant(config,history,ark::AgentSession::tools(),[&](const std::string&,const V& args){V out=json(R"({"isError":false,"structuredContent":{"revision":4}})");member(out,"structuredContent").set("n",*args.find("n"));return out;},{},nullptr,
        [&](auto&,const V& request,auto*){inputs.push_back(*request.find("input"));++rounds;return rounds<5?toolResponse(("new_"+std::to_string(rounds)).c_str(),"doc_info",(R"({"detail":"revision","n":)"+std::to_string(100+rounds)+"}").c_str()):finalResponse();});
    check(inputs.size()==5&&inputs[0].arr.front().find("content")->asStr().rfind("ARK_REQUEST_HISTORY_PROJECTION_V1",0)==0,"the oversized history is projected");
    for(size_t k=1;k<inputs.size();++k){const auto& previous=inputs[k-1].arr;const auto& next=inputs[k].arr;bool prefix=next.size()>previous.size();for(size_t i=0;prefix&&i<previous.size();++i)prefix=previous[i].dump()==next[i].dump();check(prefix,"each request extends the previous projected request byte for byte");}
}
// 085A: Studio keeps the projected prefix stable unless the option is "0".
// Both arms replay the same fourteen requests over the same oversized history.
static void stableProjectionDefaultChecks085a(){
    ark::AssistantConfig cloud;cloud.model="offline-stable-default";ark::AssistantConfig local=cloud;local.provider="ollama";
    check(ark::assistantProactiveProjectionBytes(cloud)==512u*1024u&&ark::assistantProactiveProjectionBytes(local)==96u*1024u,"local models keep the smaller projection bound");
    check(ark::assistantProjectionStepOption(cloud,nullptr)==256u*1024u&&ark::assistantProjectionStepOption(cloud,"")==256u*1024u&&ark::assistantProjectionStepOption(local,nullptr)==48u*1024u,"an absent option selects half the proactive bound");
    check(ark::assistantProjectionStepOption(cloud,"0")==0,"0 selects projection in every round");
    check(ark::assistantProjectionStepOption(cloud,"65536")==65536u&&ark::assistantProjectionStepOption(cloud,"1")==16u*1024u&&ark::assistantProjectionStepOption(cloud,"99999999999999999999999")==4u*1024u*1024u,"an explicit step is clamped to its bounds");
    check(ark::assistantProjectionStepOption(cloud,"-5")==256u*1024u&&ark::assistantProjectionStepOption(cloud,"64k")==256u*1024u,"an unparsable option keeps the default");
    struct Reuse {size_t pairs=0,extensions=0,reused=0,sent=0;};
    auto measure=[&](const char* option){
        V history=json(R"([{"role":"user","content":"Inspect every bracket."}])");const std::string bulk(8000,'x'),fresh(30000,'y');
        for(int i=0;i<80;++i){const auto id="old_"+std::to_string(i);V call=V::makeObj();call.set("type",V::makeStr("function_call"));call.set("call_id",V::makeStr(id));call.set("name",V::makeStr("doc_info"));call.set("arguments",V::makeStr("{\"detail\":\"revision\",\"n\":"+std::to_string(i)+"}"));history.arr.push_back(call);
            V output=V::makeObj();output.set("type",V::makeStr("function_call_output"));output.set("call_id",V::makeStr(id));output.set("output",V::makeStr(R"({"isError":false,"structuredContent":{"revision":4,"notes":")"+bulk+std::to_string(i)+R"("}})"));history.arr.push_back(output);}
        auto config=cloud;config.projectionStepBytes=ark::assistantProjectionStepOption(config,option);std::vector<V> inputs;int rounds=0;
        ark::runAssistant(config,history,ark::AgentSession::tools(),[&](const std::string&,const V& args){V out=json(R"({"isError":false,"structuredContent":{"revision":4}})");member(out,"structuredContent").set("n",*args.find("n"));member(out,"structuredContent").set("notes",V::makeStr(fresh+args.find("n")->dump()));return out;},{},nullptr,
            [&](auto&,const V& request,auto*){inputs.push_back(*request.find("input"));++rounds;return rounds<14?toolResponse(("grow_"+std::to_string(rounds)).c_str(),"doc_info",(R"({"detail":"revision","n":)"+std::to_string(100+rounds)+"}").c_str()):finalResponse();});
        Reuse out;
        for(size_t k=1;k<inputs.size();++k){const auto& previous=inputs[k-1].arr;const auto& next=inputs[k].arr;size_t same=0;
            while(same<previous.size()&&same<next.size()&&previous[same].dump()==next[same].dump())++same;
            ++out.pairs;if(same==previous.size()&&next.size()>previous.size())++out.extensions;
            for(size_t i=0;i<next.size();++i){const auto bytes=next[i].dump().size();out.sent+=bytes;if(i<same)out.reused+=bytes;}}
        return out;
    };
    const auto stable=measure(nullptr),moving=measure("0");
    std::cout<<"STABLE_PROJECTION_DEFAULT_085A {\"follow_up_requests\":"<<stable.pairs<<",\"stable_extensions\":"<<stable.extensions<<",\"stable_history_reuse\":"<<(double)stable.reused/(double)stable.sent<<",\"stable_mean_history_bytes\":"<<stable.sent/std::max<size_t>(stable.pairs,1)
        <<",\"every_round_extensions\":"<<moving.extensions<<",\"every_round_history_reuse\":"<<(double)moving.reused/(double)moving.sent<<",\"every_round_mean_history_bytes\":"<<moving.sent/std::max<size_t>(moving.pairs,1)<<",\"provider_tokens_measured\":false}\n";
    check(stable.pairs==13&&moving.pairs==13,"both arms send the same fourteen requests");
    check(stable.extensions<stable.pairs&&stable.extensions+2>=stable.pairs,"the default projects again only after the request grows by its step");
    check(stable.reused*100>=stable.sent*75,"the default shares most history bytes with the previous request");
    check(moving.extensions==0&&moving.reused*100<=moving.sent*50,"projection in every round moves the cut, so each request diverges early");
}
static void batchedCallsKeepOneWritePerResponse(){
    ark::AssistantConfig config;config.model="offline-batch";int rounds=0;std::vector<std::string> executed;
    const auto tools=ark::AgentSession::tools();
    auto result=ark::runAssistant(config,V::makeStr("Edit the bracket"),tools,[&](const std::string& name,const V&){executed.push_back(name);
            V out=json(R"({"isError":false,"structuredContent":{"revision":4}})");if(name=="doc_apply")member(out,"structuredContent").set("revision",V::makeNum(5));return out;},{},nullptr,
        [&](auto&,const V& request,auto*){
            if(++rounds==1){check(request.find("parallel_tool_calls")->b,"responses may batch independent tool calls");
                V response=toolResponse("batch_read","doc_info",R"({"detail":"revision"})");V output=*response.find("output");
                for(const auto& [id,args]:{std::pair{"batch_write_1",R"({"expected_revision":4,"commands":[{"op":"param.set","name":"w","expr":"2"}]})"},std::pair{"batch_write_2",R"({"expected_revision":5,"commands":[{"op":"param.set","name":"h","expr":"3"}]})"}}){
                    V call=V::makeObj();call.set("type",V::makeStr("function_call"));call.set("call_id",V::makeStr(id));call.set("name",V::makeStr("doc_apply"));call.set("arguments",V::makeStr(args));output.arr.push_back(call);}
                response.set("output",output);return response;}
            return finalResponse();});
    auto output=[&](const char* id){for(const auto& item:result.conversation.arr)if(item.find("call_id")&&item.find("call_id")->asStr()==id&&item.find("output"))return item.find("output")->asStr();return std::string();};
    check(executed==std::vector<std::string>{"doc_info","doc_apply"},"a batched read and the first write execute in order");
    check(output("batch_write_2").find("one document write per response")!=std::string::npos,"a second write in the same response is rejected without execution");
    config.parallelToolCalls=false;check(!ark::assistantRequest(config,json(R"([{"role":"user","content":"Inspect"}])"),tools).find("parallel_tool_calls")->b,"hosts can still request serial tool calls");
}
static void payloadAndPerformanceChecks(){
    ark::AgentSession session;ark::AssistantConfig config;config.model="offline-payload";config.reasoningEffort="high";
    config.onboardingPack=ark::agentOnboardingPack({"overview"});auto tools=ark::AgentSession::tools();
    const auto fullPack=ark::agentOnboardingPack({"overview","manufacturing","components","sketch","solids","surfacing","sheet","frames","materials","assembly","motion"});
    const auto receipt=session.call("agent_onboard",json(R"({"topic":"surfacing"})"));
    int rounds=0;std::uint64_t beforeRequest=0,afterRequest=0,beforeInitial=0,afterInitial=0,compactReceiptBytes=0;std::vector<ark::AssistantPerformance> measured;
    auto run=ark::runAssistant(config,V::makeStr("Create a curved enclosure from the functional design intent"),tools,[&](auto&,auto&){std::this_thread::sleep_for(std::chrono::milliseconds(3));return receipt;},
        [&](const auto& event){if(event.kind==ark::AssistantEvent::Usage||event.kind==ark::AssistantEvent::ToolEnd)measured.push_back(event.performance);},nullptr,
        [&](auto&,const V& request,auto*){std::this_thread::sleep_for(std::chrono::milliseconds(8));
            if(++rounds==1){afterInitial=request.dump().size();auto legacy=*request.find("input");legacy.arr.front().set("content",V::makeStr("ARK_PREBAKED_GUIDE_V1\n"+fullPack));beforeInitial=ark::assistantRequest(config,legacy,tools).dump().size();return toolResponse("guide_curves","agent_onboard",R"({"topic":"surfacing"})");}
            const auto& history=request.find("input")->arr;V compact;check(arkjson::parse(history.back().find("output")->str,compact),"compact actual MCP receipt is valid JSON");
            check(!compact.find("content")&&compact.find("structuredContent")->dump()==receipt.find("structuredContent")->dump()&&!compact.find("isError")->b,"only duplicated MCP text is removed and the exact structured receipt survives");
            auto legacy=*request.find("input");legacy.arr.back().set("output",V::makeStr(receipt.dump()));beforeRequest=ark::assistantRequest(config,legacy,tools).dump().size();afterRequest=request.dump().size();compactReceiptBytes=compact.dump().size();return finalResponse();});
    check(beforeRequest>afterRequest&&receipt.dump().size()>compactReceiptBytes,"removing a duplicated MCP receipt reduces the actual next request without discarding evidence");
    check(beforeInitial>afterInitial&&fullPack.size()>config.onboardingPack.size(),"a lazily loaded core guide lowers initial context while all tool schemas remain advertised");
    check(run.performance.providerRequests==2&&run.performance.toolCalls==1&&run.performance.providerMilliseconds>=8&&run.performance.toolMilliseconds>=1,"provider and tool timings are measured independently from real callback boundaries");
    check(run.performance.requestBytes==afterInitial+afterRequest&&run.performance.lastRequestBytes==afterRequest&&run.performance.maxRequestBytes==std::max(afterInitial,afterRequest),"request byte totals and peak count the exact serialized requests once");
    check(run.performance.prefixComparedRequests==1&&run.performance.prefixComparedBytes==afterRequest&&run.performance.prefixReuseBytes>0&&run.performance.prefixReuseBytes<afterRequest&&run.performance.lastPrefixBreak.empty(),"an appended tool round reuses the previous request as an unchanged prefix");
    const auto metrics=ark::assistantContextMetrics(run.performance);check(metrics.find("prefix_reuse_ratio")&&metrics.find("prefix_reuse_ratio")->num>0&&metrics.find("prefix_reuse_ratio")->num<1&&!metrics.find("last_prefix_break"),"request context reports prefix reuse without a divergence for append-only history");
    check(measured.size()==3&&measured[0].providerRequests==1&&measured[1].toolCalls==1&&measured[2].providerRequests==2&&measured[2].toolCalls==1,"existing Usage and ToolEnd events carry cumulative measured performance without extra requests");
    V report=V::makeObj();report.set("tools",V::makeNum(ark::assistantFunctionTools(tools).arr.size()));report.set("tool_schema_bytes",V::makeNum(run.performance.lastToolSchemaBytes));report.set("full_pack_bytes",V::makeNum(fullPack.size()));report.set("core_pack_bytes",V::makeNum(config.onboardingPack.size()));report.set("initial_request_full_pack",V::makeNum(beforeInitial));report.set("initial_request_core_pack",V::makeNum(afterInitial));report.set("receipt_bytes_full",V::makeNum(receipt.dump().size()));report.set("receipt_bytes_compact",V::makeNum(compactReceiptBytes));report.set("next_request_full_receipt",V::makeNum(beforeRequest));report.set("next_request_compact_receipt",V::makeNum(afterRequest));std::cout<<"ASSISTANT_PAYLOAD_BENCHMARK "<<report.dump()<<'\n';
    // Images, annotations and distinct text are not duplicate evidence.
    auto preserve=[&](V original){int calls=0;ark::runAssistant(config,V::makeStr("Preserve tool evidence"),tools,[&](auto&,auto&){return original;},{},nullptr,[&](auto&,const V& request,auto*){if(++calls==1)return toolResponse("evidence","doc_info");V retained;arkjson::parse(request.find("input")->arr.back().find("output")->str,retained);check(retained.dump()==original.dump(),"nonduplicate MCP content and metadata stay complete");return finalResponse();});};
    auto distinct=receipt;auto content=*receipt.find("content");content.arr[0].set("text",V::makeStr("Additional measured evidence"));distinct.set("content",content);preserve(distinct);
    auto annotated=receipt;content=*receipt.find("content");content.arr[0].set("annotations",json(R"({"audience":["assistant"]})"));annotated.set("content",content);preserve(annotated);
    auto visual=receipt;content=*receipt.find("content");content.arr[0].set("text",V::makeStr("Additional visual evidence"));content.arr.push_back(json(R"({"type":"image","mimeType":"image/png","data":"offline-preserved-image"})"));visual.set("content",content);preserve(visual);
    const auto failure=session.call("doc_apply",json(R"({"commands":[{"op":"feature.edit","id":"Missing part","p":{"dx":20}}]})"));rounds=0;
    ark::runAssistant(config,V::makeStr("Retain atomic rejection evidence"),tools,[&](auto&,auto&){return failure;},{},nullptr,[&](auto&,const V& request,auto*){if(++rounds==1)return toolResponse("rejection","doc_apply",R"({"commands":[]})");V retained;arkjson::parse(request.find("input")->arr.back().find("output")->str,retained);check(retained.find("isError")->b&&retained.find("structuredContent")->dump()==failure.find("structuredContent")->dump(),"compaction preserves complete actual rejection diagnostics");return finalResponse();});
    ark::AssistantPerformance interrupted;bool caught=false;
    try{ark::runAssistant(config,V::makeStr("Measure interrupted request"),tools,{},[&](const auto& event){if(event.kind==ark::AssistantEvent::Usage)interrupted=event.performance;},nullptr,[](auto&,auto&,auto*)->V{std::this_thread::sleep_for(std::chrono::milliseconds(3));throw std::runtime_error("offline interrupted transport");});}catch(const ark::AssistantTransportError&){caught=true;}
    check(caught&&interrupted.providerRequests==1&&interrupted.providerMilliseconds>=1&&interrupted.requestBytes>0&&interrupted.toolCalls==0,"failed provider requests retain measured latency and bytes without inventing token usage");
}
static void nestedReceiptChecks(){
    ark::AgentSession session;ark::AssistantConfig config;config.model="offline-batch-payload";const auto tools=ark::AgentSession::tools();
    const auto batch=session.call("query_batch",json(R"({"queries":[{"tool":"doc_info","args":{}},{"tool":"materials_inspect","args":{}},{"tool":"sketch_inspect","args":{"name":"Missing"}}]})"));
    check(!batch.find("isError")->b&&batch.find("structuredContent")->find("results")->arr.size()==3,"actual query_batch supplies nested public MCP receipts");
    const auto publicBytes=batch.dump();for(const auto& row:batch.find("structuredContent")->find("results")->arr)check(row.find("content")->arr[0].find("text")->str==row.find("structuredContent")->dump()&&row.find("elapsed_ms"),"public query_batch contract retains canonical text, structured data and timing");
    auto execute=[&](const V& original,bool mixed){int rounds=0;std::size_t compactBytes=0,beforeRequest=0,afterRequest=0;
        ark::runAssistant(config,V::makeStr("Inspect batch receipts"),tools,[&](auto&,auto&){return original;},{},nullptr,[&](auto&,const V& request,auto*){
            if(++rounds==1)return toolResponse("batch","query_batch",R"({"queries":[{"tool":"doc_info","args":{}}]})");
            V compact;check(arkjson::parse(request.find("input")->arr.back().find("output")->str,compact),"nested compact receipt serializes valid provider JSON");check(!compact.find("content"),"canonical outer escaped copy is removed before nested receipts change");
            const auto& oldRows=original.find("structuredContent")->find("results")->arr;const auto& rows=compact.find("structuredContent")->find("results")->arr;
            check(compact.find("structuredContent")->find("revision")->dump()==original.find("structuredContent")->find("revision")->dump()&&compact.find("isError")->dump()==original.find("isError")->dump(),"batch revision and error semantics survive compaction");
            for(std::size_t i=0;i<rows.size();++i){check(rows[i].find("structuredContent")->dump()==oldRows[i].find("structuredContent")->dump()&&rows[i].find("isError")->dump()==oldRows[i].find("isError")->dump()&&rows[i].find("elapsed_ms")->dump()==oldRows[i].find("elapsed_ms")->dump(),"every nested result retains exact data, errors and measured elapsed time");if(!mixed||i==2)check(!rows[i].find("content"),"plain duplicate nested MCP text is removed");}
            if(mixed){const auto& content=rows[0].find("content")->arr;check(content.size()==2&&content[0].find("text")->str=="Unique batch evidence"&&content[1].find("data")->str=="offline-preserved-image"&&content[1].find("mimeType")->str=="image/png","distinct nested text and image bytes survive beside a removed duplicate");const auto& annotated=rows[1].find("content")->arr;check(annotated.size()==1&&annotated[0].find("annotations")&&annotated[0].find("text")->str==oldRows[1].find("structuredContent")->dump(),"annotated duplicate keeps its content and annotation semantics");}
            compactBytes=compact.dump().size();auto legacy=*request.find("input");legacy.arr.back().set("output",V::makeStr(original.dump()));beforeRequest=ark::assistantRequest(config,legacy,tools).dump().size();afterRequest=request.dump().size();return finalResponse();
        });check(compactBytes<original.dump().size()&&afterRequest<beforeRequest,"nested compaction measurably reduces actual serialized model context");
        if(!mixed){V report=V::makeObj();report.set("receipt_bytes_full",V::makeNum(original.dump().size()));report.set("receipt_bytes_compact",V::makeNum(compactBytes));report.set("next_request_full_receipt",V::makeNum(beforeRequest));report.set("next_request_compact_receipt",V::makeNum(afterRequest));std::cout<<"ASSISTANT_QUERY_BATCH_PAYLOAD_BENCHMARK "<<report.dump()<<'\n';}
    };
    execute(batch,false);check(batch.dump()==publicBytes,"internal model compaction never changes the public MCP value");
    auto mixed=batch;auto& rows=member(member(mixed,"structuredContent"),"results").arr;member(rows[0],"content").arr.push_back(json(R"({"type":"text","text":"Unique batch evidence"})"));member(rows[0],"content").arr.push_back(json(R"({"type":"image","mimeType":"image/png","data":"offline-preserved-image"})"));auto annotated=member(rows[1],"content").arr[0];annotated.set("annotations",json(R"({"audience":["assistant"]})"));member(rows[1],"content").arr.push_back(annotated);member(mixed,"content").arr[0].set("text",V::makeStr(mixed.find("structuredContent")->dump()));execute(mixed,true);
}
static void transientHttpRetryChecks(){
    ark::AssistantConfig config;config.model="offline-retry";auto tools=ark::AgentSession::tools();
    auto counted=[](V response){response.set("usage",json(R"({"input_tokens":10,"output_tokens":2,"total_tokens":12})"));return response;};
    std::vector<std::uint64_t> delays;ark::AssistantRetryHooks hooks;hooks.jitterMilliseconds=[](){return 0u;};hooks.wait=[&](auto delay,const auto*){delays.push_back(delay);};
    int attempts=0,writes=0,checkpoints=0;std::string failedRequest;ark::AgentSession session;std::vector<std::string> retryMessages;V retained;hooks.checkpoint=[&]{++checkpoints;};
    auto recovered=ark::runAssistant(config,V::makeStr("Commit one parameter, then finish the response"),tools,[&](auto& name,auto& args){++writes;return session.call(name,args);},[&](const auto& event){if(event.providerRetry)retryMessages.push_back(event.text);},nullptr,
        [&](auto&,const V& request,auto*){switch(++attempts){case 1:return counted(toolResponse("committed_before_503","doc_apply",R"({"expected_revision":0,"commands":[{"op":"param.set","name":"width","expr":10}]})"));case 2:failedRequest=request.dump();throw ark::AssistantHttpError(503,true,2500,"server_is_overloaded");default:check(request.dump()==failedRequest,"retry resends the byte-identical failed request without consuming history/inbox");return counted(finalResponse());}}, {},[&](const V& history){retained=history;},hooks);
    check(attempts==3&&writes==1&&session.revision==1&&session.document.getParam("width")==10&&recovered.rounds==2,"transient retry never replays previously executed CAD tools or becomes another assistant round");
    check(delays==std::vector<std::uint64_t>{2500}&&checkpoints==1&&retryMessages.size()==3&&retryMessages.front().find("HTTP 503 / retry 1/3")==0&&retryMessages.back().find("Connection recovered")==0,"server minimum delay, host checkpoint and visible retry/recovery statuses are honored");
    check(recovered.usage.totalTokens==24&&recovered.usage.reportedResponses==2&&recovered.usage.missingResponses==1&&recovered.performance.providerRequests==3&&recovered.performance.toolCalls==1,"actual transport attempts are counted while failed-attempt usage remains unknown and successful usage is counted once");
    int callOutputs=0;for(const auto& item:recovered.conversation.arr)if(item.find("type")&&item.find("type")->str=="function_call_output")++callOutputs;check(callOutputs==1,"failed HTTP attempts append no duplicated call receipts");
    attempts=0;delays.clear();ark::AssistantUsage exhaustedUsage;ark::AssistantPerformance exhaustedPerformance;bool exhausted=false;
    try{ark::runAssistant(config,V::makeStr("Bound retries"),tools,{},[&](const auto& event){if(event.kind==ark::AssistantEvent::Usage){exhaustedUsage=event.usage;exhaustedPerformance=event.performance;}},nullptr,[&](auto&,auto&,auto*)->V{++attempts;throw ark::AssistantHttpError(503,true);},{},{},hooks);}catch(const ark::AssistantTransportError&){exhausted=true;}
    check(exhausted&&attempts==4&&delays==std::vector<std::uint64_t>({1000,2000,4000})&&exhaustedUsage.missingResponses==4&&exhaustedPerformance.providerRequests==4,"exactly three exponential retries stop after four failed attempts without a turn/token budget");
    for(unsigned status:{400u,401u,403u,429u,501u}){attempts=0;delays.clear();fails([&]{ark::runAssistant(config,V::makeStr("Do not retry action-required HTTP"),tools,{}, {},nullptr,[&](auto&,auto&,auto*)->V{++attempts;throw ark::AssistantHttpError(status,true);},{},{},hooks);},"nontransient status stays a terminal transport failure");check(attempts==1&&delays.empty(),"invalid input/auth/quota and unrelated HTTP statuses are not automatically repeated");}
    for(const char* code:{"insufficient_quota","subscription_sharing_usage_limit_exceeded","route_not_enabled","model_not_found"}){attempts=0;delays.clear();fails([&]{ark::runAssistant(config,V::makeStr("Do not retry quota/configuration"),tools,{}, {},nullptr,[&](auto&,auto&,auto*)->V{++attempts;throw ark::AssistantHttpError(503,true,{},code);},{},{},hooks);},"action-required code overrides transient status");check(attempts==1&&delays.empty(),"quota/configuration never retries even on a misleading 503");}
    for(unsigned status:{500u,502u,504u}){attempts=0;delays.clear();auto result=ark::runAssistant(config,V::makeStr("Retry an eligible pre-response server failure"),tools,{}, {},nullptr,[&](auto&,auto&,auto*){if(++attempts==1)throw ark::AssistantHttpError(status,true);return counted(finalResponse());},{},{},hooks);check(attempts==2&&result.usage.missingResponses==1,"explicit 500/502/504 pre-response failures recover with one bounded retry");}
    for(auto delay:{std::uint64_t{30001},std::numeric_limits<std::uint64_t>::max()}){attempts=0;delays.clear();bool deferred=false;try{ark::runAssistant(config,V::makeStr("Respect long server wait"),tools,{}, {},nullptr,[&](auto&,auto&,auto*)->V{++attempts;throw ark::AssistantHttpError(503,true,delay);},{},{},hooks);}catch(const ark::AssistantTransportError& error){deferred=std::string(error.what()).find("deferred")!=std::string::npos;}check(deferred&&attempts==1&&delays.empty(),"a valid Retry-After above the supported maximum is deferred rather than clamped to an early retry");}
    std::atomic_bool cancelled=false;attempts=0;delays.clear();auto cancelHooks=hooks;cancelHooks.wait=[&](auto delay,const auto*){delays.push_back(delay);cancelled=true;};
    fails([&]{ark::runAssistant(config,V::makeStr("Cancel recovery"),tools,{}, {},&cancelled,[&](auto&,auto&,auto*)->V{++attempts;throw ark::AssistantHttpError(503,true);},{},{},cancelHooks);},"cancellation interrupts retry backoff");check(attempts==1&&delays.size()==1,"cancelled backoff sends no next provider request");
    cancelled=false;std::atomic_bool waiting=false;attempts=0;const auto began=std::chrono::steady_clock::now();
    std::jthread cancelDuringWait([&](std::stop_token stop){while(!waiting&&!stop.stop_requested())std::this_thread::sleep_for(std::chrono::milliseconds(1));if(stop.stop_requested())return;std::this_thread::sleep_for(std::chrono::milliseconds(10));cancelled=true;});
    fails([&]{ark::runAssistant(config,V::makeStr("Cancel the real short-poll wait"),tools,{},[&](const auto& event){if(event.providerRetry&&event.text.find("HTTP 503 / retry")==0)waiting=true;},&cancelled,[&](auto&,auto&,auto*)->V{++attempts;throw ark::AssistantHttpError(503,true);});},"default retry waiter observes cancellation");
    check(attempts==1&&std::chrono::steady_clock::now()-began<std::chrono::seconds(1),"default bounded wait cancels promptly without sleeping through its delay");
    attempts=0;delays.clear();writes=0;V interruptedHistory;ark::AgentSession interrupted;
    fails([&]{ark::runAssistant(config,V::makeStr("Do not replay an incomplete output stream"),tools,[&](auto& name,auto& args){++writes;return interrupted.call(name,args);},{},nullptr,[&](auto&,auto&,auto*){if(++attempts==1)return counted(toolResponse("before_stream_failure","doc_apply",R"({"expected_revision":0,"commands":[{"op":"param.set","name":"width","expr":10}]})"));throw ark::AssistantTransportError("stream interrupted after output began");},{},[&](const V& history){interruptedHistory=history;},hooks);},"stream failure requires explicit retained-history recovery");
    check(attempts==2&&writes==1&&interrupted.revision==1&&delays.empty()&&interruptedHistory.dump().find("function_call_output")!=std::string::npos,"incomplete streaming or ambiguous transport failures never auto retry or erase prior tool receipts");
    attempts=0;delays.clear();fails([&]{ark::runAssistant(config,V::makeStr("No string-matched retries"),tools,{}, {},nullptr,[&](auto&,auto&,auto*)->V{++attempts;throw std::runtime_error("HTTP 503 text alone");},{},{},hooks);},"ordinary errors are not classified by message text");check(attempts==1&&delays.empty(),"only typed pre-output HTTP errors can enter retry recovery");
    const ark::AssistantHttpError sanitized(503,true,{},"unsafe\ncredential", "unsafe request id", "unsafe\rlabel");check(std::string(sanitized.what()).find("credential")==std::string::npos&&sanitized.errorCode.empty()&&sanitized.requestId.empty(),"HTTP diagnostics contain bounded machine fields and never raw error bodies");
}
int main(int argc,char** argv){try{
    ark::AssistantConfig config;config.model="test-model";
    V tools=json(R"([{"name":"doc_info","description":"Read document","inputSchema":{"type":"object"}}])");
    if(argc==3&&(std::string(argv[1])=="--local-http"||std::string(argv[1])=="--cancel-local-http")){
        config.endpoint=argv[2];config.apiKeyEnv="";config.timeoutSeconds=2;
        std::atomic_bool cancel=false;bool doCancel=std::string(argv[1])=="--cancel-local-http";
        std::jthread trigger([&]{if(doCancel){std::this_thread::sleep_for(std::chrono::milliseconds(150));cancel=true;}});
        auto result=ark::runAssistant(config,V::makeStr("offline transport test"),tools,[](auto&,auto&){return V::makeObj();},{},&cancel);
        std::cout<<result.text<<'\n';return 0;
    }
    auto converted=ark::assistantFunctionTools(tools);
    check(converted.arr.size()==1,"tool count");check(converted.arr[0].find("strict")->b==false,"non-strict extensible geometry schema");
    check(converted.arr[0].find("parameters")->dump()==tools.arr[0].find("inputSchema")->dump(),"preserve schema");
    V conversation=json(R"([{"role":"user","content":"Inspect"}])");
    auto request=ark::assistantRequest(config,conversation,tools);
    check(!request.find("store")->b,"no stored response");check(request.find("parallel_tool_calls")->b,"independent tool calls may share a response");
    check(request.find("include")->arr[0].str=="reasoning.encrypted_content","request portable reasoning");
    check(request.find("instructions")->str.find("agent_onboard")!=std::string::npos,"onboarding instruction");
    const auto policy=request.find("instructions")->str;
    check(policy.find("For an open-ended design brief")!=std::string::npos&&policy.find("coherent editable concept")!=std::string::npos&&policy.find("explicitly unspecified")!=std::string::npos,"open design starts with editable concept geometry instead of mandatory fabrication decisions");
    check(policy.find("Manufacturing and component-library checks are conditional")!=std::string::npos&&policy.find("When the user asks for fabrication readiness")!=std::string::npos&&policy.find("User-specified dimensions, materials, process and functional constraints apply from the beginning")!=std::string::npos,"concept freedom preserves explicit production requests and user constraints");
    check(policy.find("do not force catalogue searches, load calculations or production-route decisions before creating the concept")!=std::string::npos&&policy.find("native fillet/chamfer")!=std::string::npos&&policy.find("Static guides contain no live document state")!=std::string::npos,"concept planning permits curved authoring while retaining revision and evidence authority");
    check(policy.find("actual image pixels")!=std::string::npos&&policy.find("from its path alone")!=std::string::npos,"snapshot observation requires actual supplied pixels");
    check(request.dump().find("OPENAI_API_KEY")==std::string::npos,"credential configuration excluded from request");
    check(request.find("reasoning")==nullptr,"provider default reasoning is omitted");
    auto plan=config;plan.authMode=ark::AssistantAuthMode::ChatGptPlan;plan.model="gpt-6.1-sol";plan.reasoningEffort="low";
    auto planRequest=ark::assistantRequest(plan,conversation,tools);check(planRequest.find("reasoning")->find("effort")->str=="low","explicit reasoning effort is sent");
    check(planRequest.find("tools")->arr.size()==1&&planRequest.find("tools")->arr[0].find("type")->str=="namespace","ChatGPT tools are namespaced");
    plan.reasoningEffort="none";check(ark::assistantRequest(plan,conversation,tools).find("reasoning")->find("effort")->str=="none","plan model-effort support is deferred to account metadata");
    plan.reasoningEffort="ultra";ark::validateAssistantConfig(plan);check(ark::assistantRequest(plan,conversation,tools).find("reasoning")->find("effort")->str=="ultra","account-advertised plan ultra passes through when explicit");
    auto apiEffort=config;apiEffort.model="gpt-6.1-sol";apiEffort.reasoningEffort="none";fails([&]{ark::validateAssistantConfig(apiEffort);},"API-key known model rejects unsupported none effort");
    apiEffort.reasoningEffort="ultra";fails([&]{ark::validateAssistantConfig(apiEffort);},"API-key route rejects nonpublic ultra effort");
    plan.reasoningEffort="low";
    auto invalid=config;invalid.model="";fails([&]{ark::validateAssistantConfig(invalid);},"model required");
    for(auto url:{"http://example.com/v1/responses","http://localhost.evil/v1/responses","https://user:pass@example.com/api","https:///api","https://example.com/api?key=x","https://example.com/api\r\nInjected:x"}){
        invalid=config;invalid.endpoint=url;fails([&]{ark::validateAssistantConfig(invalid);},"reject invalid endpoint");
    }
    for(auto url:{"http://localhost:1234/v1/responses","http://127.0.0.1/v1/responses","http://[::1]:1234/v1/responses"}){
        invalid=config;invalid.endpoint=url;fails([&]{ark::validateAssistantConfig(invalid);},"no credentials on HTTP");
        invalid.apiKeyEnv="";ark::validateAssistantConfig(invalid);check(ark::assistantKeyAvailable(invalid),"unauthenticated local connector");
    }
    invalid=config;invalid.apiKeyEnv="ARK_ASSISTANT_TEST_UNSET_5438D71F";check(!ark::assistantKeyAvailable(invalid),"presence-only missing credential check");
    invalid=config;invalid.maxRounds=33;fails([&]{ark::validateAssistantConfig(invalid);},"round bound");
    auto duplicate=tools;duplicate.arr.push_back(tools.arr[0]);fails([&]{ark::assistantFunctionTools(duplicate);},"duplicate tool rejected");
    int transports=0,calls=0;std::vector<ark::AssistantEvent::Kind> events;
    auto result=ark::runAssistant(config,V::makeStr("Inspect"),tools,[&](auto& name,auto& args){++calls;check(name=="doc_info"&&args.t==V::Obj,"tool dispatch");return json(R"({"revision":42})");},[&](const auto& e){events.push_back(e.kind);},nullptr,[&](const auto&,const auto& body,const auto*){
        ++transports;
        if(transports==1)return toolResponse();
        auto history=body.find("input");check(history->arr.size()==4,"history includes prompt reasoning call result");
        check(history->arr[1].find("encrypted_content")->str=="opaque-reasoning","reasoning roundtrip");
        check(history->arr[3].find("call_id")->str=="call_1","result call ID");
        check(history->arr[3].find("output")->str==R"({"revision":42})","actual tool result propagated");return finalResponse();
    });
    check(calls==1&&transports==2&&result.rounds==2,"bounded two round loop");check(result.text=="Done.","final text");
    check(result.conversation.arr.size()==5,"retain complete history");check(events.size()==7,"status/tool/text and usage events");
    check(result.usage.reportedResponses==0&&result.usage.missingResponses==2,"missing usage is explicitly unknown");
    check(ark::assistantUsageLabel(result.usage).find("unavailable")!=std::string::npos,"unknown usage label");
    auto runWith=[&](V response){return ark::runAssistant(config,V::makeStr("test"),tools,[&](auto&,auto&){++calls;return V{};},{},nullptr,[&](auto&,auto&,auto*){return response;});};
    V reasoningOnly=json(R"({"status":"completed","output":[{"type":"reasoning","id":"rs_no_action","summary":[]}],"usage":{"input_tokens":5940,"output_tokens":20,"total_tokens":5960,"output_tokens_details":{"reasoning_tokens":20}}})");
    ark::AssistantUsage noActionUsage;std::string noActionError;calls=0;
    try{ark::runAssistant(plan,V::makeStr("Create a model"),tools,[&](auto&,auto&){++calls;return V{};},[&](const auto& event){if(event.kind==ark::AssistantEvent::Usage)noActionUsage=event.usage;},nullptr,[&](auto&,auto&,auto*){return reasoningOnly;});}catch(const std::runtime_error& error){noActionError=error.what();}
    check(noActionError.find("without a visible reply or ARK tool call")!=std::string::npos&&noActionUsage.totalTokens==5960&&calls==0,"reasoning-only completed response reports billed usage and clear no-action error");
    int optionalNamespaceCalls=0,planRounds=0;
    auto optionalNamespace=ark::runAssistant(plan,V::makeStr("Inspect"),tools,[&](auto& name,auto&){check(name=="doc_info","optional namespace preserves tool identity");++optionalNamespaceCalls;return V::makeObj();},{},nullptr,[&](auto&,auto&,auto*){return ++planRounds==1?toolResponse("call_optional","doc_info"):finalResponse();});
    check(optionalNamespaceCalls==1&&optionalNamespace.text=="Done.","documented optional namespace still dispatches unique advertised ARK tool");
    int priorCalls=0,priorRounds=0;std::string priorError;
    try{ark::runAssistant(config,V::makeStr("Edit"),tools,[&](auto&,auto&){++priorCalls;return V::makeObj();},{},nullptr,[&](auto&,auto&,auto*){return ++priorRounds==1?toolResponse("call_prior","doc_info"):reasoningOnly;});}catch(const std::runtime_error& error){priorError=error.what();}
    check(priorCalls==1&&priorError.find("Earlier ARK tool calls may have changed")!=std::string::npos,"no final visible reply warns about prior tool calls");
    // Reproduce the direct-plan wire shape: completed output items arrive before
    // a terminal response whose output array is empty. Carry the recovered tool
    // call through the real AgentSession and continue with its actual result.
    ark::AgentSession disposable;V applyTools=json(R"([{"name":"doc_apply","description":"Atomic document edit","inputSchema":{"type":"object"}}])");
    auto doneEvent=[](int index,V item){V event=V::makeObj();event.set("type",V::makeStr("response.output_item.done"));event.set("output_index",V::makeNum(index));event.set("item",std::move(item));return std::string("data: ")+event.dump()+"\n\n";};
    auto terminalEvent=[](int in,int out){V usage=V::makeObj(),response=V::makeObj(),event=V::makeObj();usage.set("input_tokens",V::makeNum(in));usage.set("output_tokens",V::makeNum(out));usage.set("total_tokens",V::makeNum(in+out));response.set("status",V::makeStr("completed"));response.set("output",V::makeArr());response.set("usage",usage);event.set("type",V::makeStr("response.completed"));event.set("response",response);return std::string("data: ")+event.dump()+"\n\n";};
    V doneReason=json(R"({"type":"reasoning","id":"rs_box","summary":[],"encrypted_content":"offline-opaque"})");
    V boxCall=json(R"({"type":"function_call","namespace":"ark","name":"doc_apply","call_id":"call_box"})");
    boxCall.set("arguments",V::makeStr(R"({"expected_revision":0,"commands":[{"op":"feature.add","type":"box","name":"Offline box","p":{"dx":10,"dy":12,"dz":8}}]})"));
    const V firstWire=ark::parseChatGptSse(doneEvent(0,doneReason)+doneEvent(1,boxCall)+terminalEvent(100,10));
    V finalMessage=json(R"({"type":"message","role":"assistant","content":[{"type":"output_text","text":"Box created."}]})");
    const V secondWire=ark::parseChatGptSse(doneEvent(0,finalMessage)+terminalEvent(20,5));
    int wireRounds=0,wireCalls=0;std::vector<ark::AssistantUsage> wireUsage;
    auto modeled=ark::runAssistant(plan,V::makeStr("Create a box"),applyTools,[&](const std::string& name,const V& args){++wireCalls;check(name=="doc_apply","recovered tool identity");return disposable.call(name,args);},[&](const ark::AssistantEvent& event){if(event.kind==ark::AssistantEvent::Usage)wireUsage.push_back(event.usage);},nullptr,[&](const ark::AssistantConfig&,const V& request,const std::atomic_bool*){
        if(++wireRounds==1)return firstWire;
        const auto& history=request.find("input")->arr;check(history.size()==4&&history.back().find("type")->str=="function_call_output","continuation carries recovered call and tool result");
        V returned;check(arkjson::parse(history.back().find("output")->str,returned)&&!returned.find("isError")->b,"real doc_apply succeeded before continuation");return secondWire;
    });
    check(wireCalls==1&&disposable.revision==1&&disposable.document.features.size()==1&&disposable.document.features[0].name=="Offline box","streamed tool item creates exactly one analytic box");
    check(modeled.text=="Box created."&&wireRounds==2&&modeled.usage.totalTokens==135&&modeled.usage.reportedResponses==2&&wireUsage.size()==2&&wireUsage[0].totalTokens==110&&wireUsage[1].totalTokens==135,"full SSE-to-document chain returns text and counts each provider response once");
    calls=0;fails([&]{runWith(toolResponse("call_a","shell_execute"));},"unknown tool rejected");check(calls==0,"unknown tool not executed");
    auto mixed=toolResponse();V outputs=*mixed.find("output");auto bad=toolResponse("call_bad","shell_execute");outputs.arr.push_back(bad.find("output")->arr.back());mixed.set("output",outputs);
    fails([&]{runWith(mixed);},"whole response validated before dispatch");check(calls==0,"no partial dispatch before invalid tool");
    auto incomplete=toolResponse();incomplete.set("status",V::makeStr("incomplete"));fails([&]{runWith(incomplete);},"incomplete rejected");check(calls==0,"incomplete tool not executed");
    auto failed=toolResponse();failed.set("error",json(R"({"message":"provider problem"})"));fails([&]{runWith(failed);},"provider error rejected");
    transports=0;calls=0;
    ark::runAssistant(config,V::makeStr("test"),tools,[&](auto&,auto&){++calls;return V{};},{},nullptr,[&](auto&,const auto& body,auto*){
        if(++transports==1)return toolResponse("call_malformed","doc_info","[]");
        V error;check(arkjson::parse(body.find("input")->arr.back().find("output")->str,error)&&error.find("isError")->b,"malformed args reported back");return finalResponse();
    });check(calls==0,"malformed args not dispatched");
    transports=0;
    ark::runAssistant(config,V::makeStr("test"),tools,[](auto&,auto&)->V{throw std::runtime_error("sensitive error detail");},{},nullptr,[&](auto&,const auto& body,auto*){
        if(++transports==1)return toolResponse();
        auto data=body.find("input")->arr.back().find("output")->str;
        check(data.find("sensitive")==std::string::npos&&data.find("isError")!=std::string::npos,"callback exceptions sanitized");return finalResponse();
    });
    transports=0;
    ark::runAssistant(config,V::makeStr("test"),tools,[](auto&,auto&){return json(R"({"isError":true,"structuredContent":{"error":"Stale revision","revision":17}})");},{},nullptr,[&](auto&,const auto& body,auto*){
        if(++transports==1)return toolResponse();
        V data;check(arkjson::parse(body.find("input")->arr.back().find("output")->str,data),"tool error is JSON");
        check(data.find("isError")->b&&data.find("structuredContent")->find("revision")->num==17,"tool error and revision preserved");return finalResponse();
    });
    std::atomic_bool cancel=true;transports=0;
    fails([&]{ark::runAssistant(config,V::makeStr("test"),tools,{}, {},&cancel,[&](auto&,auto&,auto*){++transports;return finalResponse();});},"early cancellation");check(transports==0,"cancel before network");
    cancel=false;calls=0;fails([&]{ark::runAssistant(config,V::makeStr("test"),tools,[&](auto&,auto&){++calls;return V{};},{},&cancel,[&](auto&,auto&,auto*){cancel=true;return toolResponse();});},"cancel after response");check(calls==0,"no mutation after cancellation");
    invalid=config;invalid.maxRounds=1;
    fails([&]{ark::runAssistant(invalid,V::makeStr("test"),tools,[](auto&,auto&){return V::makeObj();},{},nullptr,[&](auto&,auto&,auto*){return toolResponse();});},"round exhaustion explicit");
    fails([&]{runWith(toolResponse(""));},"missing call ID rejected");
    fails([&]{ark::runAssistant(config,result.conversation,tools,[](auto&,auto&){return V{};},{},nullptr,[&](auto&,auto&,auto*){return toolResponse();});},"reused historical call ID rejected");
    invalid=config;invalid.maxResponseBytes=1024;
    fails([&]{ark::runAssistant(invalid,V::makeStr("test"),tools,{}, {},nullptr,[&](auto&,auto&,auto*){auto huge=finalResponse();huge.set("padding",V::makeStr(std::string(1024,'x')));return huge;});},"response byte bound");
    invalid=config;invalid.maxConversationBytes=1024;
    fails([&]{ark::assistantRequest(invalid,conversation,tools);},"conversation byte bound");
    // Usage across tool rounds includes reasoning and cache only as subsets.
    transports=0;std::vector<ark::AssistantUsage> snapshots;
    auto counted=ark::runAssistant(config,V::makeStr("count"),tools,[](auto&,auto&){return V::makeObj();},
        [&](const auto& e){if(e.kind==ark::AssistantEvent::Usage)snapshots.push_back(e.usage);},nullptr,
        [&](auto&,auto&,auto*){
            V response=++transports==1?toolResponse():finalResponse();
            response.set("usage",json(transports==1?
                R"({"input_tokens":100,"output_tokens":40,"total_tokens":140,"input_tokens_details":{"cached_tokens":80},"output_tokens_details":{"reasoning_tokens":30}})":
                R"({"input_tokens":150,"output_tokens":20,"total_tokens":170,"input_tokens_details":{"cached_tokens":100},"output_tokens_details":{"reasoning_tokens":10}})"));
            return response;
        });
    check(counted.usage.totalTokens==310&&counted.usage.inputTokens==250&&counted.usage.outputTokens==60,"sum provider usage over tool rounds");
    check(counted.usage.cachedInputTokens==180&&counted.usage.reasoningTokens==40,"cache and reasoning subsets");
    check(counted.usage.reportedResponses==2&&!counted.usage.missingResponses,"complete usage evidence");
    check(snapshots.size()==2&&snapshots[0].totalTokens==140&&snapshots[1].totalTokens==310,"usage events are cumulative snapshots");
    check(ark::assistantUsageLabel(counted.usage).find("partial")==std::string::npos,"complete label");
    ark::AssistantUsage session;ark::accumulateAssistantUsage(session,counted.usage);
    ark::accumulateAssistantUsage(session,result.usage);
    check(session.totalTokens==310&&session.missingResponses==2&&ark::assistantUsageLabel(session).find("partial")!=std::string::npos,"mixed provider support yields partial lower bound");
    for(auto malformed:{R"({"input_tokens":-1,"output_tokens":2,"total_tokens":1})",
                        R"({"input_tokens":1.5,"output_tokens":2,"total_tokens":3.5})",
                        R"({"input_tokens":1,"output_tokens":2,"total_tokens":4})",
                        R"({"input_tokens":1,"output_tokens":2,"total_tokens":3,"input_tokens_details":{"cached_tokens":5}})",
                        R"({"input_tokens":1,"output_tokens":2,"total_tokens":3,"output_tokens_details":{"reasoning_tokens":3}})",
                        R"({"input_tokens":1e30,"output_tokens":2,"total_tokens":1e30})"}){
        auto response=finalResponse();response.set("usage",json(malformed));auto r=runWith(response);
        check(r.text=="Done."&&r.usage.missingResponses==1&&!r.usage.reportedResponses&&!r.usage.totalTokens,"malformed usage does not invent tokens or block modeling");
    }
    auto zero=finalResponse();zero.set("usage",json(R"({"input_tokens":0,"output_tokens":0,"total_tokens":0})"));
    check(runWith(zero).usage.reportedResponses==1,"reported zero differs from absent usage");
    auto incompleteCounted=finalResponse();incompleteCounted.set("status",V::makeStr("incomplete"));
    incompleteCounted.set("usage",json(R"({"input_tokens":10,"output_tokens":5,"total_tokens":15})"));
    ark::AssistantUsage partial;
    fails([&]{ark::runAssistant(config,V::makeStr("count"),tools,{},
        [&](const auto& e){if(e.kind==ark::AssistantEvent::Usage)partial=e.usage;},nullptr,
        [&](auto&,auto&,auto*){return incompleteCounted;});},"incomplete response remains rejected");
    check(partial.totalTokens==15,"usage from incomplete response survives via event");
    reasoningChecks();deferredToolChecks();repeatedReadChecks();traceAttributionChecks();traceEffortChecks085a();heldReplyAfterFeedbackChecks();runScopedFeedbackChecks076a();heldResultChecks();stableProjectionChecks();stableProjectionDefaultChecks085a();batchedCallsKeepOneWritePerResponse();requestContextChecks();unratedFeedbackProjectionChecks();payloadAndPerformanceChecks();nestedReceiptChecks();transientHttpRetryChecks();visionChecks();userImageAuthoringChecks();assistantSteeringChecks();std::cout<<checks<<" assistant checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<"assistant test failed: "<<e.what()<<'\n';return 1;}}
