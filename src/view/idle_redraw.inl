// The main window receives both queued input and synchronous Win32 notifications.
static bool studioInputMessage(UINT message){
    if(message==WM_MOUSEMOVE && g_componentMove.dragging)return false; // Pose publication requests the frame.
    return (message>=WM_KEYFIRST&&message<=WM_KEYLAST)||(message>=WM_MOUSEFIRST&&message<=WM_MOUSELAST)
        ||message==WM_MOUSELEAVE||message==WM_CAPTURECHANGED||message==WM_COMMAND||message==WM_HSCROLL||message==WM_VSCROLL;
}

static bool studioDisplayAdvancing(){
    const double positionEpsilon=1e-6*std::max(1.,std::abs(dist));
    const bool cameraMoving=std::abs(tYaw-yaw)>1e-6||std::abs(tPitch-pitch)>1e-6
        ||std::abs(tDist-dist)>positionEpsilon||(tTarget-target).len()>positionEpsilon;
    const bool playback=g_foldPlaying||g_sheetPlayingId||g_allSheetsPlaying||g_suspSpinPlaying||g_motionPlaying
        ||g_bakedMotions.playing||g_explode.animating||g_inertial056.playing||g_rubber059.playing||g_manufacturing060.playing;
    const bool pending=g_directAuthoring.pending||g_cableGuide035.pending||g_surfaceEdit059.pending||g_surfaceEdit059.loading
        ||g_inertial056.running||g_rubber059.running||g_manufacturing060.worker.valid()||g_manufacturing060.slicer.valid()
        ||g_transmission061.worker.valid()||exactJobsActive046()!=0||(g_preparingEdit&&!deferredJointCommitActive088());
    return cameraMoving||playback||pending;
}

// 090B: once a second, on the GL thread, bound what Studio retains optionally.
// Always: the conversation view and idle pointer overlays. Only with
// ARK_PROCESS_MEMORY_MAX_MB and the private commit above it: the outstanding
// overage (what was not already given back) is released once, in order:
// decoded native results, the body memo (oldest first), idle GPU meshes and,
// between operations, the session's rebuildable mesh cache. What was released
// is credited to the process ledger, so later samples of the same overage
// release nothing more. No document, revision or visible geometry changes.
struct StudioMemoryTrim090B {ULONGLONG next=0;std::uint64_t overBudgetTicks=0,lastOverBytes=0,releasedBytes=0;};
static StudioMemoryTrim090B g_memoryTrim090B;
static void studioMemoryTick090B(){
    const ULONGLONG now=GetTickCount64();if(now<g_memoryTrim090B.next)return;g_memoryTrim090B.next=now+1000;
    assistant_chat::trimChatLog090B();releaseIdleMeshPointerOverlay090B();
    std::uint64_t outstanding=0;
    try{const auto overrides=ark::resourceOverrides071D();if(!overrides.processBudgetBytes||!*overrides.processBudgetBytes)return;
        const auto policy=ark::currentResourcePolicy071D();if(!policy.processPressureLimited)return; // settles the process ledger
        ++g_memoryTrim090B.overBudgetTicks;g_memoryTrim090B.lastOverBytes=policy.processOverBudgetBytes;outstanding=policy.processOutstandingBytes;}
    catch(...){return;} // invalid thread overrides are reported where they are used
    if(!outstanding)return;
    const size_t asked=(size_t)std::min<std::uint64_t>(outstanding,std::numeric_limits<size_t>::max());
    size_t released=ark::releaseNativeDecodedCache090B(asked);if(released<asked)released+=ark::releaseNativeBodyCache090B(asked-released);
    if(released<asked&&g_displayMeshIdleBytes056){const size_t idle=g_displayMeshIdleBytes056,rest=asked-released;trimDisplayMeshCache056(idle>rest?idle-rest:0);released+=idle-g_displayMeshIdleBytes056;}
    if(released<asked&&!g_busy&&!g_preparingEdit&&!chatDockRunning()&&!deferredJointCommitActive088())released+=g_session.releaseOptionalMemory090B();
    ark::creditProcessBudgetRelease090B(std::min<std::uint64_t>(released,outstanding));g_memoryTrim090B.releasedBytes+=released;
}

struct StudioFrameLoop {
    StudioClock::time_point nextRefresh{};
    bool wasMinimized=false;
    bool update(HWND window,HDC dc){
        studioMemoryTick090B();
        const bool minimized=IsIconic(window)!=FALSE;
        if(wasMinimized&&!minimized&&g_mediaLastTick044B)g_mediaLastTick044B=GetTickCount64();
        wasMinimized=minimized;
        if(minimized||!IsWindowVisible(window)){
            // Continue model-independent playback, preview completion and panel jobs.
            // Keep the existing media clock's minimized/restore semantics.
            advanceStudioDisplay();
            if(g_mediaLastTick044B)tickMedia044B();
            if(g_displayMeshIdleBytes056)trimDisplayMeshCache056();
            g_studioFrameRequested=true;
            return false;
        }
        if(!g_studioFrameRequested&&!continuous()&&StudioClock::now()<nextRefresh)return false;
        g_studioFrameRequested=false;
        if(deferredJointCommitActive088())drawBusyFrame(dc);else drawFrame(dc);
        nextRefresh=StudioClock::now()+std::chrono::milliseconds(deferredJointCommitActive088()?100:250);
        return true;
    }

    void wait(HWND window) const {
        const bool visible=IsWindowVisible(window)&&!IsIconic(window);
        if(visible&&(g_studioFrameRequested||continuous()))return; // SwapBuffers paces active frames.
        const bool advancing=studioDisplayAdvancing();
        const auto remaining=std::chrono::ceil<std::chrono::milliseconds>(nextRefresh-StudioClock::now()).count();
        DWORD timeout=visible?static_cast<DWORD>(std::max<std::int64_t>(0,remaining)):(advancing?40:250);
        if(deferredJointCommitActive088())timeout=std::min<DWORD>(timeout,16);
        // INPUTAVAILABLE also wakes for messages PeekMessage already saw before its 4-ms input slice expired.
        MsgWaitForMultipleObjectsEx(0,nullptr,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(!advancing)g_previousStudioTick=StudioClock::now(); // First input starts easing from the displayed pose.
    }

    static bool continuous(){
        return studioDisplayAdvancing()||g_studioClockVisual||chatDockRunning()||voicePromptActive()||g_sketchDrawing.active
            ||!g_draftViews.empty()||(g_pathTracing&&g_trace.active&&g_trace.samples<kTraceSampleLimit);
    }
};
