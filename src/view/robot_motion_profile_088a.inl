// Scripted native pointer messages use an isolated Studio and its actual gesture,
// renderer, transaction and persistence paths. No test writes its source drawing.
#ifdef ARK_STUDIO_MOTION_088A
#include "queued_joint_profile_088a.inl"
#endif
static int profileJointMotion088(HWND window,HDC dc,const std::string& specPath,const std::string& output){
    using V=arkjson::Value;using Clock=std::chrono::steady_clock;
    const auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
    const auto check=[](bool ok,const std::string& error){if(!ok)throw std::runtime_error(error);};
    auto number=[](const V& v,const char* key,double fallback){const auto* p=v.find(key);return p?p->asNum(fallback):fallback;};
    auto stats=[](std::vector<double> samples){
        V out=V::makeObj();if(samples.empty())return out;std::sort(samples.begin(),samples.end());
        auto q=[&](double p){return samples[static_cast<size_t>(std::ceil(p*samples.size()))-1];};
        out.set("median_ms",V::makeNum(q(.5)));out.set("p95_ms",V::makeNum(q(.95)));out.set("max_ms",V::makeNum(samples.back()));return out;
    };
    auto sameWorlds=[](const auto& a,const auto& b,double epsilon){
        if(a.size()!=b.size())return false;
        for(size_t i=0;i<a.size();++i)for(int k=0;k<16;++k)if(std::abs(a[i].m[k]-b[i].m[k])>epsilon)return false;
        return true;
    };
    V report=V::makeObj(),axes=V::makeArr(),playback=V::makeArr();bool valid=true;
    auto persist=[&]{report.set("axes",axes);report.set("playback",playback);report.set("passed",V::makeBool(valid));
        std::ofstream file(std::filesystem::u8path(output+".motion.json"),std::ios::binary);file<<report.dump();check(bool(file),"Cannot write motion report");};
    auto invoke=[&](const char* name,V args=V::makeObj()){args.set("expected_revision",V::makeNum(static_cast<double>(g_session.revision)));
        runTool(name,args);check(!g_error,g_status);};
    try{
        std::filesystem::create_directories(std::filesystem::u8path(output).parent_path());
        V spec=V::makeObj();
        if(!specPath.empty()){
            std::ifstream file(std::filesystem::u8path(specPath));const std::string json((std::istreambuf_iterator<char>(file)),{});
            check(arkjson::parse(json,spec),"Invalid motion profile configuration");
        }else{
            V requested=V::makeArr();
            for(int j=1;j<=6;++j){V axis=V::makeObj();axis.set("parameter",V::makeStr("j"+std::to_string(j)));requested.arr.push_back(axis);}
            spec.set("axes",std::move(requested));spec.set("frames",V::makeNum(18));spec.set("burst",V::makeNum(4));
            spec.set("commit",V::makeBool(true));spec.set("physical_gestures",V::makeBool(true));
        }
        auto flag=[&](const char* key){const auto* v=spec.find(key);return v&&v->t==V::Bool&&v->b;};
#ifdef ARK_STUDIO_MOTION_088A
        struct ResetPipeline {~ResetPipeline(){g_testJointPipeline088=false;g_collectingJointInput=false;g_testDeferredCommit088=false;}} resetPipeline;
#endif
        report.set("runtime",V::makeStr(app_iteration_code()));report.set("gpu",V::makeStr(reinterpret_cast<const char*>(glGetString(GL_RENDERER))));
        report.set("feature_count",V::makeNum(static_cast<double>(g_doc.features.size())));
        report.set("occurrences",V::makeNum(static_cast<double>(g_instanceWorld.size())));
        report.set("complete",V::makeBool(false));
        const auto inputPath=std::filesystem::u8path(g_path);
        auto inputDigest=[&]{
            std::ifstream input(inputPath,std::ios::binary);
            if(!input)throw std::runtime_error("Cannot verify the input drawing");
            return iterationSha256(std::string((std::istreambuf_iterator<char>(input)),{}));
        };
        const auto originalDigest=inputDigest();
        report.set("client_width",V::makeNum(winW));report.set("client_height",V::makeNum(winH));
        g_swap=false;g_assistantDockOpen=false;g_toolsOpen=false;g_grid=false;g_authoringUiTestMode=true;
        if(flag("edges"))g_showEdges=true;
        yaw=tYaw=number(spec,"yaw",.68);pitch=tPitch=number(spec,"pitch",.4);
        if(flag("z_up")){const auto cam=cameraFrame(yaw,pitch);cameraRoll=std::atan2(-cam.right.z,cam.up.z);}
        layout();frameScene();dist=tDist;target=tTarget;drawFrame(dc);glFinish();
#ifdef ARK_STUDIO_MOTION_088A
        g_testDeferredCommit088=flag("deferred");
#endif
        const int frameCount=std::clamp(static_cast<int>(number(spec,"frames",40)),2,600);
        const int burst=std::clamp(static_cast<int>(number(spec,"burst",1)),1,64);
        const double amplitude=number(spec,"amplitude_deg",14.);
        auto capture=[&]{
            Image image;image.w=winW;image.h=winH;std::vector<u8> pixels(static_cast<size_t>(winW)*winH*3);
            image.px.resize(pixels.size());glPixelStorei(GL_PACK_ALIGNMENT,1);glReadBuffer(GL_BACK);
            glReadPixels(0,0,winW,winH,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
            for(int y=0;y<winH;++y)std::copy_n(pixels.data()+static_cast<size_t>(winH-1-y)*winW*3,winW*3,image.px.data()+static_cast<size_t>(y)*winW*3);
            check(writePNG(output.c_str(),image),"Cannot capture joint display");
        };
        bool captured=false;
        if(const auto* configs=spec.find("axes"))for(const auto& item:configs->arr){
            V row=V::makeObj();row.set("config",item);axes.arr.push_back(row);auto& result=axes.arr.back();persist();
            const auto before=g_instanceWorld;const auto revision=g_session.revision;
            try{
                cancelComponentMove();g_error=false;
                const auto started=Clock::now();
                const auto* param=item.find("parameter");
                const u64 driver=static_cast<u64>(number(item,"driver",0)),mate=static_cast<u64>(number(item,"mate",0));
                if(param){
#ifdef ARK_STUDIO_MOTION_088A
                    bool armed=false;
                    for(size_t i=0;i<g_instanceIds.size();++i){
                        const auto bind=directAngleBinding(g_instanceIds[i]);
                        if(bind.parameter&&bind.parameter->name==param->str){prepareComponentMove(static_cast<int>(i),false);armed=true;break;}
                    }
                    check(armed,"No independently editable joint for "+param->str);
#else
                    throw std::runtime_error("This control has no direct parameter-joint gesture");
#endif
                }else{
                    const auto it=std::find(g_instanceIds.begin(),g_instanceIds.end(),driver);
                    check(it!=g_instanceIds.end(),"Driver is not displayed");
                    selBody=static_cast<int>(it-g_instanceIds.begin());g_pickKind=0;g_picked.clear();
                    ComponentMove move;move.driver=driver;move.revision=g_session.revision;move.epoch=g_documentEpoch;move.baseline=g_instanceWorld;
                    std::string error;check(buildAssemblyManipulation(g_doc,move.program,error),error);
                    check(selectAssemblyManipulationJoint(move.program,driver,mate,"rotate",move.joint,error),error);
#ifdef ARK_STUDIO_MOTION_088A
                    bindMotionSlots(move);
                    if(!move.rigidOnly)
#endif
                        move.path=std::make_shared<AssemblyManipulationPath>(move.program,driver,mate,"rotate");
                    move.armed=true;g_componentMove=std::move(move);refreshSelectionLines();
                }
                result.set("arm_ms",V::makeNum(ms(started,Clock::now())));
                const int startX=viewX+viewW/2,startY=viewY+viewH/2;
                g_componentMove.active=g_componentMove.dragging=true;g_componentMove.x=startX;g_componentMove.y=startY;g_componentMove.radial={};
                std::vector<double> inputTimes,frameTimes,totalTimes;
                size_t changes=0;auto previous=g_instanceWorld;
                for(int frame=0;frame<frameCount;++frame){
                    const auto start=Clock::now();
#ifdef ARK_STUDIO_MOTION_088A
                    g_collectingJointInput=true;
#endif
                    for(int s=1;s<=burst;++s){
                        const double phase=(frame+static_cast<double>(s)/burst)/frameCount;
                        const int x=startX+static_cast<int>(std::lround((amplitude/.35)*std::sin(phase*1.65*K_PI)));
                        SendMessage(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x,startY));
                    }
#ifdef ARK_STUDIO_MOTION_088A
                    g_collectingJointInput=false;flushComponentInput();
#endif
                    const auto posed=Clock::now();check(!g_error,g_status);
                    drawFrame(dc);glFinish();const auto end=Clock::now();
                    inputTimes.push_back(ms(start,posed));frameTimes.push_back(ms(posed,end));totalTimes.push_back(ms(start,end));
                    if(!sameWorlds(previous,g_instanceWorld,1e-8))++changes;
                    previous=g_instanceWorld;check(g_session.revision==revision,"Preview published a model revision");
                }
                check(changes>0,"Input produced no visible pose changes");
                result.set("frames",V::makeNum(frameCount));result.set("input_samples",V::makeNum(frameCount*burst));
                result.set("distinct_pose_changes",V::makeNum(static_cast<double>(changes)));
                result.set("input",stats(inputTimes));result.set("draw_to_gl",stats(frameTimes));result.set("input_to_gl",stats(totalTimes));
#ifdef ARK_STUDIO_MOTION_088A
                result.set("published_poses",V::makeNum(static_cast<double>(g_componentMove.publishedPoses)));
                result.set("live_cable_skin",V::makeBool(g_componentMove.canSkinCables));
#endif
                if(!captured){capture();captured=true;}
#ifdef ARK_STUDIO_MOTION_088A
                if(flag("paced")){
                    g_testJointPipeline088=true;
                    result.set("paced",profileQueuedJoint088(window,dc,startX,startY,amplitude));
                    g_testJointPipeline088=false;
                }
#endif
                const double delta=g_componentMove.delta;
                const auto posed=g_instanceWorld;
                if(flag("commit")){
#ifdef ARK_STUDIO_MOTION_088A
                    const auto hold=std::chrono::milliseconds(static_cast<int>(std::clamp(number(spec,"hold_ms",0),0.,30000.)));
                    if(hold.count()){
                        const auto held=Clock::now();
                        while(Clock::now()-held<hold){prepareSettledPose088();Sleep(8);}
                        result.set("held_ms",V::makeNum(ms(held,Clock::now())));
                        result.set("speculative_started",V::makeBool(g_posePreparation088.active));
                    }
#endif
                    const auto start=Clock::now();
                    const int endX=startX+static_cast<int>(std::lround(amplitude/(flag("paced")?.08:.35)*std::sin((flag("paced")?1.85:1.65)*K_PI)));
                    SendMessage(window,WM_LBUTTONUP,0,MAKELPARAM(endX,startY));
                    const auto handlerReturned=Clock::now();
                    result.set("release_handler_ms",V::makeNum(ms(start,handlerReturned)));
#ifdef ARK_STUDIO_MOTION_088A
                    const bool deferred=deferredJointCommitActive088();
                    result.set("deferred_commit",V::makeBool(deferred));
                    if(deferred){
                        check(g_session.revision==revision&&sameWorlds(posed,g_instanceWorld,2e-5),"Release changed the committed revision or lost the visible pose before validation");
                        const auto deadline=Clock::now()+std::chrono::seconds(90);
                        while(deferredJointCommitActive088()&&Clock::now()<deadline){pollDeferredJointCommit088();Sleep(4);}
                        check(!deferredJointCommitActive088(),"Exact joint validation timed out");
                    }
#endif
                    result.set("release_ms",V::makeNum(ms(start,Clock::now())));
#ifdef ARK_STUDIO_MOTION_088A
                    result.set("reused_exact_preparation",V::makeBool(g_reusedPosePreparation088));
                    result.set("commit_worker_ms",V::makeNum(g_progressTiming030.workerMs));
                    result.set("commit_publication_ms",V::makeNum(g_progressTiming030.resumeMs));
                    result.set("commit_recompute_ms",V::makeNum(g_doc.recomputeMs));
                    result.set("scene_rebuild_ms",V::makeNum(g_sceneRebuildMs));
#endif
                    check(!g_error,g_status);
                    check(g_session.revision==revision+1,"Release did not create exactly one revision");
                    check(sameWorlds(posed,g_instanceWorld,2e-5),"Committed pose differs from the last preview");
                    if(flag("persist")){
                        const std::string saved=output+".roundtrip.ark";
                        V path=V::makeObj();path.set("path",V::makeStr(saved));invoke("doc_save",path);
                        Document reopened;std::string error;check(loadDocument(saved.c_str(),reopened,&error),error);
                        reopened.recompute();std::vector<AssemblyPlacement> pp;check(resolveAssembly(reopened,pp,error),error);
                        for(size_t i=0;i<g_instanceIds.size();++i){
                            auto o=std::find_if(pp.begin(),pp.end(),[&](const auto& q){return q.node==g_instanceIds[i]&&q.copy==g_instanceCopies[i];});
                            check(o!=pp.end(),"Reopened occurrence missing");
                            for(int n=0;n<16;++n)check(std::abs(o->world.m[n]-posed[i].m[n])<2e-5,"Reopened pose mismatch");
                        }
                        result.set("reopened",V::makeBool(true));
                    }
                    invoke("doc_undo");check(sameWorlds(before,g_instanceWorld,2e-5),"Undo failed to restore original poses");
                }else{
                    SendMessage(window,WM_KEYDOWN,VK_ESCAPE,0);
                    check(g_session.revision==revision&&sameWorlds(before,g_instanceWorld,1e-12),"Cancel changed the document or displayed pose");
                }
                result.set("delta_deg",V::makeNum(delta));result.set("passed",V::makeBool(true));
                if(flag("physical_gestures")){
#ifdef ARK_STUDIO_MOTION_088A
                    // A real down/move/up or Escape on an explicitly armed axis.
                    if(param){
                        bool armed=false;
                        for(size_t i=0;i<g_instanceIds.size();++i){auto b=directAngleBinding(g_instanceIds[i]);if(b.parameter&&b.parameter->name==param->str){prepareComponentMove(static_cast<int>(i),true);armed=true;break;}}
                        check(armed,"Cannot re-arm direct angle");
                    }else{
                        const auto it=std::find(g_instanceIds.begin(),g_instanceIds.end(),driver);
                        check(it!=g_instanceIds.end(),"Physical driver not displayed");
                        AssemblyManipulationJoint label;label.mode="rotate";label.mate=mate;
                        g_dialogSmoke=3;g_dialogOverrides={jointChoiceLabel088(label)};
                        try{prepareComponentMove(static_cast<int>(it-g_instanceIds.begin()),true);}
                        catch(...){g_dialogSmoke=0;g_dialogOverrides.clear();throw;}
                        g_dialogSmoke=0;g_dialogOverrides.clear();check(g_componentMove.joint.mate==mate,"Explicit axis selection selected another joint");
                    }
                    int px=viewX+viewW-120,py=viewY+110;
                    if(pickBody(px,py)>=0){px=viewX+viewW-60;py=viewY+viewH/4;}
                    const auto original=g_instanceWorld;const auto rev=g_session.revision;
                    SendMessage(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(px,py));
                    check(g_componentMove.dragging,"Native button-down did not start armed joint");
                    for(int n=1;n<=4;++n)SendMessage(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(px+n*5,py+n*3));
                    check(!g_error&&std::abs(g_componentMove.delta)>1e-6,g_error?g_status:"Native pointer path did not move the axis");
                    SendMessage(window,WM_KEYDOWN,VK_ESCAPE,0);ReleaseCapture();
                    check(sameWorlds(original,g_instanceWorld,1e-12)&&g_session.revision==rev,"Physical cancellation failed");
                    result.set("physical_pointer",V::makeBool(true));
#endif
                }
            }catch(const std::exception& e){
#ifdef ARK_STUDIO_MOTION_088A
                if(deferredJointCommitActive088()){g_authoringWorker->cancel();pollDeferredJointCommit088();}
#endif
                valid=false;result.set("passed",V::makeBool(false));result.set("error",V::makeStr(e.what()));cancelComponentMove();g_error=false;
            }
            persist();
        }
        if(const auto* names=spec.find("playback"))for(const auto& name:names->arr){
            V row=V::makeObj();row.set("name",name);playback.arr.push_back(row);auto& result=playback.arr.back();
            try{
                stopBakedMotion();g_error=false;const auto original=g_instanceWorld;const auto rev=g_session.revision;
                const auto started=Clock::now();
                g_bakedMotions.selected=name.str;g_bakedMotions.open=true;refreshBakedMotions();
                std::string reason;bool ready=bakedMotionPlaybackAvailable(reason);
                while(!ready&&motion_cables_view_054b::state.worker.valid()){Sleep(5);pollMotionCables054B();ready=bakedMotionPlaybackAvailable(reason);}
                check(ready,reason);startBakedMotionDisplay();
                result.set("start_ms",V::makeNum(ms(started,Clock::now())));
                result.set("baked_fps",V::makeNum(g_bakedMotions.frames.fps));
                const auto last=std::min(1.,g_bakedMotions.frames.duration);
                auto prior=g_instanceWorld;size_t changed=0,held=0,maxHold=0;std::vector<double> times;
                for(int n=1;n<=120;++n){
                    const auto start=Clock::now();g_bakedMotions.time=last*n/120.;applyBakedMotionFrame();drawFrame(dc);glFinish();
                    times.push_back(ms(start,Clock::now()));check(!g_error,g_status);
                    if(!sameWorlds(prior,g_instanceWorld,1e-7)){++changed;held=0;}else maxHold=std::max(maxHold,++held);
                    prior=g_instanceWorld;
                }
                result.set("pose_changes_in_120_samples",V::makeNum(static_cast<double>(changed)));
                result.set("longest_held_samples",V::makeNum(static_cast<double>(maxHold)));
                result.set("frame",stats(times));
                if(flag("record")){
                    // "views" records the same motion from several cameras; without it the profile camera is used.
                    const double recordFps=std::clamp(number(spec,"record_fps",60.),1.,60.);
                    const double recordSeconds=std::clamp(number(spec,"record_seconds",5.),0.,60.);
                    const int count=static_cast<int>(std::ceil(std::min(recordSeconds,g_bakedMotions.frames.duration)*recordFps-1e-6));
                    std::vector<V> views;if(const auto* list=spec.find("views"))views=list->arr;
                    const bool several=!views.empty();if(!several)views.push_back(V::makeObj());
                    for(size_t v=0;v<views.size();++v){
                    auto directory=std::filesystem::u8path(output+".frames")/std::to_string(playback.arr.size());
                    if(several)directory/="view-"+std::to_string(v+1);
                    std::filesystem::create_directories(directory);
                    g_bakedMotions.open=false;layout();
                    yaw=tYaw=number(views[v],"yaw",yaw);pitch=tPitch=number(views[v],"pitch",pitch);cameraRoll=number(views[v],"roll",cameraRoll);
                    frameScene();
                    if(const auto* aim=views[v].find("target");aim&&aim->arr.size()==3)tTarget={aim->arr[0].asNum(),aim->arr[1].asNum(),aim->arr[2].asNum()};
                    tDist=number(views[v],"distance",tDist);target=tTarget;dist=tDist;
                    for(int i=0;i<count;++i){
                        g_bakedMotions.time=double(i)/recordFps;applyBakedMotionFrame();drawFrame(dc);glFinish();
                        Image shot;shot.w=viewW;shot.h=viewH;
                        std::vector<u8> pixels(static_cast<size_t>(viewW)*viewH*3);shot.px.resize(pixels.size());
                        glReadBuffer(GL_BACK);glPixelStorei(GL_PACK_ALIGNMENT,1);
                        glReadPixels(viewX,winH-viewY-viewH,viewW,viewH,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
                        for(int y=0;y<viewH;++y)std::copy_n(pixels.data()+static_cast<size_t>(viewH-1-y)*viewW*3,viewW*3,shot.px.data()+static_cast<size_t>(y)*viewW*3);
                        char name[24];std::snprintf(name,sizeof name,"frame-%04d.png",i);
                        const auto file=(directory/name).u8string();check(writePNG(std::string(file.begin(),file.end()).c_str(),shot),"Cannot write motion frame");
                    }
                    }
                    result.set("recorded_frames",V::makeNum(count));result.set("recorded_fps",V::makeNum(recordFps));
                    result.set("recorded_views",V::makeNum(static_cast<double>(views.size())));
                }
                stopBakedMotion();g_bakedMotions.open=false;layout();
                check(g_session.revision==rev&&sameWorlds(original,g_instanceWorld,2e-5),"Playback did not restore original pose");
                result.set("passed",V::makeBool(true));
            }catch(const std::exception& e){valid=false;result.set("passed",V::makeBool(false));result.set("error",V::makeStr(e.what()));stopBakedMotion();g_error=false;}
            persist();
        }
        const bool sameInput=inputDigest()==originalDigest;
        report.set("source_preserved",V::makeBool(sameInput));valid=valid&&sameInput;
        report.set("complete",V::makeBool(true));persist();return valid?0:972;
    }catch(const std::exception& e){valid=false;report.set("error",V::makeStr(e.what()));persist();return 972;}
}
