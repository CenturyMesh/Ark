// 042D tool layer: query_batch dataflow (references, paths, byte caps) and the
// per-revision doc_info digest. Synthetic box fixtures only.
#include "ark/agent.hpp"
#include "ark/result_path.hpp"
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace {
using namespace ark;using V=arkjson::Value;size_t checks=0;
void check(bool ok,const std::string& why){++checks;if(!ok)throw std::runtime_error(why);}
const V& field(const V& value,const char* key){const auto* found=value.find(key);if(!found)throw std::runtime_error(std::string("Missing receipt field: ")+key+" in "+value.dump().substr(0,600));return *found;}
V json(const std::string& text){V value;if(!arkjson::parse(text,value))throw std::runtime_error("Invalid synthetic fixture JSON");return value;}
V accepted(V value){check(!field(value,"isError").b,value.dump().substr(0,800));return field(value,"structuredContent");}
V call(AgentSession& s,const char* tool,const std::string& args){return accepted(s.call(tool,json(args)));}
bool rejected(AgentSession& s,const char* tool,const std::string& args,const std::string& text){auto result=s.call(tool,json(args));return field(result,"isError").b&&result.dump().find(text)!=std::string::npos;}
V applyCommands(AgentSession& s,const std::string& commands){V args=V::makeObj();args.set("expected_revision",V::makeNum((double)s.revision));args.set("commands",json(commands));args.set("detail",V::makeStr("changes"));return accepted(s.call("doc_apply",args));}
void setup(AgentSession& s,int count){s.suppressIterationHistory();s.suppressFailureCapture();std::string commands="[";for(int i=0;i<count;++i){if(i)commands+=",";commands+=R"({"op":"feature.add","type":"box","name":"Box )"+std::to_string(i+1)+R"(","p":{"dx":4,"dy":5,"dz":6}})";}commands+=",{\"op\":\"param.set\",\"name\":\"width\",\"expr\":\"12\"}]";applyCommands(s,commands);}
const V& row(const V& batch,size_t index){return field(batch,"results").arr.at(index);}

void resultPaths(){
    const auto value=json(R"({"features":[{"id":1,"name":"A"},{"id":2},{"id":3,"name":"C"}],"count":3})");V out;std::string where;
    check(selectResultPath(value,"features[].id",out,where)&&out.dump()=="[1,2,3]","[] maps each element");
    check(selectResultPath(value,"features[1:].id",out,where)&&out.dump()=="[2,3]","[a:] selects an open range");
    check(selectResultPath(value,"features[].name",out,where)&&out.dump()==R"(["A",null,"C"])","an absent field inside a map is null");
    check(selectResultPath(value,"features[2].name",out,where)&&out.str=="C","[n] selects one element");
    check(!selectResultPath(value,"missing",out,where)&&where.find("available: features, count")!=std::string::npos,"an absent top-level field names what is available");
    check(!selectResultPath(value,"features[9].id",out,where)&&where.find("index 9")!=std::string::npos,"an out-of-range index is reported");
    for(const char* invalid:{"","a..b","a[x]","a[2:1]","[0]","a[1][2]"}){bool thrown=false;try{validateResultPath(invalid);}catch(const std::runtime_error&){thrown=true;}check(thrown,std::string("invalid path rejected: ")+invalid);}
}
void batchDataflow(){
    AgentSession s;setup(s,8);const auto revision=s.revision;
    const auto batch=call(s,"query_batch",R"({"queries":[
        {"id":"summary","tool":"doc_info","args":{},"paths":["features[0:3].id","feature_count"]},
        {"id":"context","tool":"object_context","args":{"ids":{"$ref":"summary.features[0:3].id"},"limit":3},"paths":["objects[].id","revision"]}]})");
    const auto& first=field(row(batch,0),"structuredContent");const auto ids=field(first,"features[0:3].id");
    check(ids.arr.size()==3&&field(first,"feature_count").num==8&&field(first,"revision").num==(double)revision,"paths project nested values and keep the revision");
    const auto& second=row(batch,1);
    check(!field(second,"isError").b&&field(field(second,"resolved_args"),"ids").dump()==ids.dump(),"a reference is resolved from the earlier row's result");
    check(field(field(second,"args"),"ids").find("$ref"),"the row echoes the submitted arguments, reference included");
    check(field(field(second,"structuredContent"),"objects[].id").dump()==ids.dump(),"the referenced read runs on the resolved ids");
    check(row(batch,0).dump().size()<call(s,"doc_info","{}").dump().size(),"a projected row is smaller than the full read");
}
void batchExplicitFailures(){
    AgentSession s;setup(s,4);
    auto batch=call(s,"query_batch",R"({"queries":[{"id":"bad","tool":"eval_expr","args":{"expr":"unknown_batch_parameter"}},{"tool":"object_context","args":{"ids":{"$ref":"bad.value"}}},{"tool":"doc_info","args":{"detail":"revision"}}]})");
    const auto& skipped=field(row(batch,1),"structuredContent");
    check(field(row(batch,1),"isError").b&&field(skipped,"error_code").str=="QUERY_BATCH_ROW_SKIPPED"&&field(skipped,"skipped_due_to").str=="bad","a row referencing a failed row is skipped explicitly");
    check(!field(row(batch,2),"isError").b,"independent rows still run");
    batch=call(s,"query_batch",R"({"queries":[{"id":"s","tool":"doc_info","args":{}},{"tool":"object_context","args":{"ids":{"$ref":"s.nope"}}}]})");
    const auto& unresolved=field(row(batch,1),"structuredContent");
    check(field(unresolved,"error_code").str=="QUERY_BATCH_REF_UNRESOLVED"&&field(unresolved,"error").str.find("nope")!=std::string::npos,"an unresolved reference names the missing step");
    batch=call(s,"query_batch",R"({"queries":[{"tool":"doc_info","args":{},"paths":["features[].id","no_such_field"]}]})");
    const auto& missing=field(row(batch,0),"structuredContent");
    check(field(missing,"error_code").str=="QUERY_BATCH_PATH_MISSING"&&field(missing,"tool_succeeded").b&&!missing.find("observed_result"),"a missing path is a row error without a full result dump");
    check(field(row(batch,0),"isError").b&&field(field(missing,"resolved_paths"),"features[].id").arr.size()==4&&field(missing,"missing_paths").arr.size()==1&&field(field(missing,"missing_paths").arr[0],"path").str=="no_such_field"&&field(field(missing,"missing_paths").arr[0],"at").str.find("available")!=std::string::npos,"085A: the row stays an error and keeps the requested paths that exist beside the named missing path");
    batch=call(s,"query_batch",R"({"queries":[{"tool":"doc_info","args":{},"paths":["features","no_such_field"],"max_bytes":300},{"tool":"doc_info","args":{},"fields":["revision","no_such_field"],"max_bytes":300}]})");
    const auto& bounded=field(row(batch,0),"structuredContent");
    check(field(bounded,"error_code").str=="QUERY_BATCH_PATH_MISSING"&&!bounded.find("resolved_paths")&&field(field(bounded,"resolved_paths_bytes"),"features").num>300,"085A: resolved values above max_bytes are reported by size only");
    const auto& missingField=field(row(batch,1),"structuredContent");
    check(!missingField.find("observed_result")&&field(field(missingField,"observed_result_omitted"),"limit").num==300&&field(missingField,"resolved_fields").find("revision"),"085A: missing-field evidence respects the caller's cap on small rows");
    batch=call(s,"query_batch",R"({"queries":[{"tool":"doc_info","args":{},"paths":["nope_a","nope_b"]}]})");
    const auto& none=field(row(batch,0),"structuredContent");
    check(!none.find("resolved_paths")&&!none.find("resolved_paths_bytes")&&field(none,"missing_paths").arr.size()==2&&field(none,"error").str.find("nope_a")!=std::string::npos,"085A: every missing path is named and nothing is invented when none resolves");
    batch=call(s,"query_batch",R"({"queries":[{"tool":"doc_info","args":{},"max_bytes":256},{"tool":"doc_info","args":{},"paths":["feature_count"],"max_bytes":256}]})");
    const auto& large=field(row(batch,0),"structuredContent");
    check(field(large,"error_code").str=="QUERY_BATCH_ROW_TOO_LARGE"&&field(large,"bytes").num>256&&field(field(large,"result_keys"),"features").find("count"),"a row above max_bytes returns its shape, not its data");
    check(!field(row(batch,1),"isError").b,"a projected row within max_bytes passes");
    V retry=V::makeObj(),queries=V::makeArr();queries.arr.push_back(field(field(large,"recovery"),"retry_query"));retry.set("queries",queries);
    const auto retried=accepted(s.call("query_batch",retry));
    check(!field(row(retried,0),"isError").b&&field(row(retried,0),"structuredContent").find("features"),"the suggested query recovers the oversized row without replaying the batch");
    batch=call(s,"query_batch",R"({"queries":[{"tool":"doc_info","args":{"detail":"digest"},"max_bytes":256},{"tool":"doc_info","args":{"detail":"design"},"max_bytes":256},{"tool":"assembly_info","args":{},"max_bytes":256},{"tool":"plane_inspect","args":{"name":"XY"},"max_bytes":256}]})");
    bool nestedKeys=false;std::string shapes;
    for(const auto& oversized:field(batch,"results").arr){const auto* keys=field(oversized,"structuredContent").find("result_keys");if(!keys)continue;
        for(const auto& entry:keys->obj){shapes+=entry.first+":"+field(entry.second,"type").str+" ";if(field(entry.second,"type").str=="object"&&entry.second.find("keys")&&field(entry.second,"keys").t==V::Arr&&!field(entry.second,"keys").arr.empty())nestedKeys=true;}}
    check(nestedKeys,"047D: an oversized row names one level of child keys for object fields; observed "+shapes);
    batch=call(s,"query_batch",R"({"queries":[{"tool":"agent_onboard","args":{"detail":"guide"},"max_bytes":2400},{"tool":"doc_info","args":{},"max_bytes":300},{"tool":"doc_info","args":{},"max_bytes":256},{"tool":"agent_onboard","args":{"detail":"guide"},"max_bytes":256}]})");
    const auto& guide=row(batch,0);const auto& waived=field(guide,"max_bytes_waived");
    check(!field(guide,"isError").b&&field(field(guide,"structuredContent"),"detail").str=="guide"&&field(waived,"max_bytes").num==2400&&field(waived,"bytes").num>2400&&field(waived,"bytes").num==(double)field(guide,"structuredContent").dump().size(),"085A: a static guide above a size estimate is returned whole and the row says the bound was not applied");
    check(!field(row(batch,1),"isError").b&&field(field(row(batch,1),"max_bytes_waived"),"bytes").num>300&&field(field(row(batch,1),"structuredContent"),"features").arr.size()==4,"085A: a small row above a size estimate is returned whole");
    check(field(row(batch,2),"isError").b&&field(row(batch,3),"isError").b&&!row(batch,2).find("max_bytes_waived")&&field(field(row(batch,3),"structuredContent"),"error_code").str=="QUERY_BATCH_ROW_TOO_LARGE"&&field(batch,"error_count").num==2,"085A: max_bytes 256 still returns the shape of any row");
    AgentSession big;setup(big,120);{std::string more="[";for(int i=0;i<120;++i){if(i)more+=",";more+=R"({"op":"feature.add","type":"box","name":"More )"+std::to_string(i+1)+R"(","p":{"dx":4,"dy":5,"dz":6}})";}applyCommands(big,more+"]");}
    const auto wholeBytes=call(big,"doc_info","{}").dump().size();
    check(wholeBytes>16*1024&&wholeBytes<=64*1024,"fixture: a read between the small-row bound and the echo bound, bytes "+std::to_string(wholeBytes));
    batch=call(big,"query_batch",R"({"queries":[{"tool":"doc_info","args":{},"max_bytes":4096},{"tool":"doc_info","args":{},"fields":["revision","no_such_field"],"max_bytes":4096},{"tool":"doc_info","args":{},"fields":["revision","no_such_field"]}]})");
    check(field(field(row(batch,0),"structuredContent"),"error_code").str=="QUERY_BATCH_ROW_TOO_LARGE"&&!row(batch,0).find("max_bytes_waived"),"085A: a row above both the estimate and the small-row bound still returns its shape");
    const auto& echoed=field(row(batch,1),"structuredContent");
    check(field(echoed,"error_code").str=="QUERY_BATCH_FIELD_MISSING"&&!echoed.find("observed_result")&&field(field(echoed,"observed_result_omitted"),"bytes").num==(double)wholeBytes&&field(field(echoed,"resolved_fields"),"revision").t==V::Num&&field(field(echoed,"result_keys"),"features").find("count")&&field(field(echoed,"recovery"),"action").str=="select_available_fields"&&echoed.dump().size()<8*1024,"085A: a missing field on a large read keeps the fields that exist and the shape, not the whole read");
    const auto& unbounded=field(row(batch,2),"structuredContent");
    check(unbounded.find("observed_result")&&field(field(unbounded,"recovery"),"action").str=="reuse_observed_result","a missing field without max_bytes still echoes a result of up to 64 KiB");
    for(const auto& [args,text]:std::initializer_list<std::pair<const char*,const char*>>{
        {R"({"queries":[{"tool":"object_context","args":{"ids":{"$ref":"later.value"}}},{"id":"later","tool":"doc_info","args":{}}]})","earlier"},
        {R"({"queries":[{"id":"a","tool":"doc_info","args":{}},{"id":"a","tool":"doc_info","args":{}}]})","unique"},
        {R"({"queries":[{"tool":"doc_info","args":{},"fields":["revision"],"paths":["revision"]}]})","fields or paths"},
        {R"({"queries":[{"tool":"doc_info","args":{},"paths":["features[x]"]}]})","index"},
        {R"({"queries":[{"tool":"doc_info","args":{},"max_bytes":10}]})","max_bytes"}})
        check(rejected(s,"query_batch",args,text),std::string("invalid batch rejected before execution: ")+text);
}
void revisionDigest(){
    AgentSession s;setup(s,12);
    const auto first=call(s,"doc_info",R"({"detail":"digest"})"),again=call(s,"doc_info",R"({"detail":"digest"})");
    check(first.dump()==again.dump(),"the digest is deterministic for one revision");
    check(field(first,"schema").str=="ark.design-digest.v1"&&field(first,"source_sha256").str.size()==64&&field(field(first,"counts"),"features").num==12,"the digest names its schema, source hash and counts");
    const auto design=call(s,"doc_info",R"({"detail":"design"})");
    std::cout<<"doc_info digest_bytes="<<first.dump().size()<<" design_bytes="<<design.dump().size()<<'\n';
    check(first.dump().size()*2<design.dump().size(),"the digest is much smaller than detail design");
    V known=field(first,"fingerprints");V args=V::makeObj();args.set("detail",V::makeStr("digest"));args.set("known_fingerprints",known);
    auto unchanged=accepted(s.call("doc_info",args));
    check(field(unchanged,"changed").num==0&&field(unchanged,"features").arr.empty()&&!unchanged.find("parameters")&&field(unchanged,"unchanged").num==(double)known.obj.size(),"known fingerprints omit every unchanged row");
    const auto edited=(u64)field(field(first,"features").arr.at(3),"id").num;
    applyCommands(s,R"([{"op":"feature.edit","id":)"+std::to_string(edited)+R"(,"p":{"dx":9}}])");
    auto delta=accepted(s.call("doc_info",args));const auto& rows=field(delta,"features").arr;
    check(rows.size()==1&&(u64)field(rows[0],"id").num==edited&&rows[0].find("type"),"only the edited feature returns its row");
    check(field(delta,"changed").num==1&&field(delta,"revision").num==(double)s.revision,"one edit changes one digest row");
    const auto removedId=(u64)field(field(first,"features").arr.at(5),"id").num;
    applyCommands(s,R"([{"op":"feature.remove","id":)"+std::to_string(removedId)+"}]");
    delta=accepted(s.call("doc_info",args));bool removed=false;for(const auto& key:field(delta,"removed").arr)if(key.str=="feature:"+std::to_string(removedId))removed=true;
    check(removed,"a removed feature is listed as removed");
    check(rejected(s,"doc_info",R"({"detail":"digest","ids":[1]})","INVALID_ARGUMENT")&&rejected(s,"doc_info",R"({"detail":"summary","known_fingerprints":{}})","INVALID_ARGUMENT"),"digest filters and fingerprints are explicit about their scope");
}
}
int main(){try{resultPaths();batchDataflow();batchExplicitFailures();revisionDigest();std::cout<<"042D tool layer checks passed: "<<checks<<'\n';return 0;}catch(const std::exception& error){std::cerr<<"042D tool layer failure: "<<error.what()<<'\n';return 1;}}
