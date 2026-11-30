#pragma once
#include "ark/json.hpp"
#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <vector>
namespace ark {
// Defined in onboarding.cpp; also part of every in-app route's provider instructions.
const char* agentDesignBriefPolicy() noexcept;
// Only source-owned static guides are replaced. User messages, model responses,
// tool calls/results and unrelated developer instructions remain untouched.
inline void refreshAssistantOnboarding075D(arkjson::Value& conversation,const std::string& pack){
    if(pack.empty()||conversation.t!=arkjson::Value::Arr)return;
    constexpr const char* marker="ARK_PREBAKED_GUIDE_V1\n";
    const std::string current=marker+pack;bool found=false;
    for(auto item=conversation.arr.begin();item!=conversation.arr.end();){
        const auto* role=item->find("role");const auto* content=item->find("content");
        if(role&&role->asStr()=="developer"&&content&&content->t==arkjson::Value::Str&&content->str.rfind(marker,0)==0){
            if(found){item=conversation.arr.erase(item);continue;}
            found=true;if(content->str!=current)item->set("content",arkjson::Value::makeStr(current));
        }
        ++item;
    }
    if(!found){auto guide=arkjson::Value::makeObj();guide.set("role",arkjson::Value::makeStr("developer"));guide.set("content",arkjson::Value::makeStr(current));conversation.arr.insert(conversation.arr.begin(),std::move(guide));}
}
namespace onboarding_delta_083d {
using V=arkjson::Value;
inline std::string text(const V& value,const char* key){const auto* item=value.find(key);return item&&item->t==V::Str?item->str:std::string();}
inline void stripRevisions(V& value){
    if(value.t==V::Obj){value.obj.erase(std::remove_if(value.obj.begin(),value.obj.end(),[](const auto& entry){return entry.first=="expected_revision";}),value.obj.end());for(auto& entry:value.obj)stripRevisions(entry.second);}
    else if(value.t==V::Arr)for(auto& item:value.arr)stripRevisions(item);
}
// Identity, live-state declarations and host activity/feedback fields stay in
// every receipt: history projection (staticGuide) and the feedback gate use them.
inline bool kept(const std::string& key){
    for(const char* name:{"product","version","iteration_code","topic","detail","document_state_included","document","shared_sections_omitted","ark_repeat_notice","team_progress"})if(key==name)return true;
    for(const char* prefix:{"activity","feedback","pending_feedback"})if(key.rfind(prefix,0)==0)return true;
    return false;
}
struct Pack {
    std::vector<std::string> order;                                   // pack topics in order
    std::map<std::string,std::vector<std::pair<std::string,std::string>>> values; // key -> (topic, serialized value)
    bool read(const std::string& source){
        V pack;if(source.empty()||!arkjson::parse(source,pack)||pack.t!=V::Obj)return false;
        const auto* topics=pack.find("topics");if(!topics||topics->t!=V::Arr)return false;
        for(const auto& guide:topics->arr){if(guide.t!=V::Obj)return false;const auto name=text(guide,"topic");if(name.empty())return false;order.push_back(name);
            for(const auto& entry:guide.obj)if(entry.first!="topic")values[entry.first].emplace_back(name,entry.second.dump());}
        return true;
    }
    bool preloaded(const std::string& topic)const{return std::find(order.begin(),order.end(),topic)!=order.end();}
};
// One successful static guide payload not covered by the pack. Returns false
// (payload untouched) unless at least one section was omitted.
inline bool deltaGuide(V& guide,const Pack& pack){
    if(guide.t!=V::Obj||guide.find("document")||guide.find("shared_sections_omitted"))return false;
    const auto* state=guide.find("document_state_included");
    if(text(guide,"detail")!="guide"||!state||state->t!=V::Bool||state->b||text(guide,"product")!="ARK"||text(guide,"version").empty()||text(guide,"iteration_code").empty())return false;
    const auto topic=text(guide,"topic");if(topic.empty()||pack.preloaded(topic))return false;
    std::map<std::string,std::vector<std::string>> from;std::vector<std::string> instructions,omitted;
    for(const auto& entry:guide.obj){if(kept(entry.first))continue;
        V comparable=entry.second;stripRevisions(comparable);const auto bytes=comparable.dump();std::string source;
        if(const auto found=pack.values.find(entry.first);found!=pack.values.end())for(const auto& [name,value]:found->second)if(value==bytes){source=name;break;}
        if(!source.empty())from[source].push_back(entry.first);
        else if(entry.first=="design_start"&&entry.second.t==V::Str&&entry.second.str==agentDesignBriefPolicy())instructions.push_back(entry.first);
        else continue;
        omitted.push_back(entry.first);
    }
    if(omitted.empty())return false;
    guide.obj.erase(std::remove_if(guide.obj.begin(),guide.obj.end(),[&](const auto& entry){return std::find(omitted.begin(),omitted.end(),entry.first)!=omitted.end();}),guide.obj.end());
    V marker=V::makeObj(),keys=V::makeObj();
    for(const auto& name:pack.order)if(const auto found=from.find(name);found!=from.end()){V list=V::makeArr();for(const auto& key:found->second)list.arr.push_back(V::makeStr(key));keys.set(name,std::move(list));}
    marker.set("location",V::makeStr("ARK_PREBAKED_GUIDE_V1 developer message"));
    if(!keys.obj.empty())marker.set("keys",std::move(keys));
    if(!instructions.empty()){V list=V::makeArr();for(const auto& key:instructions)list.arr.push_back(V::makeStr(key));marker.set("provider_instructions",std::move(list));}
    marker.set("rule",V::makeStr("Each omitted section has the value of that key in the named preloaded topic, or in the provider instructions, and applies to this topic."));
    guide.set("shared_sections_omitted",std::move(marker));
    return true;
}
// MCP repeats structuredContent as text. Rewrite a text part only where it was
// that exact duplicate; any other text means the receipt is left unchanged.
inline bool textMirrors(const V& envelope,const std::string& bytes){
    const auto* content=envelope.find("content");if(!content)return true;if(content->t!=V::Arr)return false;
    for(const auto& part:content->arr)if(part.t==V::Obj&&text(part,"type")=="text"&&text(part,"text")!=bytes)return false;
    return true;
}
inline void mirror(V& envelope){
    const auto* data=envelope.find("structuredContent");const auto* content=envelope.find("content");if(!data||!content||content->t!=V::Arr)return;
    V parts=*content;const auto bytes=data->dump();for(auto& part:parts.arr)if(part.t==V::Obj&&text(part,"type")=="text")part.set("text",V::makeStr(bytes));envelope.set("content",std::move(parts));
}
inline bool successful(const V& envelope){const auto* error=envelope.find("isError");return envelope.t==V::Obj&&error&&error->t==V::Bool&&!error->b&&!envelope.find("error");}
// Applies the delta to a guide envelope; false leaves it byte-identical.
inline bool deltaEnvelope(V& envelope,const Pack& pack){
    if(!successful(envelope))return false;const auto* data=envelope.find("structuredContent");if(!data||data->t!=V::Obj||!textMirrors(envelope,data->dump()))return false;
    V guide=*data;if(!deltaGuide(guide,pack))return false;
    envelope.set("structuredContent",std::move(guide));mirror(envelope);return true;
}
}
// 083D: in an in-app route that preloaded `pack`, an on-demand static guide for
// another topic returns only its own sections. A top-level section whose value
// equals (after the pack's expected_revision stripping) that key's value in a
// preloaded topic, or the design-brief policy already in the provider
// instructions, is omitted and named under shared_sections_omitted. Covers a
// direct agent_onboard receipt and agent_onboard rows of a query_batch that
// match their query and select no fields/paths. Errors, full/live guides,
// preloaded topics, unidentified receipts and any receipt whose text is not the
// exact structuredContent duplicate are returned unchanged. External MCP
// clients, ark-mcp and pack-less isolated specialists never call this.
inline arkjson::Value assistantOnboardingDelta083D(const std::string& tool,const arkjson::Value& args,arkjson::Value receipt,const std::string& pack){
    using V=arkjson::Value;namespace d=onboarding_delta_083d;
    if(pack.empty()||(tool!="agent_onboard"&&tool!="query_batch")||!d::successful(receipt))return receipt;
    d::Pack loaded;
    if(tool=="agent_onboard"){if(loaded.read(pack))d::deltaEnvelope(receipt,loaded);return receipt;}
    const auto* queries=args.t==V::Obj?args.find("queries"):nullptr;
    // Most batches hold no onboarding row: skip them before reading the pack.
    if(!queries||queries->t!=V::Arr||std::none_of(queries->arr.begin(),queries->arr.end(),[](const V& query){return query.t==V::Obj&&d::text(query,"tool")=="agent_onboard";}))return receipt;
    const auto* data=receipt.find("structuredContent");if(!data||data->t!=V::Obj||!d::textMirrors(receipt,data->dump()))return receipt;
    const auto* rows=data->find("results");
    if(!rows||rows->t!=V::Arr||queries->arr.size()!=rows->arr.size()||!loaded.read(pack))return receipt;
    V results=*rows;bool changed=false;
    for(std::size_t i=0;i<results.arr.size();++i){const auto& query=queries->arr[i];auto& row=results.arr[i];
        if(query.t!=V::Obj||d::text(query,"tool")!="agent_onboard"||query.find("fields")||query.find("paths")||row.t!=V::Obj)continue;
        if(const auto* index=row.find("query_index");index&&(index->t!=V::Num||index->num!=(double)i))continue;
        if(row.find("tool")&&d::text(row,"tool")!="agent_onboard")continue;
        const auto* values=query.find("args");if(!values||values->t!=V::Obj)continue;
        const auto requested=d::text(*values,"topic").empty()?std::string("overview"):d::text(*values,"topic");
        const auto* guide=row.find("structuredContent");if(!guide||d::text(*guide,"topic")!=requested)continue;
        changed=d::deltaEnvelope(row,loaded)||changed;
    }
    if(!changed)return receipt;
    V updated=*data;updated.set("results",std::move(results));receipt.set("structuredContent",std::move(updated));d::mirror(receipt);return receipt;
}
}
