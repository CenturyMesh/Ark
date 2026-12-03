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

struct StudioFrameLoop {
    StudioClock::time_point nextRefresh{};
    bool wasMinimized=false;
    bool update(HWND window,HDC dc){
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
        return studioDisplayAdvancing()||g_studioClockVisual||chatDockRunning()||g_sketchDrawing.active
            ||!g_draftViews.empty()||(g_pathTracing&&g_trace.active&&g_trace.samples<kTraceSampleLimit);
    }
};
