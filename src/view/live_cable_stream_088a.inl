// Transient cable geometry is private to the displayed pose. The exact mesh,
// edges and immutable GPU handles stay owned until the interaction ends.
namespace live_cable_view088 {
struct Stream {
    size_t part;
    u64 feature;
    MotionCableDeformation bind;
    Mesh sampled,original;
    PartPick picks;
    GPUMesh gpu;
    GPULines edges;
    MeshReport originalReport,sampleReport;
    MeshBVH spare;
    bool active=false,changed=false,valid=false;size_t gpuBytes=0;
    Stream(size_t p,u64 id,MotionCableDeformation skin):part(p),feature(id),bind(std::move(skin)),spare(g_bvhs[p]){}
};
static std::vector<Stream> streams;
static std::vector<AssemblyPlacement> basePose;
static std::vector<int> recordedForPose;
static u64 revision=~u64{},epoch=~u64{};
static size_t vertexUpdates=0,topologyUploads=0;
static bool current(){return revision==g_session.revision&&epoch==g_objectDocumentEpoch&&!streams.empty();}

static MeshReport geometryReport(const Mesh& mesh,const MeshReport& native){
    MeshReport result=native;result.bounds={};result.area=result.signedVolume=0;
    for(size_t i=0;i<mesh.pos.size();i+=3)result.bounds.grow(Vec3{mesh.pos[i],mesh.pos[i+1],mesh.pos[i+2]});
    const Vec3 origin=result.bounds.center();
    auto vertex=[&](u32 i){const auto j=static_cast<size_t>(i)*3;return Vec3{mesh.pos[j],mesh.pos[j+1],mesh.pos[j+2]};};
    if(native.degenerateTriangles)return analyzeMesh(mesh);
    for(size_t i=0;i<mesh.idx.size();i+=3){
        const Vec3 a=vertex(mesh.idx[i]),b=vertex(mesh.idx[i+1]),c=vertex(mesh.idx[i+2]);
        const double twiceArea=(b-a).cross(c-a).len();
        if(twiceArea<=1e-16||!std::isfinite(twiceArea))return analyzeMesh(mesh);
        result.area+=twiceArea*.5;result.signedVolume+=(a-origin).dot((b-origin).cross(c-origin))/6.;
    }
    return result;
}
static void restore(){
    for(auto& s:streams)if(s.active){
        const size_t p=s.part;
        g_cableStreamBytes088-=s.gpuBytes;s.gpuBytes=0;
        deleteDisplayMesh056(g_meshes[p]);g_meshes[p]=std::move(s.gpu);
        g_cpuMeshes[p]=std::move(s.original);g_partPicks[p]=std::move(s.picks);
        g_edgeLines[p]=s.edges;g_reports[p]=s.originalReport;
        if(!g_bvhs[p].refit(g_cpuMeshes[p]))g_bvhs[p]=MeshBVH(g_cpuMeshes[p]);
        ++g_displayMeshSerial;
    }
    streams.clear();basePose.clear();recordedForPose.clear();revision=epoch=~u64{};
}
static bool prepare(const std::vector<AssemblyPlacement>& baseline,const std::vector<u64>& cableIds){
    restore();
    if(cableIds.empty())return false;
    // Generated chain pins follow the physical guide; keep native per-frame
    // sweeps for a cable attached to those followers.
    const auto followers=assemblyFollowers(g_doc);
    if(!followers.nodes.empty()){
        BakedMotionFrames carriers;carriers.nodes.assign(followers.nodes.begin(),followers.nodes.end());
        const auto guided=motionCableFeatures(g_doc,carriers);
        for(u64 id:cableIds)if(std::find(guided.begin(),guided.end(),id)!=guided.end())return false;
    }
    std::set<size_t> seen;
    for(const auto id:cableIds){
        for(size_t i=0;i<g_bodyIds.size();++i)if(g_bodyIds[i]==id&&seen.insert(g_instancePart[i]).second){
            const auto part=g_instancePart[i];
            if(part>=g_meshes.size()||!g_meshes[part].vao){restore();return false;}
            std::string reason;
            auto bound=bindMotionCableDeformation(g_doc,id,g_cpuMeshes[part],baseline,reason);
            if(!bound){restore();return false;}
            streams.emplace_back(part,id,std::move(*bound));
        }
    }
    if(streams.empty())return false;
    basePose=baseline;
    revision=g_session.revision;epoch=g_objectDocumentEpoch;
    return true;
}
static bool upload(Stream& s){
    const size_t part=s.part;
    auto& visible=g_meshes[part];
    if(!s.active){
        // Keep the original cache reference alive. A dynamic VBO must never
        // modify another occurrence's immutable, hash-addressed buffer.
        s.original=std::move(g_cpuMeshes[part]);s.picks=std::move(g_partPicks[part]);
        s.originalReport=g_reports[part];s.edges=std::exchange(g_edgeLines[part],{});
        s.gpu=std::exchange(visible,{});s.active=true;
        glGenVertexArrays(1,&visible.vao);glGenBuffers(1,&visible.vbo);glGenBuffers(1,&visible.ibo);
        if(!visible.vao||!visible.vbo||!visible.ibo)return false;
        glBindVertexArray(visible.vao);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,visible.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,static_cast<GLsizeiptr>(s.sampled.idx.size()*sizeof(u32)),s.sampled.idx.data(),GL_STATIC_DRAW);
        visible.count=static_cast<int>(s.sampled.triCount());++topologyUploads;
    }
    using SubData=void(APIENTRY*)(GLenum,GLsizeiptr,GLsizeiptr,const void*);
    static const auto subData=reinterpret_cast<SubData>(studio_shader_cache::address("glBufferSubData"));
    if(!subData)return false;
    const auto bytes=static_cast<GLsizeiptr>(s.sampled.pos.size()*sizeof(float));
    glBindVertexArray(visible.vao);glBindBuffer(GL_ARRAY_BUFFER,visible.vbo);
    glBufferData(GL_ARRAY_BUFFER,bytes*2,nullptr,GL_DYNAMIC_DRAW);
    subData(GL_ARRAY_BUFFER,0,bytes,s.sampled.pos.data());subData(GL_ARRAY_BUFFER,bytes,bytes,s.sampled.nrm.data());
    glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,0,nullptr);
    glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,0,reinterpret_cast<void*>(bytes));
    glBindVertexArray(0);
    if(glGetError()!=GL_NO_ERROR)return false;
    if(!s.gpuBytes){
        s.gpuBytes=static_cast<size_t>(bytes)*2+s.sampled.idx.size()*sizeof(u32);
        g_cableStreamBytes088+=s.gpuBytes;
        g_peakCableStreamBytes088=std::max(g_peakCableStreamBytes088,g_cableStreamBytes088);
    }
    std::swap(g_cpuMeshes[part],s.sampled);std::swap(g_bvhs[part],s.spare);
    g_reports[part]=s.sampleReport;visible.serial=++g_displayMeshSerial;++vertexUpdates;
    return true;
}
static bool sample(const std::vector<AssemblyPlacement>& pose){
    if(!current())return false;
    parallel_for(0,static_cast<i64>(streams.size()),1,[&](i64 lo,i64 hi){
        for(i64 i=lo;i<hi;++i){
            auto& s=streams[static_cast<size_t>(i)];
            s.valid=sampleMotionCableDeformation(s.bind,pose,s.sampled);
            if(!s.valid)continue;
            const auto& visible=g_cpuMeshes[s.part];
            s.changed=visible.pos!=s.sampled.pos||visible.nrm!=s.sampled.nrm;
            if(!s.changed)continue;
            if(!s.spare.refit(s.sampled)){s.valid=false;continue;}
            s.sampleReport=geometryReport(s.sampled,s.active?s.originalReport:g_reports[s.part]);
        }
    });
    for(const auto& s:streams)if(!s.valid){restore();return false;}
    for(auto& s:streams)if(s.changed&&!upload(s)){restore();return false;}
    return true;
}
}
static bool prepareManualCablePreview088(const AssemblyManipulationProgram& program,const std::vector<u64>& moving){
    BakedMotionFrames scope;
    if(!program.constraints.empty()||!program.followers.nodes.empty()){
        for(const auto& row:program.baseline)scope.nodes.push_back(row.node);
    }else scope.nodes=moving;
    return live_cable_view088::prepare(program.baseline,motionCableFeatures(g_doc,scope));
}
static bool sampleManualCablePreview088(const std::vector<AssemblyPlacement>& pose){return live_cable_view088::sample(pose);}
static bool manualCablePreviewVisible088(){
    return std::any_of(live_cable_view088::streams.begin(),live_cable_view088::streams.end(),[](const auto& stream){return stream.active;});
}
