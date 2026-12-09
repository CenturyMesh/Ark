// Explicit local diagnostic. Never saves or publishes the loaded document.
static int profileViewport064(HDC dc,const std::string& configPath,const std::string& output){
    using V=arkjson::Value;using Clock=std::chrono::steady_clock;
    V report=V::makeObj();
    try{
        std::ifstream file(configPath);std::string json((std::istreambuf_iterator<char>(file)),{});V config;
        if(!arkjson::parse(json,config))throw std::runtime_error("Invalid viewport profile configuration");
        auto number=[&](const char* key,double fallback){auto* v=config.find(key);return v?v->asNum():fallback;};
        yaw=tYaw=number("yaw",yaw);pitch=tPitch=number("pitch",pitch);cameraRoll=number("roll",0);dist=tDist=number("distance",dist);
        if(auto* p=config.find("target");p&&p->arr.size()==3)target=tTarget={p->arr[0].asNum(),p->arr[1].asNum(),p->arr[2].asNum()};
        g_cameraOrtho=number("ortho",0)!=0;g_assistantDockOpen=false;g_toolsOpen=false;g_showSketches=false;g_showDatumPlanes=false;g_grid=false;g_lightBackground=true;g_pathTracing=false;g_occlusionMode=3;g_antialiasing=2;g_contactShadowStrength=.4f;g_swap=false;layout();
        if(number("fit",0)!=0){frameScene();target=tTarget;dist=tDist;}
        report.set("camera_distance",V::makeNum(dist));V centre=V::makeArr();
        for(double coordinate:{target.x,target.y,target.z})centre.arr.push_back(V::makeNum(coordinate));
        report.set("camera_target_mm",std::move(centre));
        report.set("scene_occurrences",V::makeNum(static_cast<double>(g_bodyIds.size())));
        g_keyShadowDepthOnly088=number("depth_only_shadow",1)!=0;
        g_occlusionMode=(int)number("ao",3);g_contactShadowStrength=(float)number("shadow",.4);
        // 090B: "retain_geometry_passes":0 redraws the depth passes of a stationary frame, for before/after rows.
        g_retainGeometryPasses090B=number("retain_geometry_passes",1)!=0;report.set("retain_geometry_passes",V::makeBool(g_retainGeometryPasses090B));
        g_flushScenePasses090B=(int)number("flush_scene_passes",2);report.set("flush_scene_passes",V::makeNum(g_flushScenePasses090B));
        const auto source=documentToJson(g_doc);const auto revision=g_session.revision;const auto worlds=g_instanceWorld;
        report.set("gpu",V::makeStr((const char*)glGetString(GL_RENDERER)));report.set("width",V::makeNum(winW));report.set("height",V::makeNum(winH));
        auto stats=[](std::vector<double> values){std::sort(values.begin(),values.end());V r=V::makeObj();r.set("median_ms",V::makeNum(values[values.size()/2]));r.set("p95_ms",V::makeNum(values[(values.size()*95)/100]));return r;};
        V rows=V::makeArr();
        for(int mode=0;mode<3;++mode){
            g_componentMove={};g_instanceWorld=worlds;rebuildDisplayBounds();
            if(mode==2){const u64 driver=(u64)number("driver",0);auto it=std::find(g_instanceIds.begin(),g_instanceIds.end(),driver);if(it==g_instanceIds.end())continue;prepareComponentMove((int)(it-g_instanceIds.begin()),false);g_componentMove.active=true;g_componentMove.dragging=true;g_componentMove.x=0;g_componentMove.y=0;g_componentMove.radial={};}
            std::vector<double> input,frames,prep,scene,ui;const auto passesReused=g_geometryPassesReused090B,passesDrawn=g_geometryPassesDrawn090B;
            for(int frame=0;frame<44;++frame){auto a=Clock::now();
                if(mode==1)yaw=tYaw=number("yaw",0)+frame*.006;
                if(mode==2)SendMessage(g_window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(frame*3,0));
                auto b=Clock::now();drawFrame(dc);glFinish();auto c=Clock::now();
                if(g_error)throw std::runtime_error(g_status);
                if(frame>=4){input.push_back(std::chrono::duration<double,std::milli>(b-a).count());frames.push_back(std::chrono::duration<double,std::milli>(c-b).count());prep.push_back(g_frameProfile064[0]);scene.push_back(g_frameProfile064[1]);ui.push_back(g_frameProfile064[2]);}
            }
            V row=V::makeObj();row.set("mode",V::makeStr(mode==0?"stationary":mode==1?"orbit":"joint_drag_45deg"));row.set("input",stats(input));row.set("completed_frame",stats(frames));row.set("cpu_prepare",stats(prep));row.set("cpu_scene",stats(scene));row.set("cpu_ui",stats(ui));
            row.set("depth_passes_kept",V::makeNum(static_cast<double>(g_geometryPassesReused090B-passesReused)));row.set("depth_passes_drawn",V::makeNum(static_cast<double>(g_geometryPassesDrawn090B-passesDrawn)));rows.arr.push_back(row);
            yaw=tYaw=number("yaw",0);
        }
        g_componentMove={};g_instanceWorld=worlds;rebuildDisplayBounds();drawFrame(dc);glFinish();
        Image image;image.w=winW;image.h=winH;image.px.resize((size_t)winW*winH*3);std::vector<u8> raw(image.px.size());glPixelStorei(GL_PACK_ALIGNMENT,1);glReadBuffer(GL_BACK);glReadPixels(0,0,winW,winH,GL_RGB,GL_UNSIGNED_BYTE,raw.data());for(int y=0;y<winH;++y)std::memcpy(image.px.data()+(size_t)y*winW*3,raw.data()+(size_t)(winH-1-y)*winW*3,(size_t)winW*3);
        if(!writePNG(output.c_str(),image))throw std::runtime_error("Profile capture failed");
        report.set("rows",rows);
        if(number("selection",0)!=0){
            struct Target { int x,y,body; };
            std::vector<Target> targets;
            g_pickKind=0;g_picked.clear();
            auto click=[&](const Target& at){
                SendMessage(g_window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(at.x,at.y));
                SendMessage(g_window,WM_LBUTTONUP,0,MAKELPARAM(at.x,at.y));
                drawFrame(dc);glFinish();
            };
            auto tryPixel=[&](int x,int y){
                if(x<viewX+12||y<viewY+12||x>=viewX+viewW-12||y>=viewY+viewH-12||overViewCube(x,y))return;
                Target at{x,y,pickBody(x,y)};
                if(at.body<0||std::any_of(targets.begin(),targets.end(),[&](const Target& t){return t.body==at.body;}))return;
                click(at);
                if(selBody==at.body)targets.push_back(at);
            };
            for(size_t i=0;i<g_bodyIds.size()&&targets.size()<2;++i){
                float x=0,y=0;
                const auto centre=g_instanceWorld[i].transformPoint(g_reports[g_instancePart[i]].bounds.center());
                if(displayInstance(i)&&projectScreen(centre,x,y))tryPixel(static_cast<int>(x),static_cast<int>(y));
            }
            // A wheel or a frame can have empty space at its projected centre.
            const int step=std::max(6,viewH/100);
            for(int y=viewY+12;y<viewY+viewH-12&&targets.size()<2;y+=step)
                for(int x=viewX+12;x<viewX+viewW-12&&targets.size()<2;x+=step)tryPixel(x,y);
            if(targets.size()!=2)throw std::runtime_error("Selection profile requires two visible selectable occurrences");
            auto crop=[&](const Target& at){
                std::array<u8,11*11*3> rgb{};
                glReadBuffer(GL_BACK);glPixelStorei(GL_PACK_ALIGNMENT,1);
                glReadPixels(at.x-5,winH-at.y-6,11,11,GL_RGB,GL_UNSIGNED_BYTE,rgb.data());
                return rgb;
            };
            std::vector<double> times;
            for(int i=0;i<44;++i){
                const auto& at=targets[static_cast<size_t>(i)%2];
                const auto before=crop(at);
                const auto start=Clock::now();
                click(at);
                const auto after=crop(at);
                const auto end=Clock::now();
                if(selBody!=at.body||before==after)throw std::runtime_error("Selection did not change the intended occurrence pixels");
                if(i>=4)times.push_back(std::chrono::duration<double,std::milli>(end-start).count());
            }
            report.set("selection_to_gl_pixels",stats(times));
            report.set("selection_samples",V::makeNum(static_cast<double>(times.size())));
        }
        if(source!=documentToJson(g_doc)||revision!=g_session.revision)throw std::runtime_error("Profile modified authored source");
        report.set("source_unchanged",V::makeBool(true));report.set("passed",V::makeBool(glGetError()==GL_NO_ERROR));report.set("scope",V::makeStr("40 warmed frames per mode, full UI, actual WM_MOUSEMOVE for joint drag, completed CPU+GPU using diagnostic glFinish; excludes display/compositor latency."));
    }catch(const std::exception& e){report.set("passed",V::makeBool(false));report.set("error",V::makeStr(e.what()));}
    std::ofstream file(output+".profile.json");file<<report.dump()<<'\n';return report.find("passed")->b?0:964;
}
