static int studioIdleRedrawTest(HWND window,HDC dc){
    auto failure=[](const char* detail){std::fprintf(stderr,"Studio idle redraw: %s\n",detail);return 965;};
    auto dispatch=[]{
        MSG message;
        while(PeekMessage(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessage(&message);}
    };
    // Exercise genuine Win32 window states on a non-activating, off-screen window.
    SetWindowPos(window,nullptr,-24000,0,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    ShowWindow(window,SW_SHOWNOACTIVATE);
    g_swap=false;
    StudioFrameLoop loop;
    dispatch();
    if(!loop.update(window,dc))return failure("initial frame was skipped");
    dispatch();
    loop.update(window,dc);
    if(loop.update(window,dc))return failure("a static view submitted another frame before its heartbeat");
    loop.nextRefresh=StudioClock::now();
    if(!loop.update(window,dc))return failure("timed status displays lost their heartbeat");

    // The test extends the deadline to distinguish an actual message wake from the heartbeat.
    dispatch();
    loop.nextRefresh=StudioClock::now()+std::chrono::seconds(5);
    const bool oldWire=wireframe;
    std::thread input([window]{Sleep(30);PostMessage(window,WM_KEYDOWN,'W',0);});
    const auto deadline=StudioClock::now()+std::chrono::seconds(2);
    while(wireframe==oldWire&&StudioClock::now()<deadline){loop.wait(window);dispatch();}
    input.join();
    if(wireframe==oldWire||StudioClock::now()>=deadline||!loop.update(window,dc))return failure("posted keyboard input failed to wake and redraw");
    SendMessage(window,WM_KEYDOWN,'W',0);
    if(wireframe!=oldWire||!loop.update(window,dc))return failure("synchronous input was missed");

    const u64 revision=g_session.revision;
    int x=-1,y=-1,body=-1;
    for(int row=viewY+80;row<viewY+viewH-60&&body<0;row+=11){
        for(int col=viewX+30;col<viewX+viewW-100;col+=11){
            body=pickBody(col,row);
            if(body>=0){x=col;y=row;break;}
        }
    }
    if(body<0)return failure("no selectable body in the synthetic scene");
    SendMessage(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
    SendMessage(window,WM_LBUTTONUP,0,MAKELPARAM(x,y));
    if(selBody!=body||!loop.update(window,dc))return failure("selection failed to wake the frame");
    const auto oldYaw=yaw;
    SendMessage(window,WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(x,y));
    SendMessage(window,WM_MOUSEMOVE,MK_MBUTTON,MAKELPARAM(x+40,y+16));
    SendMessage(window,WM_MBUTTONUP,0,MAKELPARAM(x+40,y+16));
    if(yaw==oldYaw||!loop.update(window,dc))return failure("orbit was lost after idle");

    // Sheet playback advances against real elapsed time while the surface is unavailable.
    ShowWindow(window,SW_SHOWMINNOACTIVE);
    dispatch();
    g_foldProgress=0;g_foldPlaying=true;
    g_mediaLastTick044B=GetTickCount64()-100;
    const auto previousMediaTick=g_mediaLastTick044B;
    const double pausedMediaTime=g_mediaClock044B;
    g_previousStudioTick=StudioClock::now()-std::chrono::milliseconds(25);
    if(!IsIconic(window)||loop.update(window,dc)||g_foldProgress<=0)return failure("minimized playback or presentation is incorrect");
    if(g_mediaClock044B!=pausedMediaTime||g_mediaLastTick044B<=previousMediaTick)return failure("minimized media accumulated hidden time");
    const unsigned busyFrames=g_busyFrameCount;
    drawBusyFrame(dc);
    if(g_busyFrameCount!=busyFrames)return failure("minimized progress overlay submitted a frame");
    g_foldPlaying=false;
    const auto resumeTime=GetTickCount64();
    g_mediaLastTick044B=resumeTime-500;
    ShowWindow(window,SW_SHOWNOACTIVATE);
    dispatch();
    if(IsIconic(window)||!loop.update(window,dc)||selBody!=body||g_session.revision!=revision)
        return failure("the restored frame lost selection or changed the document");
    if(g_mediaLastTick044B<resumeTime)return failure("the restored media clock included the last minimized wait");
    ShowWindow(window,SW_HIDE);
    if(loop.update(window,dc))return failure("hidden window submitted a frame");
    return 0;
}
