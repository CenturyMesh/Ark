static arkjson::Value shadowDepthParity088(){
    using V=arkjson::Value;using Clock=std::chrono::steady_clock;
    if(!g_shadowDepth088.id)throw std::runtime_error("Dedicated shadow program did not link");
    const auto oldUse=g_keyShadowDepthOnly088;const auto oldStrength=g_contactShadowStrength;
    struct Restore{bool use;float strength;~Restore(){g_keyShadowDepthOnly088=use;g_contactShadowStrength=strength;}} restore{oldUse,oldStrength};
    g_contactShadowStrength=.5f;
    SurfaceFrame frame(camEye());updateScreenDetail088(frame,camEye());
    auto draw=[&](bool depthOnly){g_keyShadowDepthOnly088=depthOnly;renderKeyShadow064(frame);glFinish();};
    auto pixels=[&]{
        if(!g_keyShadowReady064)throw std::runtime_error("Shadow framebuffer unavailable");
        GLint prior=0;glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&prior);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,g_keyShadowFbo064);
        std::vector<float> depths(static_cast<size_t>(kKeyShadowSize064)*kKeyShadowSize064);
        glReadPixels(0,0,kKeyShadowSize064,kKeyShadowSize064,GL_DEPTH_COMPONENT,GL_FLOAT,depths.data());
        glBindFramebuffer(GL_READ_FRAMEBUFFER,static_cast<GLuint>(prior));
        return depths;
    };
    draw(false);const auto reference=pixels();
    draw(true);const auto dedicated=pixels();
    size_t written=0,different=0;double maxError=0;
    for(size_t i=0;i<reference.size();++i){
        written+=(reference[i]<1.f);
        if(reference[i]!=dedicated[i]){++different;maxError=std::max(maxError,std::abs(static_cast<double>(reference[i])-dedicated[i]));}
    }
    if(!written||different)throw std::runtime_error("Shadow depth mismatch: coverage "+std::to_string(written)+", changed "+
        std::to_string(different)+", largest depth difference "+std::to_string(maxError));
    std::vector<double> base,fast;
    for(int sample=0;sample<12;++sample){
        for(int alternate=0;alternate<2;++alternate){
            const bool depthOnly=(sample+alternate)%2==0;
            const auto start=Clock::now();draw(depthOnly);
            (depthOnly?fast:base).push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
        }
    }
    std::sort(base.begin(),base.end());std::sort(fast.begin(),fast.end());
    V result=V::makeObj();result.set("matching_depth_samples",V::makeNum(static_cast<double>(reference.size())));
    result.set("covered_depth_samples",V::makeNum(static_cast<double>(written)));
    result.set("normal_program_median_ms",V::makeNum((base[5]+base[6])*.5));
    result.set("depth_program_median_ms",V::makeNum((fast[5]+fast[6])*.5));
    return result;
}

static int spatialPickingTest088(const std::string& shotPath){
    using V=arkjson::Value;
    using Clock=std::chrono::steady_clock;
    namespace fs=std::filesystem;
    auto require=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
    auto equal=[](const SurfaceHit& a,const SurfaceHit& b){
        return a.hit==b.hit && a.body==b.body && a.triangle==b.triangle && a.distance==b.distance &&
               a.local.x==b.local.x && a.local.y==b.local.y && a.local.z==b.local.z;
    };
    try{
        fs::create_directories(fs::u8path(shotPath).parent_path());
        g_session.suppressIterationHistory(true);
        V results=V::makeArr();
        for(size_t count:{5000u,10000u}){
            Document model;
            Feature block;block.type=FeatureType::Box;block.name="Indexed fixing";block.p={{"dx","1"},{"dy","1"},{"dz","1"}};
            const auto body=model.addFeature(block);
            block.name="Independent deforming part";const auto movingPart=model.addFeature(block);
            for(size_t row=0;row<count/25;++row){
                AssemblyNode line;line.id=model.nextAssemblyId_++;line.feature=row+1==count/25?movingPart:body;
                line.name="Row section "+std::to_string(row+1);
                line.p={{"tx",std::to_string((row%4)*100)},{"ty",std::to_string((row/4)*4)}};
                line.pattern.active=true;line.pattern.type="linear";line.pattern.count="25";line.pattern.dx="4";
                model.assembly.push_back(std::move(line));
            }
            model.recompute();g_doc=std::move(model);rebuildScene();
            if(g_bodyIds.size()!=count)throw std::runtime_error("Pattern occurrence count "+std::to_string(g_bodyIds.size())+" differs from "+std::to_string(count)+": "+g_status);
            const auto original=documentToJson(g_doc);
            auto rayAt=[&](size_t i){
                const Vec3 point=g_instanceWorld[i].transformPoint({.31,.57,.5});
                return Ray{point+Vec3{0,0,10},{0,0,-1}};
            };
            auto testRay=[&](const Ray& ray){
                std::vector<SurfaceHit> slow,fast;
                const auto expected=pickSceneRay088(ray.o,ray.d,&slow,nullptr);
                const auto* candidates=occurrenceCandidates(ray);
                require(candidates!=nullptr,"Index not used on large assembly");
                const auto actual=pickSceneRay088(ray.o,ray.d,&fast,candidates);
                require(equal(expected,actual)&&slow.size()==fast.size(),"First or through-pick changed");
                for(size_t i=0;i<slow.size();++i)require(equal(slow[i],fast[i]),"Through-pick order or triangle changed");
                return actual;
            };
            const auto buildStart=Clock::now();
            occurrenceCandidates(rayAt(0));
            const double buildMs=std::chrono::duration<double,std::milli>(Clock::now()-buildStart).count();
            std::vector<double> linearMs,indexMs;
            size_t maxCandidates=0;
            for(size_t probe=0;probe<80;++probe){
                const auto index=(probe*2939+11)%count;
                auto ray=rayAt(index);
                if(probe%7==0)ray.o.x+=1.75;
                SurfaceHit slow,fast;
                auto measure=[&](bool accelerated){
                    auto start=Clock::now();
                    const auto* candidates=accelerated?occurrenceCandidates(ray):nullptr;
                    const auto hit=pickSceneRay088(ray.o,ray.d,nullptr,candidates);
                    const auto time=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
                    if(accelerated){fast=hit;indexMs.push_back(time);maxCandidates=std::max(maxCandidates,candidates->size());}
                    else{slow=hit;linearMs.push_back(time);}
                };
                measure(probe%2==0);measure(probe%2!=0);
                require(equal(slow,fast),"Indexed ray changed nearest body or reference triangle");
                if(probe%7)require(fast.body==static_cast<int>(index),"Planned ray missed its specific occurrence");
            }
            require(maxCandidates<count/16,"Spatial broad phase did not reject distant instances");
            const auto shadow=shadowDepthParity088();
            // The real joint preview streams cable buffers while its selected
            // arm stays rigid. A different part's upload cannot change this halo.
            selBody=37;
            SurfaceFrame glowFrame(camEye());
            const auto originalHalo=cachedSelectedBodyBoundary(selBody,glowFrame);
            const auto topologies=g_bodyGlowTopologyBuilds,boundaries=g_bodyGlowBoundaryBuilds;
            const auto cablePart=g_instancePart.back();require(cablePart!=g_instancePart[selBody],"Missing independent cable fixture");
            auto& cable=g_cpuMeshes[cablePart];
            for(size_t v=2;v<cable.pos.size();v+=3)cable.pos[v]+=.2f;
            require(uploadMesh(g_meshes[cablePart],cable),"Could not stream independent display mesh");
            g_reports[cablePart]=analyzeMesh(cable);g_bvhs[cablePart]=MeshBVH(cable);rebuildDisplayBounds();
            require(cachedSelectedBodyBoundary(selBody,glowFrame)==originalHalo && g_bodyGlowTopologyBuilds==topologies &&
                    g_bodyGlowBoundaryBuilds==boundaries,"Unrelated moving cable rebuilt the selected arm silhouette");
            const auto originalPose=g_instanceWorld[selBody];g_instanceWorld[selBody]=Mat4::translation({3,5,7})*originalPose;
            const auto movedHalo=cachedSelectedBodyBoundary(selBody,glowFrame);
            require(movedHalo!=originalHalo && g_bodyGlowTopologyBuilds==topologies && g_bodyGlowBoundaryBuilds==boundaries+1,
                    "Rigid arm motion failed to reuse adjacency and refresh its projected boundary");
            g_instanceWorld[selBody]=originalPose;rebuildDisplayBounds();occurrenceCandidates(rayAt(0));
            // Move a second occurrence onto the first. Ties must retain the
            // original order, and visibility is applied at the time of the hit.
            g_instanceWorld[38]=g_instanceWorld[37];rebuildDisplayBounds();
            const auto poseStart=Clock::now();occurrenceCandidates(rayAt(37));
            const double refitMs=std::chrono::duration<double,std::milli>(Clock::now()-poseStart).count();
            require(testRay(rayAt(37)).body==37,"Overlapping occurrences changed tie order");
            require(g_pickChanged088==1,"Rigid pose update recomputed stationary occurrence bounds");
            g_hiddenBodies[37]=true;
            require(testRay(rayAt(38)).body==38,"Hidden occurrence intercepted a pick");
            g_hiddenBodies[37]=false;
            g_instanceWorld[38]=Mat4::translation({-40.,-16.,7.})*Mat4::rotZ(.43);
            rebuildDisplayBounds();
            require(testRay(rayAt(38)).body==38,"Moved and rotated occurrence kept its old bounds");
            g_instanceWorld[38]=Mat4::scale(0,1,1);rebuildDisplayBounds();
            testRay(rayAt(0)); // singular transforms take the legacy narrow path
            // Cable playback can replace the display mesh without a rigid pose
            // change. Refit must observe local bounds as well as world matrices.
            const auto part=g_instancePart[50];
            for(size_t v=0;v<g_cpuMeshes[part].pos.size();v+=3)g_cpuMeshes[part].pos[v]+=3.f;
            g_reports[part]=analyzeMesh(g_cpuMeshes[part]);g_bvhs[part]=MeshBVH(g_cpuMeshes[part]);
            rebuildDisplayBounds();
            auto deformed=rayAt(50);deformed.o.x+=3.;
            require(testRay(deformed).body==50,"Changed local cable bounds missed their new geometry");
            require(documentToJson(g_doc)==original,"A display-only pick or pose test edited authoring");
            auto stats=[](std::vector<double> v){
                std::sort(v.begin(),v.end());V out=V::makeObj();out.set("median_ms",V::makeNum(v[v.size()/2]));
                out.set("p95_ms",V::makeNum(v[static_cast<size_t>(std::ceil(.95*v.size()))-1]));return out;
            };
            V row=V::makeObj();row.set("occurrences",V::makeNum(static_cast<double>(count)));
            row.set("shadow_depth",shadow);
            row.set("rays",V::makeNum(80));row.set("initial_build_ms",V::makeNum(buildMs));
            row.set("single_pose_refit_ms",V::makeNum(refitMs));
            row.set("retained_index_and_pose_bytes",V::makeNum(static_cast<double>(g_occurrencePickIndex.storageBytes()+
                g_pickPoses088.capacity()*sizeof(PickPose088)+g_occurrencePickCandidates.capacity()*sizeof(size_t))));
            row.set("max_narrow_candidates",V::makeNum(static_cast<double>(maxCandidates)));
            row.set("sequential",stats(linearMs));row.set("indexed",stats(indexMs));results.arr.push_back(std::move(row));
        }
        g_doc=Document{};rebuildScene();
        std::ofstream out(fs::u8path(shotPath+".json"),std::ios::binary);out<<results.dump();out.close();
        require(bool(out),"Cannot write spatial pick measurements");
        return 0;
    }catch(const std::exception& e){std::fprintf(stderr,"Assembly spatial picking: %s\n",e.what());return 974;}
}

// Read the actual uploaded outer ring and compare its maximum sagitta against
// the declared circular cap. Both fixtures have a known independent reference.
static double renderedRingError088(const GPUMesh& mesh,bool native){
    using Size=void(APIENTRY*)(GLenum,GLenum,GLint*);
    using Read=void(APIENTRY*)(GLenum,GLsizeiptr,GLsizeiptr,void*);
    auto size=reinterpret_cast<Size>(studio_shader_cache::address("glGetBufferParameteriv"));
    auto read=reinterpret_cast<Read>(studio_shader_cache::address("glGetBufferSubData"));
    if(!size||!read)throw std::runtime_error("GPU ring readback unavailable");
    GLint saved=0,bytes=0;glGetIntegerv(0x8894,&saved);
    glBindBuffer(GL_ARRAY_BUFFER,mesh.vbo);size(GL_ARRAY_BUFFER,0x8764,&bytes);
    if(bytes<=0||bytes%sizeof(PackedDisplayVertex056)){glBindBuffer(GL_ARRAY_BUFFER,saved);throw std::runtime_error("Invalid detail buffer size");}
    std::vector<PackedDisplayVertex056> vertices(static_cast<size_t>(bytes)/sizeof(PackedDisplayVertex056));
    read(GL_ARRAY_BUFFER,0,bytes,vertices.data());glBindBuffer(GL_ARRAY_BUFFER,saved);
    const double radius=native?10.:10.5, height=native?10.:2.5;
    std::vector<double> angles;
    for(const auto& vertex:vertices){
        const auto* p=vertex.p;const double a=p[0], b=native?p[1]:p[2], along=native?p[2]:p[1];
        if(std::abs(along-height)<1e-5 && std::abs(std::hypot(a,b)-radius)<1e-5)angles.push_back(std::atan2(b,a));
    }
    if(angles.size()<8)throw std::runtime_error("Missing circular cap in displayed GPU buffer");
    std::sort(angles.begin(),angles.end());
    double largest=angles.front()+2*K_PI-angles.back();
    for(size_t i=1;i<angles.size();++i)largest=std::max(largest,angles[i]-angles[i-1]);
    return radius*(1-std::cos(largest*.5));
}

static int zoomDetailTest088(const std::string& shotPath){
    using V=arkjson::Value;
    namespace fs=std::filesystem;
    auto require=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
    try{
        fs::create_directories(fs::u8path(shotPath).parent_path());
        g_session.suppressIterationHistory(true);
        g_cameraOrtho=true;g_grid=false;g_showEdges=false;g_pickKind=0;g_picked.clear();
        g_swap=false;g_pathTracing=false;g_assistantDockOpen=false;g_toolsOpen=false;layout();
        V rows=V::makeArr();
        for(bool native:{false,true}){
            Document model;Feature feature;
            feature.name=native?"Exact native cylinder":"Analytic revolved boss";
            if(native){
                feature.type=FeatureType::NativeSolid;feature.nativeSpec=V::makeObj();feature.nativeSpec.set("op",V::makeStr("cylinder"));
                feature.p={{"radius","10"},{"height","10"}};
            }else{
                feature.type=FeatureType::Revolve;
                feature.p={{"shape","rect"},{"w","3"},{"d","5"},{"cx","9"},{"angle","360"}};
            }
            model.addFeature(feature);model.recompute();g_doc=std::move(model);rebuildScene();
            require(g_bodyIds.size()==1 && g_curvedParts088.size()==1,"Curved fixture lacks a valid detail producer");
            selBody=0;
            auto read=[]{
                drawViewportScene059(false);glFinish();
                Image image;image.w=viewW;image.h=viewH;
                std::vector<u8> pixels(static_cast<size_t>(viewW)*viewH*3);
                glReadBuffer(GL_BACK);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(viewX,winH-viewY-viewH,viewW,viewH,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
                image.px.resize(pixels.size());
                for(int y=0;y<viewH;++y)std::copy_n(pixels.data()+static_cast<size_t>(viewH-1-y)*viewW*3,viewW*3,image.px.data()+static_cast<size_t>(y)*viewW*3);
                return image;
            };
            frameScene();target=tTarget=g_reports[0].bounds.center();yaw=tYaw=.4;pitch=tPitch=.4;
            dist=tDist=3000;
            drawViewportScene059(false);require(g_screenParts088[0].wanted==1,"Distant parts requested refinement");
            const auto revision=g_session.revision;
            const auto authored=documentToJson(g_doc);
            const auto canonical=g_meshes[0].vao;const auto canonicalTris=g_cpuMeshes[0].triCount();
            dist=tDist=22.;
            g_componentMove.dragging=true;
            const auto normal=read();
            require(!g_screenParts088[0].gpu.vao,"A new level was published during a joint drag");
            g_componentMove.dragging=false;
            const auto pickSerial=g_displayMeshSerial;
            const auto released=std::chrono::steady_clock::now();
            std::vector<SurfaceHit> reference;
            for(int y=0;y<5;++y)for(int x=0;x<5;++x)
                reference.push_back(pickSurface(viewX+viewW*(x+1)/6,viewY+viewH*(y+1)/6));
            const auto stop=std::chrono::steady_clock::now()+std::chrono::seconds(25);
            do{
                drawViewportScene059(false);
                if(g_screenParts088[0].gpu.vao)break;
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
            }while(std::chrono::steady_clock::now()<stop && !g_screenParts088[0].failed);
            const auto& item=g_screenParts088[0];
            if(item.level<2 || item.gpu.count<=static_cast<int>(canonicalTris))
                throw std::runtime_error(std::string(native?"Native":"Analytic")+" near zoom failed at "+std::to_string(item.screenError)+" px, wanted level "+std::to_string(item.wanted)+": "+g_detailFailure088);
            require(g_displayMeshSerial==pickSerial,"Display refinement invalidated canonical picking caches");
            const double baseError=renderedRingError088(g_meshes[0],native),nearError=renderedRingError088(item.gpu,native);
            require(nearError<baseError*.6,"Finer display failed to reduce measured cap sagitta");
            const auto refined=read();
            require(g_selectedGlow088.detailSerial==item.detailSerial && g_selectedGlow088.topology.triangles.size()==static_cast<size_t>(item.gpu.count),
                    "The selection outline used a different representation than the visible surface");
            const double settleMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-released).count();
            size_t changed=0;for(size_t i=0;i<refined.px.size();i+=3)
                if(!std::equal(normal.px.begin()+i,normal.px.begin()+i+3,refined.px.begin()+i))++changed;
            require(changed>0,"Zoom representation did not change the rendered silhouette or surface");
            bool sawHit=false;
            for(int y=0;y<5;++y)for(int x=0;x<5;++x){
                const auto hit=pickSurface(viewX+viewW*(x+1)/6,viewY+viewH*(y+1)/6),before=reference[static_cast<size_t>(y*5+x)];
                sawHit|=hit.hit;
                require(hit.hit==before.hit&&hit.body==before.body&&hit.triangle==before.triangle&&hit.distance==before.distance,"Zoom changed canonical picking geometry");
            }
            require(sawHit && g_meshes[0].vao==canonical && g_cpuMeshes[0].triCount()==canonicalTris,"Canonical representation changed");
            const std::string name=native?"native":"revolve";
            require(writePNG((shotPath+"."+name+"-base.png").c_str(),normal)&&writePNG((shotPath+"."+name+"-detail.png").c_str(),refined),"Cannot save matched zoom crops");
            V row=V::makeObj();row.set("source",V::makeStr(name));row.set("level",V::makeNum(item.level));
            row.set("base_triangles",V::makeNum(static_cast<double>(canonicalTris)));row.set("detail_triangles",V::makeNum(item.gpu.count));
            row.set("shadow_depth",shadowDepthParity088());
            row.set("settle_to_refined_pixels_ms",V::makeNum(settleMs));
            row.set("base_cap_sagitta_mm",V::makeNum(baseError));row.set("detail_cap_sagitta_mm",V::makeNum(nearError));
            row.set("changed_pixels",V::makeNum(static_cast<double>(changed)));row.set("active_detail_bytes",V::makeNum(static_cast<double>(g_screenBytes088)));
            row.set("active_detail_cpu_bytes",V::makeNum(static_cast<double>(g_screenCpuBytes088)));
            rows.arr.push_back(std::move(row));
            g_pickKind=1;
            SurfaceFrame faceFrame(camEye());updateScreenDetail088(faceFrame,camEye());
            require(!faceFrame.parts[0].detail,"Face selection failed to request the canonical topology mesh");
            g_pickKind=0;
            const auto detailVao=item.gpu.vao;
            rebuildScene();
            require(!g_screenParts088.empty()&&g_screenParts088[0].gpu.vao==detailVao,"Unchanged source re-uploaded its refined geometry");
            dist=tDist=3000.;
            const auto farDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
            do{drawViewportScene059(false);if(g_screenParts088[0].wanted==1)break;std::this_thread::sleep_for(std::chrono::milliseconds(4));}
            while(std::chrono::steady_clock::now()<farDeadline);
            require(g_screenParts088[0].wanted==1,"Zooming out kept the high-detail level selected");
            require(g_session.revision==revision&&documentToJson(g_doc)==authored,"Zoom or picking changed document authority");
        }
        // Even a worker that completes before the next paint has no authority
        // to upload into a replacement document with colliding feature IDs.
        require(!g_screenJob088,"Unexpected outstanding detail");
        auto& current=g_screenParts088[0];
        const auto held=current.gpu.vao;const auto heldBytes=g_screenBytes088;
        current.wanted=current.level==2?4:2;
        queueScreenDetail088(0);
        const auto pressureDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
        while(g_screenJob088 && std::chrono::steady_clock::now()<pressureDeadline){
            applyReadyScreenDetail088(true,0);std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        require(!g_screenJob088 && current.failed==current.wanted && current.gpu.vao==held && g_screenBytes088==heldBytes,
                "Tight display budget replaced a valid buffer or retained unadmitted bytes");
        queueScreenDetail088(0);
        g_doc=Document{};rebuildScene();
        const auto drain=std::chrono::steady_clock::now()+std::chrono::seconds(15);
        while(g_screenJob088&&std::chrono::steady_clock::now()<drain){
            applyReadyScreenDetail088(false,0);std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        require(!g_screenJob088&&g_screenBytes088==0&&g_screenCpuBytes088==0&&g_screenParts088.empty(),"Document close kept a stale job or an active detail owner");
        std::ofstream out(fs::u8path(shotPath+".json"),std::ios::binary);out<<rows.dump();out.close();
        require(bool(out)&&glGetError()==GL_NO_ERROR,"Zoom receipt or OpenGL error");
        return 0;
    }catch(const std::exception& e){std::fprintf(stderr,"Zoom-dependent display detail: %s\n",e.what());return 975;}
}
