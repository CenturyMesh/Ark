// Real Win32 mouse release, guarded private preparation, then owner-thread publication.
static int deferredJointCommitTest088(HWND window,HDC dc,const std::string& shotPath){
    using V=arkjson::Value;
    using Clock=std::chrono::steady_clock;
    const bool savedTest=g_testDeferredCommit088,savedAuthoring=g_authoringUiTestMode;
    const unsigned savedDelay=g_authoringTestDelayMs.load();
    struct Restore{
        bool test,authoring;unsigned delay;
        ~Restore(){g_testDeferredCommit088=test;g_authoringUiTestMode=authoring;g_authoringTestDelayMs=delay;}
    } restore{savedTest,savedAuthoring,savedDelay};
    auto check=[](bool ok,const std::string& message){if(!ok)throw std::runtime_error(message);};
    auto call=[&](const char* tool,V args){
        args.set("expected_revision",V::makeNum(static_cast<double>(g_session.revision)));
        runTool(tool,args);check(!g_error,std::string(tool)+" / "+g_status);
    };
    auto sameWorld=[](const std::vector<Mat4>& a,const std::vector<Mat4>& b,double tolerance=1e-8){
        if(a.size()!=b.size())return false;
        for(size_t i=0;i<a.size();++i)for(int e=0;e<16;++e)if(std::abs(a[i].m[e]-b[i].m[e])>tolerance)return false;
        return true;
    };
    auto historyCount=[](){
        const auto* rows=g_doc.iterationHistory.find("nodes");return rows?rows->arr.size():size_t(0);
    };
    auto wait=[&]{
        const auto deadline=Clock::now()+std::chrono::seconds(20);
        while(deferredJointCommitActive088()){
            MSG msg{};
            for(unsigned count=0;count<64&&PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);++count){
                check(msg.message!=WM_QUIT,"Unexpected quit during joint verification");
                TranslateMessage(&msg);DispatchMessageW(&msg);
            }
            pollDeferredJointCommit088();
            check(Clock::now()<deadline,"Joint verification did not finish");
            if(deferredJointCommitActive088())std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    auto capture=[&]{
        drawBusyFrame(dc);glFinish();
        Image image;image.w=winW;image.h=winH;image.px.resize(static_cast<size_t>(winW)*winH*3);
        std::vector<u8> pixels(image.px.size());glReadBuffer(GL_BACK);glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,winW,winH,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
        for(int y=0;y<winH;++y)std::copy_n(pixels.data()+static_cast<size_t>(winH-1-y)*winW*3,winW*3,
                                              image.px.data()+static_cast<size_t>(y)*winW*3);
        check(writePNG(shotPath.c_str(),image),"Could not save pending joint capture");
    };
    try{
        const auto folder=std::filesystem::u8path(shotPath).parent_path();
        if(!folder.empty())std::filesystem::create_directories(folder);
        g_authoringTestDelayMs=0;g_session.suppressIterationHistory(false);
        call("doc_new",V::makeObj());
        V fixture;check(arkjson::parse(R"({"commands":[
          {"op":"feature.add","type":"box","name":"Carrier","p":{"dx":24,"dy":12,"dz":8}},
          {"op":"assembly.add","name":"Bearing","feature":1,"fixed":true,"visible":false},
          {"op":"assembly.add","name":"Rotor","feature":1},
          {"op":"assembly.add","name":"Guide","feature":1,"fixed":true,"visible":false,"p":{"tx":90,"ry":90}},
          {"op":"assembly.add","name":"Rack","feature":1,"p":{"tx":90,"ry":90}},
          {"op":"mate.add","a":"Bearing","b":"Rotor","type":"revolute","reference_a":"Z","reference_b":"Z"},
          {"op":"mate.add","a":"Guide","b":"Rack","type":"prismatic","reference_a":"Z","reference_b":"Z","limits":{"min":-20,"max":20}},
          {"op":"mate.add","a":"Rotor","b":"Rack","type":"rack_pinion","reference_a":"Z","reference_b":"Z","motion":{"pitch_radius":10,"direction":-1}}
        ]})",fixture),"Invalid synthetic rack fixture");
        call("doc_apply",std::move(fixture));
        g_assistantDockOpen=false;g_toolsOpen=false;g_navMode=0;g_swap=false;g_cameraOrtho=true;layout();frameScene();
        target=tTarget;dist=tDist;yaw=tYaw;pitch=tPitch;drawFrame(dc);
        g_testDeferredCommit088=true;g_authoringUiTestMode=true;
        constexpr unsigned delay=900;g_authoringTestDelayMs=delay;
        std::vector<double> releaseTimes;
        auto preview=[&]{
            const auto found=std::find(g_instanceIds.begin(),g_instanceIds.end(),u64(4));
            check(found!=g_instanceIds.end(),"Rack is absent from the live scene");
            const auto slot=static_cast<int>(found-g_instanceIds.begin());
            prepareComponentMove(slot,false);
            check(g_componentMove.joint.constrained&&g_componentMove.joint.mode=="translate","Expected a coupled prismatic drive");
            drawFrame(dc);
            float sx=0,sy=0;
            const auto center=g_instanceWorld[slot].transformPoint(g_reports[g_instancePart[slot]].bounds.center());
            check(projectScreen(center,sx,sy),"Unable to project the rack");
            const POINT start{static_cast<LONG>(std::lround(sx)),static_cast<LONG>(std::lround(sy))};
            check(pickBody(start.x,start.y)==slot,"Projected pointer did not hit the rack");
            SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(start.x,start.y));
            check(g_componentMove.dragging&&!g_error,"Real mouse-down did not begin joint motion");
            const auto joint=g_componentMove.joint;float ax=0,ay=0,bx=0,by=0;
            check(projectScreen(joint.origin,ax,ay)&&projectScreen(joint.origin+joint.axis*6.,bx,by),"Unable to project joint travel");
            const POINT end{start.x+static_cast<LONG>(std::lround(bx-ax)),start.y+static_cast<LONG>(std::lround(by-ay))};
            SendMessageW(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(end.x,end.y));
            flushComponentInput();
            check(!g_error&&std::abs(g_componentMove.delta)>2.,"Real mouse movement did not publish the coupled preview");
            return end;
        };
        auto release=[&](bool invalid){
            const auto world=g_instanceWorld;
            const auto end=preview();const auto shown=g_instanceWorld;
            check(!sameWorld(world,shown),"Joint preview remained at its committed position");
            const auto started=Clock::now();
            if(invalid){
                // Simulate a private exact-driver rejection after a valid displayed sample.
                // Keep the limited joint and all of the public acceptance checks intact.
                g_componentMove.delta=100.;g_componentMove.dragging=false;applyComponentMove(true);ReleaseCapture();
            }else SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(end.x,end.y));
            const double ms=std::chrono::duration<double,std::milli>(Clock::now()-started).count();
            releaseTimes.push_back(ms);
            check(deferredJointCommitActive088()&&g_preparingEdit,"Release waited for publication or failed to start verification");
            check(ms<delay*0.75,"Mouse-up exceeded the artificial worker-delay threshold");
            check(sameWorld(shown,g_instanceWorld),"Release snapped the visible rack back before verification finished");
            return shown;
        };
        const auto baseline=g_instanceWorld;
        const auto source=iterationAuthoring(g_doc).dump();const auto before=g_session.revision;const auto initialNodes=historyCount();
        const auto shown=release(false);
        check(g_session.revision==before&&iterationAuthoring(g_doc).dump()==source,"Release modified live authoring before verification");
        const auto cameraBefore=cameraView();
        const int x=viewX+viewW/2,y=viewY+viewH/2;
        SendMessageW(window,WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(x,y));
        SendMessageW(window,WM_MOUSEMOVE,MK_MBUTTON,MAKELPARAM(x+64,y+28));SendMessageW(window,WM_MBUTTONUP,0,MAKELPARAM(x+64,y+28));
        check(deferredJointCommitActive088()&&g_session.revision==before,"Navigation prematurely published the drive");
        const auto cameraAfter=cameraView();
        check(!std::equal(std::begin(cameraBefore.m),std::end(cameraBefore.m),std::begin(cameraAfter.m)),"Camera could not orbit during joint verification");
        capture();wait();
        check(!g_error&&g_session.revision==before+1&&historyCount()==initialNodes+1,"Successful drive did not publish exactly one revision and journal node: "+g_status);
        check(sameWorld(shown,g_instanceWorld,1e-6),"Committed coupled placement disagrees with the displayed preview");
        call("doc_undo",V::makeObj());
        check(g_session.revision==before+2&&iterationAuthoring(g_doc).dump()==source&&sameWorld(baseline,g_instanceWorld),"One Undo did not restore the drive");
        for(bool invalid:{false,true}){
            g_error=false;const auto revision=g_session.revision;const auto nodes=historyCount();
            release(invalid);
            if(!invalid)SendMessageW(window,WM_KEYDOWN,VK_ESCAPE,0);
            wait();
            check(g_error&&g_session.revision==revision&&historyCount()==nodes&&iterationAuthoring(g_doc).dump()==source,
                  invalid?"Rejected joint mutated live authoring":"Escape published a cancelled joint");
            check(sameWorld(baseline,g_instanceWorld),invalid?"Rejected drive retained its preview":"Cancelled drive retained its preview");
        }
        V receipt=V::makeObj(),times=V::makeArr();for(double t:releaseTimes)times.arr.push_back(V::makeNum(t));
        receipt.set("release_ms",std::move(times));receipt.set("worker_delay_ms",V::makeNum(delay));
        receipt.set("published_revisions",V::makeNum(1));receipt.set("passed",V::makeBool(true));
        std::ofstream out(std::filesystem::u8path(shotPath+".deferred.json"));out<<receipt.dump();out.close();check(bool(out),"Could not write deferred joint receipt");
        g_error=false;return 0;
    }catch(const std::exception& e){
        g_authoringTestDelayMs=0;
        if(deferredJointCommitActive088()){SendMessageW(window,WM_KEYDOWN,VK_ESCAPE,0);try{wait();}catch(...){}}
        std::fprintf(stderr,"Deferred joint commit: %s / %s\n",e.what(),g_status.c_str());return 974;
    }
}
