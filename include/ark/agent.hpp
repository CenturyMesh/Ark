#pragma once
#include "ark/serialize.hpp"
#include "ark/mesh_query.hpp"
#include "ark/mesh_analysis.hpp"
#include "ark/failure_record.hpp"
#include "ark/query_result_pages.hpp"
#include <chrono>
#include <set>
#include <map>
namespace ark {
struct Image;
bool metadataOnlyApply(const Document&,const arkjson::Value& args);
bool rigidPlacementOnlyApply(const Document&,const arkjson::Value& args);
arkjson::Value snapshotImageResult(const Image&,const arkjson::Value& visualEvidence,const std::string& path={});
// A session owns its document. UI and MCP call the same command implementation.
// Calls are serialized by the host; no process-global document state.
class AgentSession {
    struct Prepared;
public:
    // A worker can hand off the validated receipt, never a bare foreign ID.
    // Hosts must serialize adoption with live session writes.
    class PreparedTransfer {
    public:
        PreparedTransfer(PreparedTransfer&&) noexcept = default;
        PreparedTransfer& operator=(PreparedTransfer&&) noexcept = default;
        PreparedTransfer(const PreparedTransfer&) = delete;
        PreparedTransfer& operator=(const PreparedTransfer&) = delete;
        const Document& document() const;
        const std::string& id() const;
        const arkjson::Value& result() const;
    private:
        friend class AgentSession;
        explicit PreparedTransfer(std::shared_ptr<Prepared> value):value_(std::move(value)){}
        std::shared_ptr<Prepared> value_;
          mutable std::unique_ptr<Document> materialized_;
    };
    Document document;
    u64 revision=0;
    std::shared_ptr<QueryResultPages> queryResultPages=std::make_shared<QueryResultPages>();
    // Unsaved sessions have a private ephemeral memory scope. Persistent CAD
    // identities use their saved project key; no scope is written to .ark.
    std::string memorySessionScope;
    std::string memoryActor;
    std::string memoryProjectOverride; // Host-selected coding project; never a model argument.
    arkjson::Value call(const std::string& tool,const arkjson::Value& args);
    arkjson::Value info() const;
    arkjson::Value reviewBom(const arkjson::Value& args);
    arkjson::Value bomCompletionCheck(bool onlyIfAuthored=false,bool allowTaskReview=false) const;
    // Host-owned boundary, never resettable through an agent tool.
    void beginBomTask(bool continuation=false);
    arkjson::Value bomTaskScope() const;
    void markBomAuthored(){bomAuthored_=true;}
    // 093D: remembers that the model received an image of the whole current
    // design. A live viewport capture with nothing hidden counts as one.
    void noteDesignShown();
    // Host verdict before an agent run ends. Without audit: {needed}, whether
    // this task changed the visible shape. With {audit,image_input}: allowed, or
    // the findings to act on, once per shape and at most three times per task.
    arkjson::Value designCompletionCheck(const arkjson::Value& request);
    void resetBomReview(){bomAuthored_=false;bomReview_={};bomTaskReview_={};bomTaskActive_=false;bomTaskBaseline_.clear();bomTaskError_.clear();bomInspectedHash_.clear();bomInspectedItems_.clear();designTaskActive_=false;designTaskShape_.clear();designShown_.clear();designReminded_.clear();designReminders_=0;bomInspectedRevision_=~u64(0);}
    void observeBomInspection(const arkjson::Value& bom);
    static arkjson::Value tools(bool detailed=false);
    arkjson::Value preparePreview(const arkjson::Value& args);
    arkjson::Value preparedRecipe(const std::string& id) const;
    // Host-only lifecycle cleanup; no authoring/revision change. Unknown or
    // already-consumed IDs are harmless. Hosts serialize access to the session.
    bool discardPreparedCandidate(const std::string& id);
    arkjson::Value proposeManufacturing(const arkjson::Value& args);
    arkjson::Value commitPrepared(const arkjson::Value& args);
    arkjson::Value snapshotCandidate(const arkjson::Value& args);
    std::unique_ptr<PreparedTransfer> takePreparedCandidate(const std::string& id);
    void adoptPreparedCandidate(PreparedTransfer&&, u64 expectedRevision);
    // Host-only completion: run the original request through normal transaction,
    // history and failure guards while dispatch consumes a private worker receipt.
    arkjson::Value completePreparedApply(const arkjson::Value& originalArgs,std::unique_ptr<PreparedTransfer> transfer,const arkjson::Value& rejection={});
    arkjson::Value failureInfo(const arkjson::Value& args) const;
    arkjson::Value failureExport(const arkjson::Value& args) const;
    arkjson::Value failureReplay(const arkjson::Value& args);
    void suppressFailureCapture(bool value=true){suppressFailures_=value;}
    // Scratch geometry probes opt out; only committed document edits are journaled.
    void suppressIterationHistory(bool value=true){suppressHistory_=value;}
    // 090B host diagnostics, not an agent tool: undo/redo snapshots, session
    // mesh cache and prepared candidates currently retained by this session.
    arkjson::Value memoryInfo090B() const;
    // 090B host-only: drops the rebuildable mesh cache and expired candidates;
    // returns the accounted bytes released. No authoring/revision change. Hosts
    // serialize access to the session.
    size_t releaseOptionalMemory090B();
private:
    bool bomAuthored_=false;
    arkjson::Value bomReview_;
    arkjson::Value bomTaskReview_;
    bool bomTaskActive_=false;
    std::map<u64,std::string> bomTaskBaseline_;
    std::string bomTaskError_;
    std::string bomInspectedHash_;
    u64 bomInspectedRevision_=~u64(0);
    std::set<u64> bomInspectedItems_;
    bool designTaskActive_=false;
    std::string designTaskShape_;
    std::set<std::string> designShown_,designReminded_;
    int designReminders_=0;
    arkjson::Value contextGraphCache_;
    std::string contextGraphSource_;
    std::string contextGraphStamp_;
    arkjson::Value dispatch(const std::string& tool,const arkjson::Value& args);
    bool suppressHistory_=false;
    bool suppressFailures_=false;
    std::vector<FailureRecord> failures_;
    arkjson::Value captureFailure(const std::string&,const arkjson::Value&,const arkjson::Value&,const std::string*,u64,arkjson::Value);
    size_t callDepth_=0;
    std::string hostPreparedApplyId_;
    arkjson::Value hostPreparedApplyRejection_;
    struct Prepared {
        std::string id, baseline;
        u64 revision=0;
        std::shared_ptr<Document> document;
          std::vector<u64> bodyOrder;
        std::vector<u64> deferredMeshes;
        arkjson::Value result;
        arkjson::Value recipe,readScope;
        std::string refreshUnsupported;
        std::chrono::steady_clock::time_point expires;
        size_t bytes=0;
        bool metadataOnly=false;
        bool requiresDfmAcceptance=false;
        arkjson::Value dfmComparison;
    };
    std::vector<Prepared> prepared_;
      static Document materializePrepared(const Prepared&);
      void compactPrepared(Prepared&);
      static size_t retainedValueBytes(const arkjson::Value&);
      size_t retainedCandidateBytes(const Prepared* extra=nullptr,bool includeExisting=true) const;
      void trimPrepared();
    std::vector<std::shared_ptr<const std::string>> undo_,redo_;
    void remember(bool projectBoundary=false,bool keepSnapshot=true);
    // 090B: stack snapshots are unreachable while the document has a journal.
    void dropUnreachableUndo090B();
    // 090B: least-recently-used entries leave first; see meshCache.
    struct Cache { Mesh mesh; MeshReport report; std::unique_ptr<MeshBVH> bvh; size_t bytes=0; u64 used=0; };
    u64 cacheClock_=0,cacheHits_=0,cacheMisses_=0,cacheEvictions_=0;
    std::unordered_map<u64,Cache> cache_;
    u64 cacheRevision_=~u64(0);
    AssemblyMotionProgram motionProgram_;
    u64 motionRevision_=~u64(0);
    Cache& meshCache(const arkjson::Value& args);
};
Document makeDemoDocument();
// Full saved-authoring serializations performed by context_graph. A repeated
// read of unchanged authoring does not increment this.
size_t contextGraphAuthoringSerializations();
}
