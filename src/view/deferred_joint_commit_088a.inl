// Release relinquishes the Win32 input handler immediately after capturing the
// candidate. The owner thread alone publishes it on a later event-loop tick.
struct DeferredJointCommit088 {
    arkjson::Value args;
    std::vector<Mat4> baseline;
    u64 revision=0,epoch=0;
    std::string rebakeFailure;
};
static std::optional<DeferredJointCommit088> g_deferredJoint088;
static std::optional<AsyncAuthoringWorker::Result> g_jointPublication088;
static bool g_testDeferredCommit088=false;

static bool deferredJointCommitActive088(){return g_deferredJoint088.has_value();}
static bool reusablePosePreparation088(const arkjson::Value& args){
    return g_posePreparation088.active && g_posePreparation088.revision==g_session.revision &&
        g_posePreparation088.epoch==g_objectDocumentEpoch && g_posePreparation088.usage==g_doc.usage.serial &&
        g_posePreparation088.activity==agentActivitySerial(g_doc) && g_posePreparation088.arguments.dump()==args.dump();
}
static void beginDeferredJointCommit088(ComponentMove& move,arkjson::Value args){
    if(g_deferredJoint088)throw std::runtime_error("A joint position is already being verified");
    ensureStudioAuthoringWorker088();
    g_reusedPosePreparation088=reusablePosePreparation088(args);
    if(g_reusedPosePreparation088)g_posePreparation088={};
    else{discardPosePreparation088();g_authoringWorker->start(g_doc,g_session.revision,g_objectDocumentEpoch,args);}
    g_deferredJoint088=DeferredJointCommit088{std::move(args),std::move(move.baseline),g_session.revision,g_objectDocumentEpoch,{}};
    g_preparingEdit=true;g_busyStarted=std::chrono::steady_clock::now();g_busyLabel="Verifying joint position";
    g_status="Verifying joint position / orbit and zoom available / Esc cancels";g_studioFrameRequested=true;
    std::lock_guard lock(g_busyProgressMutex);g_busyFeatureProgress={};
}
static std::optional<arkjson::Value> publishDeferredJointResult088(const arkjson::Value& args){
    if(!g_jointPublication088)return {};
    auto completed=std::move(*g_jointPublication088);g_jointPublication088.reset();
    if(completed.arguments.dump()!=args.dump())throw std::runtime_error("Prepared joint movement does not match this transaction");
    const auto started=std::chrono::steady_clock::now();
    g_progressTiming030.workerMs=completed.milliseconds;
    auto response=AsyncAuthoringWorker::publish(std::move(completed),g_session,g_objectDocumentEpoch,g_closing||g_busyClosePending);
    g_progressTiming030.resumeMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    return response;
}
static void pollDeferredJointCommit088(){
    if(!g_deferredJoint088||g_closing)return;
    if(g_authoringExternalCancel&&g_authoringExternalCancel())g_authoringWorker->cancel();
    auto result=g_authoringWorker->take();
    if(!result){
        const auto p=g_authoringWorker->progress();
        std::lock_guard lock(g_busyProgressMutex);g_busyFeatureProgress={p.feature,p.name,p.index,p.total,p.completed,p.reused};
        return;
    }
    auto pending=std::move(*g_deferredJoint088);g_deferredJoint088.reset();g_preparingEdit=false;
    const auto* detail=result->rejection.find("structuredContent");
    const auto* code=detail?detail->find("error_code"):nullptr;
    const bool cancelled=g_busyClosePending || (code&&code->str=="CANCELLED");
    g_jointPublication088=std::move(*result);
    try{
        runTool("doc_apply",pending.args);
        const auto* commands=pending.args.find("commands");
        if(g_error&&!cancelled&&commands&&commands->arr.size()>1&&
           g_session.revision==pending.revision&&g_objectDocumentEpoch==pending.epoch){
            // Preserve a valid manual drive if the optional bake no longer fits.
            pending.rebakeFailure=g_status;
            auto drive=*commands;drive.arr.resize(1);pending.args.set("commands",std::move(drive));
            g_authoringWorker->start(g_doc,g_session.revision,g_objectDocumentEpoch,pending.args);
            g_deferredJoint088=std::move(pending);g_preparingEdit=true;return;
        }
    }catch(const std::exception& e){g_error=true;g_status=e.what();}
    g_jointPublication088.reset();
    if(g_componentCablePreview){restoreMotionCables054B();g_componentCablePreview=false;}
    if(g_error){
        if(pending.revision==g_session.revision&&pending.epoch==g_objectDocumentEpoch&&pending.baseline.size()==g_instanceWorld.size()){
            g_instanceWorld=std::move(pending.baseline);rebuildDisplayBounds();refreshSelectionLines();
        }
    }else if(!pending.rebakeFailure.empty())g_status="Component movement saved / motion needs Bake: "+pending.rebakeFailure;
    else g_status="Component movement saved / Undo restores the previous placement";
    g_studioFrameRequested=true;InvalidateRect(g_window,nullptr,FALSE);
    if(g_busyClosePending){g_busyClosePending=false;PostMessageW(g_window,WM_CLOSE,0,0);}
}
