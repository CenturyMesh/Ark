// Timed at the consumer, while a separate Win32 producer posts mouse samples.
// The report distinguishes input dispatch, completed visual poses and input age.
static arkjson::Value profileQueuedJoint088(HWND window,HDC dc,int x,int y,double amplitude){
    using V=arkjson::Value;using Clock=std::chrono::steady_clock;
    const auto since=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
    constexpr double degreesPerPixel=.08;
    g_componentMove.tangentX=degreesPerPixel;g_componentMove.tangentY=0.;
    moveComponentDrag(x,y);drawFrame(dc);glFinish();
    const auto start=Clock::now();
    constexpr int samples=360;constexpr auto interval=std::chrono::milliseconds(4);
    std::atomic_bool sent=false,posted=true;
    std::vector<double> producerDelay;producerDelay.reserve(samples);
    size_t distinctInputs=0;
    std::thread producer([&]{
        HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,0x2 /* high resolution */,TIMER_MODIFY_STATE|SYNCHRONIZE);
        int prior=0;
        for(int i=1;i<=samples;++i){
            const auto deadline=start+interval*i;
            const auto remaining=std::chrono::duration_cast<std::chrono::nanoseconds>(deadline-Clock::now()).count();
            if(timer&&remaining>0){
                LARGE_INTEGER due{};due.QuadPart=-std::max<long long>(1,remaining/100);
                if(SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))WaitForSingleObject(timer,INFINITE);
                else std::this_thread::sleep_until(deadline);
            }else if(remaining>0)std::this_thread::sleep_until(deadline);
            producerDelay.push_back(std::max(0.,since(deadline,Clock::now())));
            const int dx=static_cast<int>(std::lround(amplitude/degreesPerPixel*std::sin(i*(1.85*K_PI/samples))));
            if(dx!=prior){++distinctInputs;prior=dx;}
            if(!PostMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+dx,y))){posted=false;break;}
        }
        if(timer)CloseHandle(timer);
        sent=true;
    });
    struct Join {std::thread& t;~Join(){if(t.joinable())t.join();}} join{producer};
    size_t dispatches=0,frames=0;
    std::vector<double> dispatch,spacing;
    auto last=start;bool waited=false;
    const auto startingPublishes=g_componentMove.publishedPoses;
    for(;;){
        const auto begin=Clock::now();MSG msg{};bool had=false;
        while(PeekMessageW(&msg,window,WM_MOUSEMOVE,WM_MOUSEMOVE,PM_REMOVE)){
            g_collectingJointInput=true;DispatchMessageW(&msg);g_collectingJointInput=false;
            had=true;++dispatches;
            if(Clock::now()-begin>std::chrono::milliseconds(3))break;
        }
        while(PeekMessageW(&msg,window,WM_APP+47,WM_APP+47,PM_REMOVE)){}
        const auto before=g_componentMove.publishedPoses;
        if(had)dispatch.push_back(since(begin,Clock::now()));
        flushComponentInput();
        if(g_error)throw std::runtime_error(g_status);
        if(g_componentMove.publishedPoses!=before){
            drawFrame(dc);glFinish();const auto shown=Clock::now();
            if(frames)spacing.push_back(since(last,shown));last=shown;++frames;
        }
        if(sent&&!had&&(!g_componentMove.workerToken||g_componentMove.displaySequence==g_componentMove.requestSequence)){
            if(waited)break;waited=true;
        }else waited=false;
        if(Clock::now()-start>std::chrono::seconds(10))throw std::runtime_error("Joint worker did not drain final input");
        MsgWaitForMultipleObjectsEx(0,nullptr,1,QS_MOUSEMOVE|QS_POSTMESSAGE,MWMO_INPUTAVAILABLE);
    }
    producer.join();
    if(!posted||dispatches!=samples||frames<2)throw std::runtime_error("Pointer stream did not produce and drain the expected samples");
    auto quantile=[](std::vector<double> values,double p){std::sort(values.begin(),values.end());return values.empty()?0.:values[static_cast<size_t>(std::ceil(values.size()*p))-1];};
    V result=V::makeObj();result.set("input_hz",V::makeNum(250));result.set("dispatched",V::makeNum(static_cast<double>(dispatches)));
    result.set("displayed_frames",V::makeNum(static_cast<double>(frames)));result.set("elapsed_ms",V::makeNum(since(start,Clock::now())));
    result.set("distinct_input_positions",V::makeNum(static_cast<double>(distinctInputs)));
    result.set("producer_lateness_p95_ms",V::makeNum(quantile(producerDelay,.95)));
    result.set("dispatch_slice_p95_ms",V::makeNum(quantile(dispatch,.95)));
    result.set("frame_interval_p50_ms",V::makeNum(quantile(spacing,.50)));result.set("frame_interval_p95_ms",V::makeNum(quantile(spacing,.95)));
    result.set("published_poses",V::makeNum(static_cast<double>(g_componentMove.publishedPoses-startingPublishes)));
    return result;
}
