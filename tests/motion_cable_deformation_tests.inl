void cableSkin088A(){
    AgentSession session;
    commit(session,R"({"commands":[
        {"op":"feature.add","type":"box","name":"Root","p":{"dx":5,"dy":5,"dz":5}},
        {"op":"feature.add","type":"box","name":"Wrist","p":{"dx":5,"dy":5,"dz":5}},
        {"op":"assembly.add","name":"Root mount","feature":1,"fixed":true},
        {"op":"assembly.add","name":"Wrist mount","feature":2,"fixed":true,"p":{"tx":90}}
    ]})");
    V recipe=json(R"({"op":"feature.add","type":"cable_route","name":"Mixed support","inputs":[1,2],"native":{
        "route_mode":"spline","start":{"node":1,"reference":"origin","offset":[0,0,0]},
        "end":{"node":2,"reference":"origin","offset":[0,0,15]},
        "waypoints":[[30,8,6],{"node":2,"offset":[-30,-5,12]}],"radius":0.5,"bend_radius":3}})");
    commit(session,"{\"commands\":["+recipe.dump()+"]}");
    V native=*recipe.find("native"),waypoints=*native.find("waypoints");
    waypoints.arr[0]=json(R"({"node":1,"offset":[30,8,6]})");native.set("waypoints",waypoints);
    recipe.set("native",native);recipe.set("name",V::makeStr("All carried"));
    commit(session,"{\"commands\":["+recipe.dump()+"]}");
    auto& d=session.document;
    std::vector<AssemblyPlacement> pose;std::string reason;check(resolveAssembly(d,pose,reason),reason);
    auto source=[&](u64 id)->const Mesh&{
        const auto it=std::find_if(d.evalBodies.begin(),d.evalBodies.end(),[&](const Body& b){return b.id==id;});
        if(it==d.evalBodies.end()||!it->baked)throw std::runtime_error("Missing native cable mesh");return *it->baked;
    };
    const auto& mesh=source(3);
    const auto mixed=bindMotionCableDeformation(d,3,mesh,pose,reason);
    check(bool(mixed),"round spline with origin offsets and mixed waypoints binds: "+reason);
    const auto bound=bindMotionCableDeformation(d,4,source(4),pose,reason);check(bool(bound),reason);
    const auto authored=documentToJson(d);const auto revision=session.revision;
    Mesh output;
    check(sampleMotionCableDeformation(*mixed,pose,output)&&output.pos==mesh.pos&&output.nrm==mesh.nrm&&output.idx==mesh.idx,"Rest pose preserves native mesh bits");
    const auto* indices=output.idx.data();
    auto rigid=Mat4::translation({3,6,9})*Mat4::rotX(.74)*Mat4::rotY(-.21);
    auto carried=pose;for(auto& p:carried)if(p.node==1||p.node==2)p.world=rigid*p.world;
    check(sampleMotionCableDeformation(*bound,carried,output),"Common rigid motion rejected");
    auto vertex=[](const std::vector<float>& values,size_t v){return Vec3{values[3*v],values[3*v+1],values[3*v+2]};};
    for(size_t v=0;v<mesh.vertCount();++v){
        check(vertex(output.pos,v).approx(rigid.transformPoint(vertex(source(4).pos,v)),2e-5),"Rigid cable position mismatch");
        check(vertex(output.nrm,v).approx(rigid.transformDir(vertex(source(4).nrm,v)),3e-6),"Rigid cable normal mismatch");
    }
    auto moved=pose;for(auto& p:moved)if(p.node==2)p.world=rigid*p.world;
    check(sampleMotionCableDeformation(*mixed,moved,output)&&output.pos!=mesh.pos&&output.idx==mesh.idx,"Moving wrist deforms the same topology");
    const auto* cable=std::find_if(d.evalBodies.begin(),d.evalBodies.end(),[](const auto& b){return b.id==3;})->nativeData.find("electronics");
    auto triplet=[](const V& q){return Vec3{q.arr[0].num,q.arr[1].num,q.arr[2].num};};
    size_t ends[2]={0,0};
    for(int e=0;e<2;++e){
        const auto* frame=cable->find(e?"end_frame":"start_frame");const Vec3 c=triplet(*frame->find("origin_mm")),t=triplet(*frame->find("tangent"));
        for(size_t v=0;v<mesh.vertCount();++v){
            const auto p=vertex(mesh.pos,v),offset=p-c;
            if(std::abs(offset.dot(t))>2e-5||offset.len()>.5001)continue;
            ++ends[e];check(vertex(output.pos,v).approx(e?rigid.transformPoint(p):p,3e-5),"Terminal ring lost its carrier frame");
        }
    }
    check(ends[0]>=3&&ends[1]>=3&&indices==output.idx.data(),"Both native caps were checked and the index buffer was reused");
    {
        auto checkPose=pose;
        for(auto& row:checkPose)if(row.node==2)row.world=row.world*Mat4::rotY(.12)*Mat4::translation({0,2,0});
        Mesh draft;check(sampleMotionCableDeformation(*mixed,checkPose,draft),"Mild quality pose failed");
        const auto exactParts=previewMovedCables(d,checkPose,{2});
        const auto& exact=exactParts.at(3);
        const auto distances=benchmark::compareCableSurfaceSamples(draft,exact);
        check(distances.rmsMm<.05&&distances.maximumMm<.15,"Sampled display surface differs from the native sweep at the mild wrist pose");
        std::cout<<"Visible approximation to native pose: samples="<<distances.samples<<" rms_mm="<<distances.rmsMm<<" max_mm="<<distances.maximumMm<<" exact_triangles="<<exact.triCount()<<" diameter_mm=1 move_y_mm=2 local_rotY_rad=0.12\n";
    }
    auto stale=moved;stale.erase(std::remove_if(stale.begin(),stale.end(),[](const auto& p){return p.node==2;}),stale.end());
    const auto last=output.pos;check(!sampleMotionCableDeformation(*mixed,stale,output)&&last==output.pos,"Missing carrier partially changed the displayed mesh");
    stale=moved;stale.push_back(stale.front());check(!sampleMotionCableDeformation(*mixed,stale,output),"Ambiguous carrier accepted");
    stale=moved;for(auto& part:stale)if(part.node==2)part.world=Mat4::translation({12000,0,0});
    check(!sampleMotionCableDeformation(*mixed,stale,output)&&output.pos==last,"Cable outside its 10 m domain changed the preview");
    auto misplaced=pose;AssemblyPlacement placed;placed.node=50;placed.feature=3;placed.world=Mat4::translation({2,0,0});misplaced.push_back(placed);
    check(!bindMotionCableDeformation(d,3,mesh,misplaced,reason)&&!sampleMotionCableDeformation(*mixed,misplaced,output),"A separately transformed cable instance was skinned in the wrong space");
    auto* f=d.find(3);const auto original=f->nativeSpec;
    for(const auto& item:std::vector<std::pair<std::string,V>>{{"obstacles",json(R"([{"min":[0,0,0],"max":[1,1,1]}])")},{"profile",json(R"({"type":"ribbon"})")},{"start",json(R"({"node":1,"reference":"face.z_max"})")}}){
        f->nativeSpec.set(item.first,item.second);check(!bindMotionCableDeformation(d,3,mesh,pose,reason)&&!reason.empty(),"Unsupported route needs explicit native evaluation");
        f->nativeSpec=original;
    }
    const auto before=nativeKernelInfo().find("total_worker_requests")->num;const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<100;++i)check(sampleMotionCableDeformation(*mixed,i%2?moved:pose,output),"Repeated visual sampling failed");
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    const auto after=nativeKernelInfo().find("total_worker_requests")->num;check(after==before+1,"Visual sampling dispatched a native request");
    check(session.revision==revision&&documentToJson(d)==authored,"Display deformation modified cable authoring or history");
    std::cout<<"Cable sampled 100 poses, "<<mesh.vertCount()<<" vertices, "<<elapsed<<" ms total; native requests 0\n";
}
