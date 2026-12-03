// Real Studio playback, including a moving carrier whose geometry is hidden.
// Keep all GL names in the owning context and inspect deletion before reopening.
{
    using IsName=GLboolean(APIENTRY*)(GLuint);
    const auto isBuffer=reinterpret_cast<IsName>(wglGetProcAddress("glIsBuffer"));
    const auto isVao=reinterpret_cast<IsName>(wglGetProcAddress("glIsVertexArray"));
    check(isBuffer&&isVao,"GL buffer/VAO lifetime queries unavailable");
    auto docTool=[&](const char* name,V args=V::makeObj()){
        args.set("expected_revision",V::makeNum(static_cast<double>(g_session.revision)));
        runTool(name,args);check(!g_error,g_status);
    };
    stopBakedMotion();docTool("doc_new");
    apply(R"({"commands":[
        {"op":"feature.add","type":"box","name":"Fixed rail","p":{"dx":8,"dy":8,"dz":9}},
        {"op":"feature.add","type":"box","name":"Hidden slider","p":{"dx":8,"dy":8,"dz":9}},
        {"op":"assembly.add","name":"Rail","feature":1,"fixed":true},
        {"op":"assembly.add","name":"Slider","feature":2,"visible":false},
        {"op":"mate.add","type":"prismatic","a":"Rail","b":"Slider","reference_a":"Z","reference_b":"Z"},
        {"op":"feature.add","type":"cable_route","name":"Moving harness","inputs":[1,2],"native":{"route_mode":"spline","start":{"node":1},"end":{"node":2,"offset":[90,0,15]},"waypoints":[[30,8,6],[60,-5,12]],"radius":0.5,"bend_radius":3}},
        {"op":"assembly.add","name":"Harness","feature":3,"fixed":true},
        {"op":"feature.add","type":"cable_route","name":"Stationary harness","inputs":[1],"native":{"route_mode":"spline","start":{"node":1,"offset":[0,15,0]},"end":[30,15,0],"radius":0.5,"bend_radius":3}},
        {"op":"assembly.add","name":"Stationary","feature":4,"fixed":true},
        {"op":"motion.graph.set","name":"Travel","graph":{"channels":[{"name":"slider","mate":1,"from":0,"curve":{"type":"linear","duration":1,"to":6}}]}},
        {"op":"motion.bake","name":"Travel","fps":2},
        {"op":"motion.graph.set","name":"Step","graph":{"allow_jumps":true,"channels":[{"name":"slider","mate":1,"from":0,"curve":{"type":"sequence","items":[{"type":"hold","duration":0.8},{"type":"linear","duration":0.2,"from":10,"to":12}]}}]}},
        {"op":"motion.bake","name":"Step","fps":2}
    ]})");
    const auto folder=std::filesystem::u8path(shotPath+".cable-lifecycle")/std::to_string(GetCurrentProcessId());
    std::filesystem::create_directories(folder);
    const auto name=(folder/"moving-cable.ark").u8string();V file=V::makeObj();
    file.set("path",V::makeStr(std::string(name.begin(),name.end())));docTool("doc_save",file);
    auto part=[&](u64 id){
        const auto it=std::find(g_bodyIds.begin(),g_bodyIds.end(),id);
        check(it!=g_bodyIds.end(),"Lifecycle fixture lost a displayed feature");
        return g_instancePart[static_cast<size_t>(it-g_bodyIds.begin())];
    };
    auto play=[&](const char* selected){
        stopBakedMotion();g_bakedMotions.open=true;g_bakedMotions.selected=selected;
        g_bakedMotions.revision=~u64{};refreshBakedMotions();layout();
        check(bakedMotionsAction(45001)&&g_bakedMotions.playing&&motion_cables_view_054b::state.streaming,"Supported spline did not start continuous playback");
    };
    check(std::find(g_instanceIds.begin(),g_instanceIds.end(),2)==g_instanceIds.end(),"Hidden carrier unexpectedly owns a display slot");
    auto sample=[&](double time){g_bakedMotions.time=time;applyBakedMotionFrame();glFinish();check(!g_error,g_status);};
    auto lifetime=[&](bool replace){
        const auto p=part(3),staticPart=part(4);
        const auto baseline=g_cpuMeshes[p].pos,restNormals=g_cpuMeshes[p].nrm,staticMesh=g_cpuMeshes[staticPart].pos;
        const auto original=g_meshes[p],stationary=g_meshes[staticPart];
        const auto edge=g_edgeLines[p];const auto oldRevision=g_session.revision,oldEpoch=g_objectDocumentEpoch;
        const auto oldPick=g_partPicks[p].faceNames;
        std::vector<AssemblyPlacement> pose;std::string reason;
        check(resolveAssembly(g_doc,pose,reason),reason);
        const auto bind=bindMotionCableDeformation(g_doc,3,g_cpuMeshes[p],pose,reason);check(bool(bind),reason);
        const auto topologyBefore=live_cable_view088::topologyUploads;
        const auto retainedMeshBytes=g_displayMeshResidentBytes078;
        play("Travel");sample(0);
        check(g_meshes[p].vbo==original.vbo&&live_cable_view088::topologyUploads==topologyBefore,
              "Zero cable displacement allocated or replaced native buffers");
        auto expectHidden=[&](double time){
            sample(time);
            auto& frames=g_bakedMotions.frames;
            size_t slot=0;
            while(slot<frames.nodes.size()&&(frames.nodes[slot]!=2||frames.copies[slot]!=0))++slot;
            check(slot<frames.nodes.size(),"Hidden carrier missing from the recorded pose");
            const auto key=std::min(static_cast<size_t>(time*frames.fps),frames.frameCount-1);
            const auto next=std::min(key+1,frames.frameCount-1);const double fraction=time*frames.fps-key;
            const auto& a=frames.poses[key*frames.nodes.size()+slot],&b=frames.poses[next*frames.nodes.size()+slot];
            Mat4 expected=a;for(int k=12;k<15;++k)expected.m[k]+=fraction*(b.m[k]-a.m[k]);
            for(auto& row:pose)if(row.node==2&&row.copy==0)row.world=expected;
            Mesh reference;check(sampleMotionCableDeformation(*bind,pose,reference),"Failed to sample reference cable");
            check(reference.pos!=baseline&&g_cpuMeshes[p].pos.size()==reference.pos.size(),"Hidden carrier test produced no cable motion");
            for(size_t i=0;i<reference.pos.size();++i)
                check(std::abs(reference.pos[i]-g_cpuMeshes[p].pos[i])<3e-5,"Cable did not follow its hidden carrier's baked position");
        };
        expectHidden(.25);
        const auto dynamic=g_meshes[p];
        check(dynamic.vbo!=original.vbo&&dynamic.ibo!=original.ibo&&isBuffer(dynamic.vbo)&&isBuffer(dynamic.ibo)&&
              isVao(dynamic.vao)&&isBuffer(original.vbo)&&isBuffer(original.ibo),"Transient cable does not exclusively own its GL names");
        using BufferParameter=void(APIENTRY*)(GLenum,GLenum,GLint*);
        const auto bufferParameter=reinterpret_cast<BufferParameter>(wglGetProcAddress("glGetBufferParameteriv"));
        check(bufferParameter!=nullptr,"Missing GL buffer accounting query");
        constexpr GLenum copyRead=0x8F36,bufferSize=0x8764;
        GLint previous=0,vboSize=0,iboSize=0;glGetIntegerv(copyRead,&previous);
        glBindBuffer(copyRead,dynamic.vbo);bufferParameter(copyRead,bufferSize,&vboSize);
        glBindBuffer(copyRead,dynamic.ibo);bufferParameter(copyRead,bufferSize,&iboSize);
        glBindBuffer(copyRead,static_cast<GLuint>(previous));
        check(vboSize==static_cast<GLint>(baseline.size()*sizeof(float)*2)&&
              iboSize==static_cast<GLint>(g_cpuMeshes[p].idx.size()*sizeof(u32)),"Cable buffer byte count mismatch");
        std::fprintf(stderr,"Cable GL stream: %d vertex bytes + %d index bytes; immutable-cache change %lld bytes\n",
                     vboSize,iboSize,static_cast<long long>(g_displayMeshResidentBytes078)-static_cast<long long>(retainedMeshBytes));
        expectHidden(.5);
        check(g_meshes[p].vbo==dynamic.vbo&&g_meshes[p].ibo==dynamic.ibo&&live_cable_view088::topologyUploads==topologyBefore+1,
              "Playback replaced cable indices within one gesture");
        check(g_meshes[staticPart].vbo==stationary.vbo&&g_cpuMeshes[staticPart].pos==staticMesh,"Playback touched a stationary cable");
        if(replace){
            docTool("doc_new");
            check(g_objectDocumentEpoch!=oldEpoch&&g_meshes.empty(),"Replacing a playing document retained the old scene");
        }else{
            bakedMotionsAction(45002);
            check(!g_bakedMotions.active&&!g_bakedMotions.playing&&g_session.revision==oldRevision,"Stop changed authoring or left playback active");
            check(g_meshes[p].vbo==original.vbo&&g_meshes[p].ibo==original.ibo&&g_meshes[p].vao==original.vao&&
                  g_edgeLines[p].vbo==edge.vbo&&g_partPicks[p].faceNames==oldPick&&
                  g_cpuMeshes[p].pos==baseline&&g_cpuMeshes[p].nrm==restNormals,"Stop failed to restore the native cable, picks or original buffers");
        }
        check(live_cable_view088::streams.empty()&&!isBuffer(dynamic.vbo)&&!isBuffer(dynamic.ibo)&&!isVao(dynamic.vao),
              "Finished/replaced playback retained a transient GL name");
    };
    lifetime(false);lifetime(true);
    pollMotionCables054B();advanceBakedMotion(.1);
    check(g_meshes.empty()&&!g_bakedMotions.playing,"Previous cable pose republished into an empty document");
    docTool("doc_load",file);lifetime(false);
    const auto p=part(3);const auto held=g_cpuMeshes[p].pos;
    play("Step");sample(.65);
    check(g_cpuMeshes[p].pos==held,"Playback anticipated a declared C0 position jump during the preceding hold");
    sample(1.0);check(g_cpuMeshes[p].pos!=held,"The declared C0 position jump never reached its target");
    bakedMotionsAction(45002);
    check(glGetError()==GL_NO_ERROR,"Cable playback lifecycle left a GL error");
    std::fprintf(stderr,"Continuous cable lifecycle passed: hidden carrier, static cable, zero displacement, fractional/frame-key placement, GL name reuse/deletion, stop/replay, document replacement, reload and explicit jump\n");
}
