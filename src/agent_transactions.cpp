#include "ark/design_audit_093d.hpp"
#include "ark/evaluation_diagnostics_074b.hpp"
#include "ark/open_profile_084a.hpp"
#include "ark/design_containers.hpp"
#include "ark/agent.hpp"
#include "ark/native_backend.hpp"
#include "ark/candidate_retention_072a.hpp"
#include "ark/assembly_authoring.hpp"
#include "ark/agent_activity.hpp"
#include "ark/bom.hpp"
#include "ark/iteration_history.hpp"
#include "ark/derived_bakes.hpp"
#include "ark/project_memory_tools.hpp"
#include <algorithm>
#include <atomic>
#include <random>
#include <sstream>
#include <set>
#include <map>
#include <cstring>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace ark {
namespace {
using V=arkjson::Value;
std::string fingerprint(const Document& doc){
    std::string value=documentToJson(doc,false,false);
    for(double x:{doc.tessOpt.tol,doc.tessOpt.maxEdge,doc.tessOpt.minAngleDeg,(double)doc.tessOpt.maxLevels})value+='|'+V::makeNum(x).dump();
    return value;
}
void checkRevision(const V& args,u64 revision){const auto* expected=args.find("expected_revision");if(!expected||expected->t!=V::Num||expected->num!=(double)revision)throw std::runtime_error("Revision conflict; the current revision is in this result. Inspect only what your edit depends on and retry");}
#include "candidate_storage_032d.inl"
std::string candidateId(){static std::atomic<unsigned long long> next{0};static const auto salt=[](){std::random_device random;return ((unsigned long long)random()<<32)^random();}();std::ostringstream out;out<<std::hex<<salt<<'-'<<++next;return out.str();}
#include "candidate_scope_031b.inl"
// History grows with retained edits. Report storage facts, not a percentage of
// a fixed editing quota; no history node is silently pruned.
void iterationReceipt045A(V& receipt,const V& history,const std::string& tool,const V& args,size_t documentBytes){
    const auto* nodes=history.find("nodes");if(!nodes||nodes->t!=V::Arr||nodes->arr.empty())return;
    const auto* commands=args.find("commands");
    const bool driveOnly=tool=="doc_apply"&&commands&&commands->t==V::Arr&&!commands->arr.empty()&&std::all_of(commands->arr.begin(),commands->arr.end(),[](const V& command){const auto* op=command.find("op");return op&&op->t==V::Str&&op->str=="assembly.drive";});
    const V& head=nodes->arr.back();const auto* parent=head.find("parent_id");
    const auto prior=std::find_if(nodes->arr.begin(),nodes->arr.end(),[&](const V& node){const auto* id=node.find("id");return parent&&id&&id->str==parent->str;});
    if(driveOnly&&prior!=nodes->arr.end()&&prior->find("before_sha256")->str==head.find("after_sha256")->str){
        V trip=V::makeObj();trip.set("returned_to_before",*prior->find("id"));trip.set("nodes_used",V::makeNum(2));
        trip.set("hint",V::makeStr("This assembly.drive returned the assembly to its pose before the previous iteration; both drives stay in the journal. Check temporary poses read-only with assembly_info{drive|sweep}, or doc_preview with assembly.drive and snapshot{candidate_id,expected_revision}. Commit assembly.drive only for a pose the design keeps."));
        receipt.set("history_round_trip",trip);
    }
    V storage=V::makeObj();storage.set("node_count",V::makeNum((double)nodes->arr.size()));storage.set("document_bytes",V::makeNum((double)documentBytes));
    storage.set("max_nodes",V{});storage.set("max_document_bytes",V{});storage.set("growth_policy",V::makeStr("resource_limited_no_automatic_pruning"));
    size_t references=0,bytes=0;iterationInlineBakePayloads(history,references,bytes);if(references)storage.set("inline_bake_payload_bytes",V::makeNum((double)bytes));
    receipt.set("history_storage",storage);
}
}
Document AgentSession::materializePrepared(const Prepared& prepared){
    if(!prepared.document)throw std::runtime_error("Prepared candidate has no document");
    Document result=*prepared.document;
    for(auto id:prepared.deferredMeshes){auto found=result.evaluationCache.find(id);if(found==result.evaluationCache.end()||!found->second.body)throw std::runtime_error("Prepared display custody missing");Body body=*found->second.body;body.baked=MeshSnapshot::fromNative(body.nativeData);found->second.body=std::make_shared<const Body>(std::move(body));}
    if(!prepared.metadataOnly){result.evalBodies.reserve(prepared.bodyOrder.size());for(auto id:prepared.bodyOrder){auto it=result.evaluationCache.find(id);if(it==result.evaluationCache.end()||!it->second.body)throw std::runtime_error("Prepared candidate geometry custody missing");result.evalBodies.push_back(*it->second.body);}}
    return result;
}
void AgentSession::compactPrepared(Prepared& prepared){
    auto& doc=*prepared.document;
    std::map<const void*,NativePayload> compacted;std::set<const void*> liveNative;std::set<const void*> liveMeshes;
    auto live=[&](const Body& body){liveNative.insert(body.nativeData.ownerIdentity());if(body.baked)liveMeshes.insert(body.baked.ownerIdentity());};
    for(const auto& body:document.evalBodies)live(body);
    for(const auto& entry:document.evaluationCache)if(entry.second.body)live(*entry.second.body);
    for(const auto& body:doc.evalBodies){const auto it=doc.evaluationCache.find(body.id);if(it==doc.evaluationCache.end()||!it->second.body)throw std::runtime_error("Prepared candidate geometry lacks immutable evaluation custody");
        // Legacy primitives/tubes acquire exact native evidence lazily during
        // checks/reference queries after recompute populated the body cache.
        // Promote that evaluated state to a new immutable owner, never mutate
        // the shared baseline body or discard the validated enrichment.
        if(body.nativeData.find("brep_base64")&&!it->second.body->nativeData.find("brep_base64"))it->second.body=std::make_shared<const Body>(body);
        const auto& source=it->second.body->nativeData;const auto owner=source.ownerIdentity();
        const bool generatedFromSource=it->second.body->baked.matchesNativeDisplay(source);
        if(owner&&!liveNative.count(owner)){
            auto found=compacted.find(owner);if(found==compacted.end())found=compacted.emplace(owner,source.compacted()).first;
            if(found->second.ownerIdentity()!=owner){
                // compacted() verifies byte-identical metadata. Transfer only
                // frames bound to this exact prior owner to the packed owner.
                if(auto reference=doc.referenceFrameCache.find(body.id);reference!=doc.referenceFrameCache.end())if(auto observed=reference->second.owner.lock();observed&&observed.get()==owner)reference->second.owner=found->second.weakOwner();
                Body packed=*it->second.body;packed.nativeData=found->second;it->second.body=std::make_shared<const Body>(std::move(packed));
            }
        }
        const auto& retained=*it->second.body;
        if(retained.baked&&retained.nativeData.packedMesh()&&!liveMeshes.count(retained.baked.ownerIdentity())){
            bool regenerable=generatedFromSource;
            if(!regenerable){
                const auto packed=retained.nativeData.displayMesh();
                auto identical=[](const auto& a,const auto& b){return a.size()==b.size()&&(a.empty()||std::memcmp(a.data(),b.data(),a.size()*sizeof(a[0]))==0);};
                regenerable=identical(packed.pos,retained.baked->pos)&&identical(packed.nrm,retained.baked->nrm)&&identical(packed.idx,retained.baked->idx);
            }
            if(regenerable){Body next=retained;next.baked.reset();it->second.body=std::make_shared<const Body>(std::move(next));prepared.deferredMeshes.push_back(body.id);}
        }
        prepared.bodyOrder.push_back(body.id);
    }
    std::vector<Body>().swap(doc.evalBodies);doc.pendingNativeGeometry.reset();
    size_t encodedBytes=0;V authored=documentValue(doc,true,true,&encodedBytes);
    // Authoring has different in-memory structures; conservatively charge the
    // parsed tree plus serialized bytes twice, independently of shared geometry.
    prepared.bytes=sizeof(Prepared)+sizeof(Document)+2*(jsonAllocationBytes(authored)+encodedBytes)+prepared.baseline.capacity()+jsonAllocationBytes(prepared.recipe)+jsonAllocationBytes(prepared.readScope)+jsonAllocationBytes(prepared.result)+prepared.refreshUnsupported.capacity()+prepared.bodyOrder.capacity()*sizeof(u64)+prepared.deferredMeshes.capacity()*sizeof(u64);
    prepared.bytes+=doc.lastResults.capacity()*sizeof(FeatureResult);for(const auto& result:doc.lastResults)prepared.bytes+=result.error.capacity();
    prepared.bytes+=doc.evaluationCache.bucket_count()*sizeof(void*);for(const auto& entry:doc.evaluationCache){const auto& fp=entry.second.fingerprints;prepared.bytes+=sizeof(entry)+32+entry.second.key.capacity()+fp.definition.capacity()+fp.context.capacity()+fp.parameters.capacity()+fp.dependencies.capacity()+fp.tessellation.capacity();}
    prepared.bytes+=jsonAllocationBytes(doc.evaluationDiagnostics);
    // The validated candidate may already have resolved native frames/properties
    // for its checks and mates. Keep that evidence-bound acceleration through
    // publication so cached apply does not repeat producer requests afterwards.
    // These maps are private copies, unlike immutable bodies: charge every byte.
    prepared.bytes+=doc.referenceFrameCache.bucket_count()*sizeof(void*);
    for(const auto& entry:doc.referenceFrameCache){
        const auto& cache=entry.second;prepared.bytes+=sizeof(entry)+32+cache.frames.bucket_count()*sizeof(void*);
        for(const auto& frame:cache.frames)prepared.bytes+=sizeof(frame)+32+frame.first.capacity()+1+jsonAllocationBytes(frame.second)-sizeof(V);
    }
    prepared.bytes+=doc.centroidCache.bucket_count()*sizeof(void*);
    for(const auto& entry:doc.centroidCache)prepared.bytes+=sizeof(entry)+32+entry.second.first.capacity()+1+jsonAllocationBytes(entry.second.second)-sizeof(V);
}
size_t AgentSession::retainedValueBytes(const V& value){return jsonAllocationBytes(value);}
size_t AgentSession::retainedCandidateBytes(const Prepared* extra,bool includeExisting) const{
    std::set<const Body*> seen;std::set<const Surface*> surfaces;std::set<const void*> nativeOwners;std::set<const void*> meshes;
    auto live=[&](const Body& body){nativeOwners.insert(body.nativeData.ownerIdentity());if(body.baked)meshes.insert(body.baked.ownerIdentity());for(const auto& face:body.faces)if(face.surf)surfaces.insert(face.surf.get());};
    for(const auto& body:document.evalBodies)live(body);
    for(const auto& entry:document.evaluationCache)if(entry.second.body){seen.insert(entry.second.body.get());live(*entry.second.body);}
    size_t bytes=0;auto count=[&](const Prepared& p){bytes+=p.bytes;if(p.document)for(const auto& entry:p.document->evaluationCache)if(entry.second.body&&seen.insert(entry.second.body.get()).second)bytes+=bodyAllocationBytes(*entry.second.body,surfaces,nativeOwners,meshes);};
    if(includeExisting)for(const auto& p:prepared_)count(p);if(extra)count(*extra);return bytes;
}
void AgentSession::trimPrepared(){
    const auto now=std::chrono::steady_clock::now();prepared_.erase(std::remove_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.expires<=now;}),prepared_.end());
    const auto policy=candidateRetentionPolicy072A();
    // This is cache retention, not geometric acceptance. Keep the newest
    // validated receipt even if it alone exceeds the soft resource target.
    // In particular, serialized read/apply boundaries must not erase it.
    while(prepared_.size()>1){
        bool evict=prepared_.size()>4||policy.softTargetBytes==0;
        if(!evict)try{evict=retainedCandidateBytes()>policy.softTargetBytes;}catch(const std::bad_alloc&){evict=true;}
        if(!evict)break;prepared_.erase(prepared_.begin());
    }
}
arkjson::Value AgentSession::call(const std::string& tool,const V& args){
    // Nesting on this thread, across scratch sessions: a solver or sampler that
    // calls doc_apply expects rejections and must not pay for advice on them.
    static thread_local size_t nested092=0;
    struct Nesting092 {~Nesting092(){--nested092;}} nesting092;++nested092;
    NativeFailureAdviceScope advice092(nested092==1?tool=="doc_apply"||tool=="doc_preview":captureNativeRequestControl().failureAdvice);
    if(callDepth_==0)trimPrepared();
    const auto activityStarted=std::chrono::steady_clock::now();const auto activityBefore=revision;const auto* actor=args.find("actor");
    struct MemoryActorGuard {std::string& value;std::string before;~MemoryActorGuard(){value=std::move(before);}} memoryActorGuard{memoryActor,memoryActor};
    if(actor&&actor->t==V::Obj&&actor->find("id")&&actor->find("id")->t==V::Str)memoryActor="declared:"+actor->find("id")->str.substr(0,240);
    const std::string actorKind=actor&&actor->t==V::Obj&&actor->find("kind")?actor->find("kind")->asStr():std::string();
    const bool auditable=callDepth_==0&&tool!="tool_feedback"&&tool!="activity_info"&&tool!="usage_record"&&tool!="memory_context"&&tool!="memory_record"&&tool!="memory_maintain";
    const bool audit=auditable&&actorKind=="agent";
    // These reads can return a continuation scoped to the activity identity.
    // Reserve that identity before dispatch; recording the single actual action
    // still happens in finish(). Otherwise the first audited read would create
    // its identity only after returning an immediately stale unassigned cursor.
    // Project-replacing actions keep their existing boundary/recording path.
    const bool retainedPage=tool=="query_batch"&&args.find("page")&&!args.find("queries");
    if(audit&&(tool=="context_graph"||(tool=="query_batch"&&!retainedPage))&&!document.agentActivity){auto ledger=std::make_shared<AgentActivityLedger>();ledger->id=newBomDocumentId();document.agentActivity=std::move(ledger);}
    // Declared clients (Studio's live MCP bridge) keep a failure trail: committed
    // authoring and failed calls are recorded and can be rated with tool_feedback.
    const bool clientAudit=auditable&&actorKind=="client";
    const bool recording=!suppressFailures_&&callDepth_==0&&(tool=="doc_apply"||tool=="doc_preview");
    const auto rejectedRevision=revision;
    // Transactional apply restores the original session before finish(). Only
    // a rejection needs that document's diagnostic bytes.
    const bool restoredOnFailure=tool=="doc_apply"&&callDepth_==0&&!suppressHistory_;
    const std::string rejectedBaseline=recording&&!restoredOnFailure?documentToJson(document):std::string();
    auto finish=[&](V response){OpenPhase084A finishPhase("session.transaction_finish");trimPrepared();if(callDepth_==1)dropUnreachableUndo090B();if(revision!=activityBefore&&response.find("isError")&&!response.find("isError")->b){trimPrepared();if(tool=="doc_load"||tool=="doc_new"){const bool working=designTaskActive_;resetBomReview();if(working){designTaskShape_=designShapeSignature(document);designTaskActive_=true;}}else if(audit)markBomAuthored();}if(recording)response=captureFailure(tool,args,args,restoredOnFailure?nullptr:&rejectedBaseline,rejectedRevision,std::move(response));if(audit||(clientAudit&&(revision!=activityBefore||agentActivityFailed(tool,response))))response=recordAgentActivity(document,tool,args,*actor,std::move(response),activityBefore,revision,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-activityStarted).count());if(audit&&!suppressHistory_&&(!retainedPage||agentActivityFailed(tool,response)))captureProjectMemoryEpisode(*this,tool,args,response);return response;};
    V clean=args;if(clean.t==V::Obj)clean.obj.erase(std::remove_if(clean.obj.begin(),clean.obj.end(),[&](const auto& field){return (field.first=="actor"&&tool!="tool_feedback")||field.first=="motivation";}),clean.obj.end());
    const bool mutating=tool=="doc_apply"||tool=="doc_new"||tool=="doc_load"||tool=="doc_undo"||tool=="doc_redo"||tool=="iteration_restore"||tool=="import_step"||tool=="import_sheet_step"||tool=="import_mesh"||tool=="import_cad"||(tool=="design_containers"&&args.find("action")&&args.find("action")->asStr()=="merge"&&!(args.find("preview")&&args.find("preview")->t==V::Bool&&args.find("preview")->b))||(tool=="image_asset"&&args.find("action")&&args.find("action")->asStr()=="import")||tool=="usage_record"||tool=="library_insert";
    struct Depth {size_t& value;Depth(size_t& n):value(n){++value;}~Depth(){--value;}} depth(callDepth_);
    // 049A explicit journal rewrite: its own atomic path (backup, migrate, then publish); never an iteration node.
    if(tool=="history_migrate_derived"||tool=="history_compact"){V out;bool failed=false;
        try{out=tool=="history_compact"?historyCompactTool(document,revision,args):historyMigrateDerivedTool(document,revision,args);undo_.clear();redo_.clear();prepared_.clear();cache_.clear();cacheRevision_=~u64(0);motionRevision_=~u64(0);}
        catch(const std::exception& e){failed=true;const std::string message=e.what();out=V::makeObj();out.set("error",V::makeStr(message));const auto end=message.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_");
            out.set("error_code",V::makeStr(message.find("Revision conflict")!=std::string::npos?"REVISION_CONFLICT":(message.rfind("HISTORY_MIGRATION_",0)==0||message.rfind("HISTORY_COMPACTION_",0)==0)?message.substr(0,end):(tool=="history_compact"?"HISTORY_COMPACTION_FAILED":"HISTORY_MIGRATION_FAILED")));out.set("tool",V::makeStr(tool));out.set("revision",V::makeNum((double)revision));out.set("document_unchanged",V::makeBool(true));}
        V response=V::makeObj(),content=V::makeArr(),item=V::makeObj();item.set("type",V::makeStr("text"));item.set("text",V::makeStr(out.dump()));content.arr.push_back(item);response.set("content",content);response.set("structuredContent",out);response.set("isError",V::makeBool(failed));return finish(std::move(response));}
    const bool planeMutation=tool=="plane_authoring"&&!(args.find("preview")&&args.find("preview")->t==V::Bool&&args.find("preview")->b);
    auto dispatchCurrent=[&](){if(tool=="doc_apply"&&callDepth_==1){if(!hostPreparedApplyRejection_.isNull())return hostPreparedApplyRejection_;if(!hostPreparedApplyId_.empty()){V preparedArgs=V::makeObj();preparedArgs.set("candidate_id",V::makeStr(hostPreparedApplyId_));preparedArgs.set("expected_revision",V::makeNum((double)revision));if(const auto* detail=clean.find("detail"))preparedArgs.set("detail",*detail);return dispatch(tool,preparedArgs);}}return dispatch(tool,clean);};
    if((!mutating&&!planeMutation)||callDepth_>1||suppressHistory_)return finish(dispatchCurrent());
    const auto* preparedId=args.find("candidate_id");
    const bool metadataPrepared=preparedId&&preparedId->t==V::Str&&std::any_of(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==preparedId->str&&p.metadataOnly;});
    const bool lightweight=tool=="doc_apply"&&!args.find("checks")&&(metadataOnlyApply(document,clean)||metadataPrepared);
    OpenPhase084A beforePhase("session.transaction_before_copy");
    Document before=lightweight?document.authoringCopy():document;const auto oldRevision=revision;auto oldUndo=undo_,oldRedo=redo_;auto oldPrepared=prepared_;bool rolledBack=false;
    beforePhase.stop();
    auto rollback=[&](){if(rolledBack)return;rolledBack=true;if(lightweight){document.assembly=std::move(before.assembly);document.schematics=std::move(before.schematics);document.manufacturingPlans=std::move(before.manufacturingPlans);document.features=std::move(before.features);document.materials=std::move(before.materials);document.imageAssets=std::move(before.imageAssets);document.stamps=std::move(before.stamps);document.bomDocumentId=std::move(before.bomDocumentId);document.iterationHistory=std::move(before.iterationHistory);document.usage=std::move(before.usage);}else document=std::move(before);revision=oldRevision;undo_=std::move(oldUndo);redo_=std::move(oldRedo);prepared_=std::move(oldPrepared);cache_.clear();cacheRevision_=~u64(0);motionRevision_=~u64(0);};
    auto envelope=[](V value,bool error){V response=V::makeObj(),content=V::makeArr(),item=V::makeObj();item.set("type",V::makeStr("text"));item.set("text",V::makeStr(value.dump()));content.arr.push_back(item);response.set("content",content);response.set("structuredContent",value);response.set("isError",V::makeBool(error));return response;};
    try{
        // Validate caller metadata before running geometry or touching usage.
        (void)iterationActor(args);if(auto reason=args.find("motivation");reason&&(reason->t!=V::Str||reason->str.size()>4096))throw std::runtime_error("motivation must be text of at most 4096 bytes");
        std::string target;if(tool=="iteration_restore"){if(auto id=args.find("id");id&&id->t==V::Str)target=id->str;}

        V response=dispatchCurrent();if(auto error=response.find("isError");error&&error->b){rollback();return finish(std::move(response));}
        if((tool=="doc_undo"||tool=="doc_redo")&&before.iterationHistory.t==V::Obj)target=iterationUndoTarget(before,tool=="doc_redo");
        // Opening/New are project boundaries. They never copy another project's
        // geometry into the loaded/new document's persistent journal.
        const bool boundary=tool=="doc_new"||tool=="doc_load"||((tool=="doc_undo"||tool=="doc_redo")&&before.iterationHistory.t==V::Null&&document.iterationHistory.t==V::Obj);
        if(boundary){(void)iterationAuthoring(before);(void)iterationAuthoring(document);}
        const bool appended=!boundary&&iterationAppendIfChanged(document,before,tool,args,target);
        if(appended&&document.iterationHistory.t==V::Obj){std::string error;if(!iterationValidate(document,document.iterationHistory,error))throw std::runtime_error(error);}
        OpenPhase084A persistencePhase("session.transaction_persistence_size");
        const size_t persistedBytes=documentPersistenceSize(document);
        persistencePhase.stop();
        if(document.iterationHistory.t==V::Obj&&appended){V receipt=*response.find("structuredContent");receipt.set("iteration_id",*document.iterationHistory.find("head_id"));receipt.set("head_id",*document.iterationHistory.find("head_id"));iterationReceipt045A(receipt,document.iterationHistory,tool,clean,persistedBytes);
            // Pictures of the original response stay beside the journal receipt.
            V pictures=V::makeArr();if(const auto* parts=response.find("content");parts&&parts->t==V::Arr)for(const auto& part:parts->arr)if(part.find("type")&&part.find("type")->asStr()=="image")pictures.arr.push_back(part);
            response=envelope(receipt,false);if(!pictures.arr.empty()){V content=*response.find("content");content.arr.insert(content.arr.end(),pictures.arr.begin(),pictures.arr.end());response.set("content",content);}}
        return finish(std::move(response));
    }catch(const std::exception& exception){rollback();V error=V::makeObj();error.set("error",V::makeStr(exception.what()));error.set("error_code",V::makeStr(std::string(exception.what()).find("DOCUMENT_READ_RESOURCE_PRESSURE")!=std::string::npos?"DOCUMENT_READ_RESOURCE_PRESSURE":"HISTORY_FAILED"));error.set("tool",V::makeStr(tool));error.set("revision",V::makeNum((double)revision));error.set("document_unchanged",V::makeBool(true));
        return finish(envelope(error,true));}
}
arkjson::Value AgentSession::preparedRecipe(const std::string& id) const{
    const auto found=std::find_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==id;});
    if(found==prepared_.end()||found->expires<=std::chrono::steady_clock::now())throw std::runtime_error("Prepared candidate missing, expired, evicted or already applied");
    return found->recipe;
}
bool AgentSession::discardPreparedCandidate(const std::string& id){
    if(id.empty()||id==hostPreparedApplyId_)return false;
    const auto found=std::find_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==id;});
    if(found==prepared_.end())return false;
    prepared_.erase(found);return true;
}
arkjson::Value AgentSession::preparePreview(const V& supplied){
    checkRevision(supplied,revision);V args=supplied,refresh;std::shared_ptr<Document> previousGeometry;V previousScope;
    if(const auto* id=supplied.find("candidate_id")){
        for(const auto& field:supplied.obj)if(field.first!="candidate_id"&&field.first!="expected_revision"&&field.first!="detail")throw std::runtime_error("CANDIDATE_REFRESH_UNSUPPORTED: refresh accepts candidate_id, current expected_revision and optional detail only");
        if(id->t!=V::Str)throw std::runtime_error("candidate_id must be text");
        const auto found=std::find_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==id->str;});
        if(found==prepared_.end()||found->expires<=std::chrono::steady_clock::now())throw std::runtime_error("Prepared candidate missing, expired, evicted or already applied");
        if(found->requiresDfmAcceptance||!found->refreshUnsupported.empty()||found->readScope.isNull())throw std::runtime_error("CANDIDATE_REFRESH_UNSUPPORTED: "+(found->refreshUnsupported.empty()?std::string("proposal requires a fresh explicit preview"):found->refreshUnsupported));
        V current;try{current=candidateReadScope(document,found->recipe);}catch(const std::exception& error){throw std::runtime_error(std::string("CANDIDATE_REFRESH_CONFLICT: ")+error.what());}
        std::string reason;
        if(current.dump()!=found->readScope.dump()&&!refreshScopeCompatible(found->readScope,current,found->recipe,reason))throw std::runtime_error("CANDIDATE_REFRESH_CONFLICT: target, dependency or document context changed ("+reason+"); inspect current design and submit a new explicit preview");
        args=found->recipe;args.set("expected_revision",V::makeNum((double)revision));if(const auto* detail=supplied.find("detail"))args.set("detail",*detail);
        previousGeometry=std::make_shared<Document>(materializePrepared(*found));previousScope=found->readScope;
        refresh=V::makeObj();refresh.set("source_candidate_id",*id);refresh.set("source_revision",V::makeNum((double)found->revision));refresh.set("current_revision",V::makeNum((double)revision));refresh.set("scope",V::makeStr("feature_dependencies_and_document_context"));
    }
    bool changesOnly=false;if(const auto* detail=args.find("detail")){if(detail->t!=V::Str||(detail->str!="design"&&detail->str!="changes"))throw std::runtime_error("Preview detail must be design or changes");changesOnly=detail->str=="changes";}
    const auto now=std::chrono::steady_clock::now();
    prepared_.erase(std::remove_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.expires<=now;}),prepared_.end());
    const bool metadataOnly=metadataOnlyApply(document,args)&&!args.find("checks");
    AgentSession candidate;candidate.document=document.authoringCopy();
    if(rigidPlacementOnlyApply(document,args)){candidate.document.evalBodies=document.evalBodies;candidate.document.lastResults=document.lastResults;}
    if(!metadataOnly){candidate.document.evaluationCache=document.evaluationCache;candidate.document.evaluationGeneration=document.evaluationGeneration;candidate.document.referenceFrameCache=document.referenceFrameCache;candidate.document.centroidCache=document.centroidCache;}
    if(!metadataOnly&&previousGeometry){candidate.document.evaluationGeneration=std::max(candidate.document.evaluationGeneration,previousGeometry->evaluationGeneration);for(const auto& feature:previousScope.find("features")->arr){const auto id=(u64)feature.find("id")->num;const auto cached=previousGeometry->evaluationCache.find(id);if(cached!=previousGeometry->evaluationCache.end())candidate.document.evaluationCache[id]=cached->second;}}
    struct BorrowGeometry {
        Document& live;Document& preview;bool active=false;
        BorrowGeometry(Document& a,Document& b,bool requested):live(a),preview(b){if(requested)borrow();}
        void borrow(){if(!active){live.evalBodies.swap(preview.evalBodies);live.lastResults.swap(preview.lastResults);preview.recomputeMs=live.recomputeMs;active=true;}}
        void restore(){if(active){live.evalBodies.swap(preview.evalBodies);live.lastResults.swap(preview.lastResults);active=false;}}
        ~BorrowGeometry(){restore();}
    } borrowed(document,candidate.document,metadataOnly);
    candidate.document.iterationHistory=V{};candidate.suppressIterationHistory();candidate.suppressFailureCapture();candidate.document.evaluatingBodies=nullptr;candidate.revision=revision;
    const auto response=candidate.call("doc_apply",args);V out=V::makeObj();bool valid=!response.find("isError")->b;
    out.set("valid",V::makeBool(valid));out.set("revision",V::makeNum((double)revision));out.set("candidate_result",changesOnly&&valid?compactCandidateResult(*response.find("structuredContent")):*response.find("structuredContent"));out.set("apply",args);if(!refresh.isNull())out.set("refresh",refresh);
    if(!valid)return out;
    V view=V::makeObj();view.set("detail",V::makeStr("design"));V before,after;
    if(metadataOnly){borrowed.restore();before=*call("doc_info",view).find("structuredContent");borrowed.borrow();after=*candidate.call("doc_info",view).find("structuredContent");}
    else{before=*call("doc_info",view).find("structuredContent");after=*candidate.call("doc_info",view).find("structuredContent");}
    V changed=V::makeArr(),beforeRows=V::makeArr(),afterRows=V::makeArr(),fitEvidence=V::makeArr();std::set<u64> changedIds;
    const auto* original=before.find("features");const auto* revised=after.find("features");
    auto findRow=[](const V* rows,u64 id)->const V*{if(rows&&rows->t==V::Arr)for(const auto& row:rows->arr)if(row.find("id")&&row.find("id")->num==(double)id)return &row;return nullptr;};
    if(original)for(const auto& row:original->arr){const auto id=(u64)row.find("id")->num;const auto* next=findRow(revised,id);if(!next||next->dump()!=row.dump())changedIds.insert(id);}
    if(revised)for(const auto& row:revised->arr){const auto id=(u64)row.find("id")->num;const auto* prior=findRow(original,id);if(!prior||prior->dump()!=row.dump())changedIds.insert(id);}
    for(u64 id:changedIds){changed.arr.push_back(V::makeNum((double)id));if(const auto* row=findRow(original,id))beforeRows.arr.push_back(*row);if(const auto* row=findRow(revised,id))afterRows.arr.push_back(*row);
        for(const auto& body:candidate.document.evalBodies)if(body.id==id)if(const auto* report=body.nativeData.find("report"))if(const auto* fit=report->find("end_fit")){V evidence=V::makeObj();evidence.set("id",V::makeNum((double)id));evidence.set("end_fit",*fit);fitEvidence.arr.push_back(evidence);}}
    V beforeSummary=V::makeObj(),afterSummary=V::makeObj();beforeSummary.set("revision",V::makeNum((double)revision));beforeSummary.set("features",beforeRows);beforeSummary.set("partial",V::makeBool(true));afterSummary.set("revision",V::makeNum((double)revision));afterSummary.set("features",afterRows);afterSummary.set("partial",V::makeBool(true));afterSummary.set("committed",V::makeBool(false));out.set("before",changesOnly?beforeSummary:before);out.set("after",changesOnly?afterSummary:after);out.set("changed_feature_ids",changed);out.set("end_fit_evidence",fitEvidence);out.set("detail",V::makeStr(changesOnly?"changes":"design"));if(changesOnly)out.set("summary_scope",V::makeStr("Changed feature definitions/evaluated evidence only; parameter/sketch/assembly changes remain in recipe and candidate_result."));
    borrowed.restore();
    V readScope;std::string refreshUnsupported;try{readScope=candidateReadScope(document,args);}catch(const std::exception& error){refreshUnsupported=error.what();}
    const auto baseline=fingerprint(document);
    Prepared prepared;prepared.metadataOnly=metadataOnly;prepared.id=candidateId();prepared.baseline=baseline;prepared.revision=revision;prepared.document=std::make_shared<Document>(std::move(candidate.document));prepared.result=*out.find("candidate_result");
    prepared.recipe=args;prepared.readScope=std::move(readScope);prepared.refreshUnsupported=std::move(refreshUnsupported);
    compactPrepared(prepared);
    const auto policy=candidateRetentionPolicy072A();const auto additional=retainedCandidateBytes(&prepared,false);out.set("candidate_metadata_bytes",V::makeNum((double)prepared.bytes));out.set("candidate_geometry_bytes",V::makeNum((double)(additional-prepared.bytes)));out.set("candidate_deferred_meshes",V::makeNum(prepared.deferredMeshes.size()));
    if(additional>policy.softTargetBytes){
        std::set<const Body*> seen;std::set<const Surface*> surfaces;std::set<const void*> natives;std::set<const void*> meshes;
        auto live=[&](const Body& body){natives.insert(body.nativeData.ownerIdentity());if(body.baked)meshes.insert(body.baked.ownerIdentity());for(const auto& face:body.faces)if(face.surf)surfaces.insert(face.surf.get());};
        for(const auto& body:document.evalBodies)live(body);for(const auto& entry:document.evaluationCache)if(entry.second.body){seen.insert(entry.second.body.get());live(*entry.second.body);}
        V allocations=V::makeArr();for(const auto& entry:prepared.document->evaluationCache)if(entry.second.body&&seen.insert(entry.second.body.get()).second){const auto& body=*entry.second.body;V row=V::makeObj();row.set("feature",V::makeNum((double)entry.first));row.set("native_bytes",V::makeNum((double)(natives.count(body.nativeData.ownerIdentity())?0:body.nativeData.allocatedBytes())));row.set("mesh_bytes",V::makeNum((double)(body.baked&&!meshes.count(body.baked.ownerIdentity())?body.baked.allocatedChannelBytes():0)));row.set("packed_native_mesh",V::makeBool(body.nativeData.packedMesh()));row.set("bytes",V::makeNum((double)bodyAllocationBytes(body,surfaces,natives,meshes)));allocations.arr.push_back(row);}
        std::sort(allocations.arr.begin(),allocations.arr.end(),[](const V& a,const V& b){return a.find("bytes")->num>b.find("bytes")->num;});if(allocations.arr.size()>8)allocations.arr.resize(8);out.set("largest_additional_geometry",allocations);
    }
    out.set("refresh_supported",V::makeBool(prepared.refreshUnsupported.empty()));if(!prepared.refreshUnsupported.empty())out.set("refresh_reason",V::makeStr(prepared.refreshUnsupported));
    V apply=V::makeObj();apply.set("expected_revision",V::makeNum((double)revision));apply.set("candidate_id",V::makeStr(prepared.id));out.set("apply",apply);out.set("candidate_id",V::makeStr(prepared.id));out.set("candidate_cached",V::makeBool(true));out.set("expires_in_seconds",V::makeNum(300));
    // The expanded recipe remains inspectable and can be submitted explicitly.
    out.set("recipe",args);prepared.expires=std::chrono::steady_clock::now()+std::chrono::minutes(5);prepared_.push_back(std::move(prepared));trimPrepared();
    describeCandidateRetention072A(out,candidateRetentionPolicy072A(),additional,retainedCandidateBytes(),prepared_.size());return out;
}
arkjson::Value AgentSession::snapshotCandidate(const V& args){
    checkRevision(args,revision);const auto* key=args.find("candidate_id");if(!key||key->t!=V::Str)throw std::runtime_error("candidate_id must be text");
    auto found=std::find_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==key->str;});
    if(found==prepared_.end())throw std::runtime_error("Prepared candidate missing, evicted or already applied");
    if(found->expires<=std::chrono::steady_clock::now()||found->revision!=revision||found->baseline!=fingerprint(document))throw std::runtime_error("Prepared candidate expired or document changed; preview again");
    AgentSession candidate;candidate.document=materializePrepared(*found);if(found->metadataOnly){candidate.document.evalBodies=document.evalBodies;candidate.document.lastResults=document.lastResults;}candidate.document.evaluatingBodies=nullptr;candidate.revision=revision;candidate.suppressIterationHistory();
    V capture=args;capture.obj.erase(std::remove_if(capture.obj.begin(),capture.obj.end(),[](const auto& item){return item.first=="candidate_id";}),capture.obj.end());
    V response=candidate.call("snapshot",capture);if(response.find("isError")->b)return response;
    // Pixels of a candidate count once that exact shape is applied.
    designShown_.insert(candidate.designShown_.begin(),candidate.designShown_.end());
    V data=*response.find("structuredContent"),visual=*data.find("visual_evidence");visual.set("candidate_id",*key);visual.set("stage",V::makeStr("preview"));visual.set("committed",V::makeBool(false));data.set("visual_evidence",visual);data.set("document_unchanged",V::makeBool(true));response.set("structuredContent",data);
    V content=*response.find("content");for(auto& part:content.arr)if(part.find("type")&&part.find("type")->asStr()=="text"){part.set("text",V::makeStr(data.dump()));break;}response.set("content",content);
    return response;
}
const Document& AgentSession::PreparedTransfer::document() const{
    if(!value_||!value_->document)throw std::runtime_error("Prepared transfer already consumed");
    if(!materialized_)materialized_=std::make_unique<Document>(AgentSession::materializePrepared(*value_));
    return *materialized_;
}
V AgentSession::completePreparedApply(const V& args,std::unique_ptr<PreparedTransfer> transfer,const V& rejection){
    if(callDepth_||!hostPreparedApplyId_.empty()||!hostPreparedApplyRejection_.isNull())throw std::runtime_error("Prepared apply completion must be serialized by the host");
    struct Clear {AgentSession& session;~Clear(){const auto id=session.hostPreparedApplyId_;session.hostPreparedApplyId_.clear();session.hostPreparedApplyRejection_={};if(!id.empty())session.prepared_.erase(std::remove_if(session.prepared_.begin(),session.prepared_.end(),[&](const Prepared& p){return p.id==id;}),session.prepared_.end());}} clear{*this};
    auto fail=[&](const std::string& message){V payload=V::makeObj(),response=V::makeObj(),parts=V::makeArr(),part=V::makeObj();payload.set("error",V::makeStr(message));payload.set("error_code",V::makeStr("PREPARED_APPLY_REJECTED"));payload.set("revision",V::makeNum((double)revision));payload.set("document_unchanged",V::makeBool(true));response.set("isError",V::makeBool(true));response.set("structuredContent",payload);part.set("type",V::makeStr("text"));part.set("text",V::makeStr(payload.dump()));parts.arr.push_back(part);response.set("content",parts);hostPreparedApplyRejection_=response;};
    if(!rejection.isNull())hostPreparedApplyRejection_=rejection;
    else try{
        if(!transfer||!transfer->value_)throw std::runtime_error("Missing prepared authoring receipt");
        checkRevision(args,revision);
        auto recipe=[](V value){value.obj.erase(std::remove_if(value.obj.begin(),value.obj.end(),[](const auto& p){return p.first=="actor"||p.first=="motivation"||p.first=="detail";}),value.obj.end());std::sort(value.obj.begin(),value.obj.end(),[](const auto& a,const auto& b){return a.first<b.first;});return value.dump();};
        if(recipe(args)!=recipe(transfer->value_->recipe))throw std::runtime_error("Prepared authoring recipe differs from original request");
        hostPreparedApplyId_=transfer->id();adoptPreparedCandidate(std::move(*transfer),revision);
    }catch(const std::exception& error){fail(error.what());}
    return call("doc_apply",args);
}
const std::string& AgentSession::PreparedTransfer::id() const{
    if(!value_)throw std::runtime_error("Prepared transfer already consumed");return value_->id;
}
const V& AgentSession::PreparedTransfer::result() const{
    if(!value_)throw std::runtime_error("Prepared transfer already consumed");return value_->result;
}
std::unique_ptr<AgentSession::PreparedTransfer> AgentSession::takePreparedCandidate(const std::string& id){
    auto found=std::find_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==id;});
    if(found==prepared_.end())throw std::runtime_error("Prepared candidate missing, evicted or already applied");
    if(found->metadataOnly)throw std::runtime_error("Geometry worker transfer requires a complete geometry candidate");
    if(found->expires<=std::chrono::steady_clock::now()||found->revision!=revision||found->baseline!=fingerprint(document))throw std::runtime_error("Prepared candidate expired or document changed; preview again");
    auto receipt=std::make_shared<Prepared>(std::move(*found));prepared_.erase(found);
    return std::unique_ptr<PreparedTransfer>(new PreparedTransfer(std::move(receipt)));
}
void AgentSession::adoptPreparedCandidate(PreparedTransfer&& transfer,u64 expectedRevision){
    if(expectedRevision!=revision)throw std::runtime_error("Revision conflict; drawing retained");
    if(!transfer.value_)throw std::runtime_error("Prepared transfer already consumed");
    const auto& receipt=*transfer.value_;
    if(receipt.expires<=std::chrono::steady_clock::now()||receipt.revision!=revision||receipt.baseline!=fingerprint(document))throw std::runtime_error("Prepared transfer expired or source changed; preview again");
    if(!receipt.document||receipt.metadataOnly)throw std::runtime_error("Prepared transfer has no complete geometry candidate");
    if(std::any_of(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==receipt.id;}))throw std::runtime_error("Prepared transfer already adopted");
    prepared_.push_back(std::move(*transfer.value_));transfer.value_.reset();transfer.materialized_.reset();trimPrepared();
}
arkjson::Value AgentSession::commitPrepared(const V& args){
    checkRevision(args,revision);for(const auto& field:args.obj)if(field.first!="expected_revision"&&field.first!="candidate_id"&&field.first!="accept_dfm"&&field.first!="refresh_candidate"&&field.first!="detail")throw std::runtime_error("Prepared apply accepts candidate_id, expected_revision, detail, explicit refresh_candidate and accept_dfm for DFM proposals");
    const auto* id=args.find("candidate_id");if(!id||id->t!=V::Str)throw std::runtime_error("candidate_id must be text");
    if(const auto* detail=args.find("detail"))if(detail->t!=V::Str||(detail->str!="changes"&&detail->str!="full"&&detail->str!="design"))throw std::runtime_error("Apply detail must be full, design or changes");
    if(const auto* refresh=args.find("refresh_candidate")){
        if(refresh->t!=V::Bool)throw std::runtime_error("refresh_candidate must be boolean");
        if(refresh->b){
            if(args.find("accept_dfm"))throw std::runtime_error("DFM proposals require a fresh explicit comparison, not refresh-and-apply");
            V query=V::makeObj();query.set("candidate_id",*id);query.set("expected_revision",V::makeNum((double)revision));query.set("detail",V::makeStr("changes"));
            const auto refreshed=preparePreview(query);
            if(!refreshed.find("valid")||!refreshed.find("valid")->b){const auto* result=refreshed.find("candidate_result");const auto* error=result?result->find("error"):nullptr;throw std::runtime_error("CANDIDATE_REFRESH_FAILED: "+(error&&error->t==V::Str?error->str:std::string("refreshed checks rejected; inspect a fresh explicit preview")));}
            if(!refreshed.find("candidate_cached")||!refreshed.find("candidate_cached")->b)throw std::runtime_error("CANDIDATE_REFRESH_FAILED: "+(refreshed.find("cache_reason")?refreshed.find("cache_reason")->asStr():std::string("refreshed candidate could not be retained")));
            V out=commitPrepared(*refreshed.find("apply"));out.set("candidate_refresh",*refreshed.find("refresh"));out.set("refresh_applied_atomically",V::makeBool(true));
            prepared_.erase(std::remove_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==id->str;}),prepared_.end());return out;
        }
    }
    auto found=std::find_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==id->str;});
    if(found==prepared_.end())throw std::runtime_error("Prepared candidate missing, evicted or already applied");
    if(found->expires<=std::chrono::steady_clock::now()||found->revision!=revision||found->baseline!=fingerprint(document))throw std::runtime_error("Prepared candidate expired or document changed; explicitly refresh preview at the current revision");
    const auto* acceptance=args.find("accept_dfm");
    if(found->requiresDfmAcceptance&&(!acceptance||acceptance->t!=V::Bool||!acceptance->b))throw std::runtime_error("DFM_ACCEPTANCE_REQUIRED: review the retained comparison and explicitly pass accept_dfm:true");
    if(acceptance&&(acceptance->t!=V::Bool||!found->requiresDfmAcceptance))throw std::runtime_error("accept_dfm applies only to a retained manufacturing proposal");
    verifyAssemblyExternalReferences(*found->document);
    auto next=std::make_shared<Document>(materializePrepared(*found));V out=args.find("detail")&&args.find("detail")->asStr()=="changes"?compactCandidateResult(found->result):found->result;if(found->requiresDfmAcceptance){out.set("dfm_comparison",found->dfmComparison);out.set("dfm_accepted",V::makeBool(true));}
    validateDesignContainerTransition(document,*next);
    const bool metadata=found->metadataOnly;const auto committedId=found->id;V preparation=std::move(next->evaluationDiagnostics);if(preparation.t==V::Obj)preparation.set("recompute_ms",V::makeNum(next->recomputeMs));out.set("geometry_changed",V::makeBool(!out.find("geometry_recomputed")||out.find("geometry_recomputed")->b));
    // Assemble the response before publication so allocation failures here leave
    // the live document untouched. Metadata-only candidates already own their
    // validated authoring arrays; publishing them need not duplicate them again.
    V evaluation=V::makeObj();for(const char* key:{"recompute_ms","features_evaluated","features_reused","parallel_features","peak_parallel_features"})if(const auto* value=out.find(key))evaluation.set(key,*value);out.set("prepared_evaluation",evaluation);
    out.set("features_evaluated",V::makeNum(0));out.set("features_reused",V::makeNum(metadata?document.evalBodies.size():next->evalBodies.size()));out.set("parallel_features",V::makeNum(0));out.set("peak_parallel_features",V::makeNum(0));
    out.set("revision",V::makeNum((double)(revision+1)));out.set("geometry_recomputed",V::makeBool(false));out.set("applied_prepared",V::makeBool(true));out.set("recompute_ms",V::makeNum(0));remember();
    if(metadata){document.assembly=std::move(next->assembly);document.schematics=std::move(next->schematics);document.manufacturingPlans=std::move(next->manufacturingPlans);document.features=std::move(next->features);document.materials=std::move(next->materials);document.bomDocumentId=std::move(next->bomDocumentId);document.imageAssets=std::move(next->imageAssets);document.stamps=std::move(next->stamps);}
    else{auto activity=document.agentActivity;auto usage=document.usage;auto history=std::move(document.iterationHistory);document=std::move(*next);document.agentActivity=std::move(activity);document.usage=std::move(usage);document.iterationHistory=std::move(history);}
    resetEvaluationDiagnostics074B(document,"prepared_publish");if(preparation.t==V::Obj)document.evaluationDiagnostics.set("preparation",std::move(preparation));
    document.recomputeMs=0;document.recomputeEvaluated=0;document.recomputeReused=document.evalBodies.size();document.recomputeProjectionBuilds=0;document.recomputeProjectionReused=0;document.parallelFeatures=0;document.peakParallelFeatures=0;
    ++revision;prepared_.erase(std::remove_if(prepared_.begin(),prepared_.end(),[&](const Prepared& p){return p.id==committedId;}),prepared_.end());trimPrepared();
    return out;
}
}
