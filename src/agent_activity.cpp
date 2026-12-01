#include "ark/agent_activity.hpp"
#include "ark/bom.hpp"
#include "ark/model.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <chrono>
#include <ctime>

namespace ark {
namespace {
using V=arkjson::Value;
std::string text(const V& value,const char* key){const auto* p=value.find(key);return p?p->asStr():"";}
void require(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
std::string clipped(std::string value,size_t size){if(value.size()<=size)return value;while(size&&(static_cast<unsigned char>(value[size])&0xc0)==0x80)--size;return value.substr(0,size);}
V envelope(V response,const char* key,const V& value){
    if(const auto* data=response.find("structuredContent")){V payload=*data;payload.set(key,value);response.set("structuredContent",payload);if(const auto* content=response.find("content")){V parts=*content;for(auto& part:parts.arr)if(text(part,"type")=="text")part.set("text",V::makeStr(payload.dump()));response.set("content",parts);}}
    else response.set(key,value);return response;
}
// Newest first: actions an agent can still describe precede older backlog that
// earlier conversations left under the same actor id. total is never truncated.
V pendingIds(const AgentActivityLedger& ledger,const V& actor,size_t* total=nullptr){V out=V::makeArr();size_t count=0;const auto owner=text(actor,"id");for(auto row=ledger.entries.rbegin();row!=ledger.entries.rend();++row)if(!row->find("feedback")&&text(*row->find("actor"),"id")==owner){++count;if(out.arr.size()<64)out.arr.push_back(*row->find("id"));}if(total)*total=count;return out;}
// A Single assistant keeps one actor id across conversations. When the rater
// declares its run (Studio sets actor.run per run since 076A), a rating of a row
// from another or an undeclared run is labelled so; a run-less rater keeps the
// earlier labels. Provenance never certifies the rating itself.
std::string provenance(const V& rater,const V& recorded){
    const auto run=text(rater,"run");if(!run.empty()&&text(recorded,"run")!=run)return "same_actor_other_run";
    return text(rater,"model")==text(recorded,"model")?"agent_self_report":"same_role_review_with_changed_model";
}
int score(const V& value,const char* key){const auto* n=value.find(key);require(n&&n->t==V::Num&&std::isfinite(n->num)&&n->num>=1&&n->num<=5&&n->num==std::floor(n->num),"Feedback scores must be integers 1..5");return (int)n->num;}
}
std::uint64_t agentActivitySerial(const Document& d){return d.agentActivity?d.agentActivity->serial:0;}
bool agentActivityFailed(const std::string& tool,const V& result){
    if(const auto* error=result.find("isError");error&&error->t==V::Bool&&error->b)return true;
    const auto* payload=result.find("structuredContent");if(!payload)payload=&result;
    if(tool=="query_batch")if(const auto* rows=payload->find("results");rows&&rows->t==V::Arr)for(const auto& row:rows->arr)if(const auto* failed=row.find("isError");failed&&failed->t==V::Bool&&failed->b)return true;
    if(tool=="doc_preview")if(const auto* valid=payload->find("valid");valid&&valid->t==V::Bool&&!valid->b)return true;
    return false;
}
V agentActivityJson(const std::shared_ptr<AgentActivityLedger>& ledger){
    V out=V::makeObj();out.set("schema",V::makeNum(1));out.set("id",V::makeStr(ledger->id));out.set("serial",V::makeNum((double)ledger->serial));out.set("unrecorded_actions",V::makeNum((double)ledger->unrecordedActions));V rows=V::makeArr();rows.arr=ledger->entries;out.set("entries",rows);return out;
}
std::shared_ptr<AgentActivityLedger> readAgentActivity(const V& value){
    const auto* schema=value.find("schema"),*rows=value.find("entries"),*serial=value.find("serial"),*missing=value.find("unrecorded_actions");
    require(value.t==V::Obj&&schema&&schema->t==V::Num&&schema->num==1&&validBomDocumentId(text(value,"id"))&&rows&&rows->t==V::Arr&&rows->arr.size()<=4096&&serial&&serial->t==V::Num&&serial->num>=0&&serial->num<=9007199254740991.&&serial->num==std::floor(serial->num)&&missing&&missing->t==V::Num&&missing->num>=0&&missing->num<=9007199254740991.&&missing->num==std::floor(missing->num),"Invalid project agent activity ledger");
    auto ledger=std::make_shared<AgentActivityLedger>();ledger->id=text(value,"id");ledger->serial=(std::uint64_t)serial->num;ledger->unrecordedActions=(std::uint64_t)missing->num;std::set<std::string> ids;
    for(const auto& row:rows->arr){require(row.t==V::Obj&&row.find("utc")&&row.find("utc")->t==V::Str&&!row.find("utc")->str.empty()&&row.find("is_error")&&row.find("is_error")->t==V::Bool&&row.dump().size()<=8192&&!text(row,"id").empty()&&ids.insert(text(row,"id")).second&&!text(row,"tool").empty()&&row.find("actor")&&row.find("actor")->t==V::Obj&&row.find("elapsed_ms")&&row.find("elapsed_ms")->t==V::Num&&std::isfinite(row.find("elapsed_ms")->num)&&row.find("elapsed_ms")->num>=0&&row.find("feedback_required")&&row.find("feedback_required")->t==V::Bool,"Invalid measured activity entry");if(const auto* feedback=row.find("feedback")){score(*feedback,"utility");score(*feedback,"difficulty");require(!text(*feedback,"action").empty(),"Feedback needs an action description");}ledger->entries.push_back(row);}
    return ledger;
}
V recordAgentActivity(Document& d,const std::string& tool,const V& args,const V& actor,V result,std::uint64_t before,std::uint64_t after,double elapsed){
    // Successful pages deliver bytes from an action that was already audited.
    // Failed continuations still enter the ledger with their own diagnostic.
    if(tool=="query_batch"&&args.find("page")&&!args.find("queries")&&!agentActivityFailed(tool,result))return result;
    if(!d.agentActivity){d.agentActivity=std::make_shared<AgentActivityLedger>();d.agentActivity->id=newBomDocumentId();}
    auto& log=*d.agentActivity;++log.serial;
    // Logging does not stop CAD work or discard old evidence when capacity is
    // reached; a measured gap counter explicitly invalidates completeness.
    if(log.entries.size()>=4096){++log.unrecordedActions;return envelope(std::move(result),"activity_capture_error",V::makeStr("Project activity capacity reached; prior records retained and unrecorded_actions increased."));}
    V row=V::makeObj(),identity=V::makeObj(),operations=V::makeArr();const auto id=log.id+"/action/"+newBomDocumentId().substr(4);
    const auto now=std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc,&now);
#else
    gmtime_r(&now,&utc);
#endif
    char stamp[32]{};std::strftime(stamp,sizeof stamp,"%Y-%m-%dT%H:%M:%SZ",&utc);row.set("utc",V::makeStr(stamp));
    row.set("id",V::makeStr(id));row.set("tool",V::makeStr(tool));for(const auto* key:{"kind","id","role","model","run"})if(const auto* value=actor.find(key);value&&value->t==V::Str)identity.set(key,V::makeStr(clipped(value->str,256)));row.set("actor",identity);row.set("revision_before",V::makeNum((double)before));row.set("revision_after",V::makeNum((double)after));row.set("elapsed_ms",V::makeNum(std::max(0.,elapsed)));row.set("timing_scope",V::makeStr("host core call; excludes provider and UI queue wait"));
    const auto* payload=result.find("structuredContent");if(!payload)payload=&result;const auto* error=result.find("isError");const bool outerFailed=error&&error->t==V::Bool&&error->b;bool actionFailed=outerFailed;
    if(tool=="query_batch"&&!outerFailed&&payload->find("delivery")&&payload->find("complete")){
        row.set("delivery",*payload->find("delivery"));row.set("result_complete",*payload->find("complete"));
        if(!payload->find("complete")->b)row.set("outcome",V::makeStr("partial_delivery"));
    }
    if(tool=="query_batch")if(const auto* results=payload->find("results");results&&results->t==V::Arr){
        size_t failures=0,outlines=0;
        for(const auto& result:results->arr){
            if(const auto* failed=result.find("isError");failed&&failed->t==V::Bool&&failed->b)++failures;
            else if(const auto* detail=result.find("structuredContent");detail&&text(*detail,"delivery")=="outline")++outlines;
        }
        actionFailed=actionFailed||failures!=0;
        row.set("query_count",V::makeNum((double)results->arr.size()));row.set("error_count",V::makeNum((double)failures));
        row.set("outline_count",V::makeNum((double)outlines));
        row.set("outcome",V::makeStr(outerFailed?"failed":failures?(failures==results->arr.size()?"all_failed":"partial_failure"):outlines?"partial_delivery":"success"));
        V diagnostics=V::makeArr();size_t omitted=0;const auto* queries=args.find("queries");
        for(size_t i=0;i<results->arr.size();++i){const auto& result=results->arr[i];const auto* failed=result.find("isError");if(!failed||failed->t!=V::Bool||!failed->b)continue;
            V diagnostic=V::makeObj();diagnostic.set("query_index",V::makeNum((double)i));if(queries&&queries->t==V::Arr&&i<queries->arr.size())diagnostic.set("tool",V::makeStr(clipped(text(queries->arr[i],"tool"),80)));
            const auto* detail=result.find("structuredContent");if(!detail)detail=&result;for(const char* key:{"error_code","error"})if(const auto* value=detail->find(key);value&&value->t==V::Str)diagnostic.set(key,V::makeStr(clipped(value->str,256)));
            V retained=diagnostics;retained.arr.push_back(diagnostic);V measured=row;measured.set("query_errors",retained);if(measured.dump().size()<=7000)diagnostics=std::move(retained);else ++omitted;
        }
        row.set("query_errors",diagnostics);if(omitted)row.set("query_errors_omitted",V::makeNum((double)omitted));
    }
    // A rejected preview is a successful tool call carrying a failed candidate;
    // record the candidate rejection so progress views do not report it as success.
    const V* rejectedCandidate=nullptr;
    if(tool=="doc_preview"&&!outerFailed)if(const auto* valid=payload->find("valid");valid&&valid->t==V::Bool&&!valid->b){
        actionFailed=true;row.set("outcome",V::makeStr("candidate_rejected"));if(const auto* candidate=payload->find("candidate_result");candidate&&candidate->t==V::Obj)rejectedCandidate=candidate;
    }
    row.set("is_error",V::makeBool(actionFailed));for(const auto* key:{"error_code","error","geometry_recomputed","geometry_changed"})if(const auto* value=payload->find(key)){if(value->t==V::Str)row.set(key,V::makeStr(clipped(value->str,512)));else if(value->t==V::Bool)row.set(key,*value);}
    if(rejectedCandidate)for(const auto* key:{"error_code","error"})if(const auto* value=rejectedCandidate->find(key);value&&value->t==V::Str&&!row.find(key))row.set(key,V::makeStr(clipped(value->str,512)));
    if(const auto* computed=payload->find("geometry_recomputed");computed&&computed->t==V::Bool){row.set("evaluation_ms",V::makeNum(computed->b&&payload->find("recompute_ms")?payload->find("recompute_ms")->asNum():0));if(computed->b)for(const auto* key:{"features_evaluated","features_reused"})if(const auto* value=payload->find(key))row.set(key,*value);}
    if(const auto* commands=args.find("commands");commands&&commands->t==V::Arr){row.set("command_count",V::makeNum((double)commands->arr.size()));for(const auto& c:commands->arr)if(operations.arr.size()<16)operations.arr.push_back(V::makeStr(clipped(text(c,"op"),80)));}row.set("operations",operations);row.set("feedback_required",V::makeBool(true));if(tool=="bom_review"&&!actionFailed)row.set("bom_review",*payload);
    if(tool=="team_context"&&!actionFailed)if(const auto* roles=payload->find("roles");roles&&roles->t==V::Arr){V metrics=V::makeArr();for(const auto& role:roles->arr){if(metrics.arr.size()>=8)break;const auto* context=role.find("request_context");if(!context||context->t!=V::Obj)continue;V item=V::makeObj();item.set("role",V::makeStr(clipped(text(role,"id"),80)));V values=V::makeObj();for(const auto& field:context->obj)if(field.second.t==V::Num||field.second.t==V::Bool)values.set(field.first,field.second);item.set("metrics",values);metrics.arr.push_back(item);}V measured=row;measured.set("request_context",metrics);if(measured.dump().size()<=8192)row=std::move(measured);else row.set("request_context_omitted",V::makeBool(true));}
    log.entries.push_back(row);size_t pendingCount=0;
    result=envelope(std::move(result),"pending_feedback_ids",pendingIds(log,actor,&pendingCount));result=envelope(std::move(result),"pending_feedback_count",V::makeNum((double)pendingCount));result=envelope(std::move(result),"activity_updated",V::makeBool(true));result=envelope(std::move(result),"activity_id",V::makeStr(id));result=envelope(std::move(result),"activity_project_id",V::makeStr(log.id));if((tool=="doc_load"||tool=="doc_new")&&!actionFailed)result=envelope(std::move(result),"activity_boundary",V::makeBool(true));return envelope(std::move(result),"feedback_required",V::makeBool(true));
}
V inspectAgentActivity(const Document& d,const V& args){
    require(args.t==V::Obj,"Activity inspection needs an object");size_t offset=0,limit=32;bool pending=false;std::string selectedActor;
    for(const auto& [key,value]:args.obj){if(key=="actor_id"){require(value.t==V::Str&&!value.str.empty()&&value.str.size()<=256,"actor_id must be bounded text");selectedActor=value.str;}else if(key=="pending_only"){require(value.t==V::Bool,"pending_only must be boolean");pending=value.b;}else if(key=="offset"||key=="limit"){require(value.t==V::Num&&std::isfinite(value.num)&&value.num==std::floor(value.num)&&value.num>=(key=="limit"?1:0)&&value.num<=(key=="limit"?100:1000000),"Invalid activity pagination");(key=="limit"?limit:offset)=(size_t)value.num;}else require(false,"Unknown activity inspection argument");}
    V out=V::makeObj(),rows=V::makeArr();size_t selected=0,unrated=0;if(d.agentActivity)for(const auto& row:d.agentActivity->entries){if(!selectedActor.empty()&&text(*row.find("actor"),"id")!=selectedActor)continue;const bool missing=!row.find("feedback");unrated+=missing;if(pending&&!missing)continue;if(selected>=offset&&rows.arr.size()<limit)rows.arr.push_back(row);++selected;}
    out.set("schema",V::makeStr("ark.agent-activity.v1"));out.set("entries",rows);out.set("total_matching",V::makeNum((double)selected));out.set("pending_feedback",V::makeNum((double)unrated));out.set("offset",V::makeNum((double)offset));out.set("partial",V::makeBool(rows.arr.size()!=selected));out.set("serial",V::makeNum((double)agentActivitySerial(d)));out.set("unrecorded_actions",V::makeNum(d.agentActivity?(double)d.agentActivity->unrecordedActions:0));out.set("feedback_authority",V::makeStr("subjective agent self-report; measured outcomes/times are separate"));return out;
}
V rateAgentActivity(Document& d,const V& args,const V& actor){
    const auto* ratings=args.find("ratings");require(args.t==V::Obj&&args.obj.size()==1&&ratings&&ratings->t==V::Arr&&!ratings->arr.empty()&&ratings->arr.size()<=64,"tool_feedback requires 1..64 ratings");require(d.agentActivity&&!text(actor,"id").empty(),"Feedback requires the recorded actor identity");
    // Atomic batch (the 042D report ratings rely on it): every item is checked,
    // each failure is named by index and activity_id, and nothing is recorded
    // unless all items pass. The model can correct the batch in one retry.
    std::vector<std::pair<size_t,V>> updates;std::set<std::string> unique;V rejected=V::makeArr(),alreadyRated=V::makeArr();std::string reasons;
    for(size_t index=0;index<ratings->arr.size();++index){const auto& rating=ratings->arr[index];const auto id=rating.t==V::Obj?text(rating,"activity_id"):std::string();std::string code,reason;auto found=d.agentActivity->entries.end();
        auto reject=[&](const char* kind,std::string why){if(code.empty()){code=kind;reason=std::move(why);}};
        if(rating.t!=V::Obj)reject("not_object","each rating must be an object");
        else{
            for(const auto& field:rating.obj)if(field.first!="activity_id"&&field.first!="utility"&&field.first!="difficulty"&&field.first!="action"&&field.first!="issue"&&field.first!="wished_tool"&&field.first!="wished_options")reject("unknown_field","unknown feedback field "+clipped(field.first,64));
            if(id.empty())reject("missing_activity_id","activity_id is required");
            else if(!unique.insert(id).second)reject("repeated","activity_id is repeated in this batch");
            else{found=std::find_if(d.agentActivity->entries.begin(),d.agentActivity->entries.end(),[&](const V& row){return text(row,"id")==id;});
                if(found==d.agentActivity->entries.end())reject("not_found","activity not found in this project");
                else if(text(*found->find("actor"),"id")!=text(actor,"id"))reject("other_actor","belongs to another actor; an agent can only rate its own actual tool use");
                else if(found->find("feedback")){reject("already_rated","already rated; the original rating is immutable");alreadyRated.arr.push_back(V::makeStr(id));}}
            for(const char* key:{"utility","difficulty"}){const auto* n=rating.find(key);if(!n||n->t!=V::Num||!std::isfinite(n->num)||n->num<1||n->num>5||n->num!=std::floor(n->num))reject("invalid_score",std::string(key)+" must be an integer 1..5");}
            if(text(rating,"action").empty())reject("missing_action","describe the actual action being rated");
            for(const char* key:{"action","issue","wished_tool","wished_options"})if(const auto* value=rating.find(key);value&&(value->t!=V::Str||value->str.size()>512))reject("invalid_text",std::string(key)+" must be text of at most 512 bytes");
        }
        if(!code.empty()){V item=V::makeObj();item.set("index",V::makeNum((double)index));item.set("activity_id",V::makeStr(clipped(id,256)));item.set("reason_code",V::makeStr(code));item.set("reason",V::makeStr(reason));rejected.arr.push_back(item);if(reasons.size()<6144)reasons+=(reasons.empty()?"":"; ")+std::string("item ")+std::to_string(index)+" activity_id \""+clipped(id,256)+"\": "+reason;continue;}
        V feedback=V::makeObj();for(const auto& [key,value]:rating.obj)if(key!="activity_id")feedback.set(key,value);feedback.set("rated_by",actor);feedback.set("provenance",V::makeStr(provenance(actor,*found->find("actor"))));updates.emplace_back((size_t)(found-d.agentActivity->entries.begin()),feedback);}
    size_t pendingCount=0;
    if(!rejected.arr.empty()){V detail=V::makeObj();detail.set("recorded",V::makeBool(false));detail.set("rejected_ratings",rejected);if(!alreadyRated.arr.empty())detail.set("already_rated_ids",alreadyRated);detail.set("pending_feedback_ids",pendingIds(*d.agentActivity,actor,&pendingCount));detail.set("pending_feedback_count",V::makeNum((double)pendingCount));
        throw AgentActivityFeedbackError("tool_feedback rejected the whole batch; nothing was recorded. Correct or remove these items and resubmit: "+reasons+".",std::move(detail));}
    V out=V::makeObj(),rated=V::makeArr();for(auto& update:updates){auto& row=d.agentActivity->entries[update.first];rated.arr.push_back(*row.find("id"));row.set("feedback",update.second);row.set("feedback_required",V::makeBool(false));}++d.agentActivity->serial;out.set("rated_ids",rated);out.set("pending_feedback_ids",pendingIds(*d.agentActivity,actor,&pendingCount));out.set("pending_feedback_count",V::makeNum((double)pendingCount));out.set("geometry_unchanged",V::makeBool(true));out.set("serial",V::makeNum((double)d.agentActivity->serial));return out;
}
void appendAgentActivityTools(V& tools){
    for(const auto& entry:std::vector<std::pair<const char*,const char*>>{{"activity_info",R"({"type":"object","properties":{"actor_id":{"type":"string","minLength":1,"maxLength":256},"offset":{"type":"integer","minimum":0,"maximum":1000000},"limit":{"type":"integer","minimum":1,"maximum":100},"pending_only":{"type":"boolean"}},"additionalProperties":false})"},{"tool_feedback",R"({"type":"object","properties":{"ratings":{"type":"array","minItems":1,"maxItems":64,"items":{"type":"object","properties":{"activity_id":{"type":"string"},"utility":{"type":"integer","minimum":1,"maximum":5},"difficulty":{"type":"integer","minimum":1,"maximum":5},"action":{"type":"string","minLength":1,"maxLength":512},"issue":{"type":"string","maxLength":512},"wished_tool":{"type":"string","maxLength":512},"wished_options":{"type":"string","maxLength":512}},"required":["activity_id","utility","difficulty","action"],"additionalProperties":false}}},"required":["ratings"],"additionalProperties":false})"}}){V tool=V::makeObj(),schema,annotations=V::makeObj();arkjson::parse(entry.second,schema);tool.set("name",V::makeStr(entry.first));tool.set("description",V::makeStr(std::string(entry.first)=="activity_info"?"Read paginated project action timings/outcomes and pending agent feedback; no geometry or prompt payload. Ratings are subjective and do not certify design quality.":"Record mandatory self-feedback for actual activity IDs returned by your tools, in batches before task completion. Utility 1=unhelpful,5=effective; difficulty 1=easy,5=very difficult. Describe the action and optionally issues, wished tools/options. Only your own unscored project actions; immutable ratings, no geometry revision change."));tool.set("inputSchema",schema);annotations.set("readOnlyHint",V::makeBool(std::string(entry.first)=="activity_info"));tool.set("annotations",annotations);tools.arr.push_back(tool);}
}
}
