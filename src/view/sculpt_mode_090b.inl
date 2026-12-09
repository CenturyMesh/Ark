// 090B B.03: Studio sculpt mode. One displayed mesh body is sculpted with the
// mesh_edit sculpt brushes of docs/MESH_SCULPT_090B.md. A drag is sampled into
// strokes; the display shows a private preview made with sculptPreviewStrokes,
// which is never published. Release publishes the drag's strokes as mesh_edit
// sculpt features through doc_apply at the revision observed at the press. The
// mesh_edit evaluation (self-crossing, shell volume, range) stays the authority:
// a refused edit restores the display and publishes nothing.
// Include after surface_edit_059c.inl.
namespace sculpt090b {
constexpr const char* kBrushes[8]={"grab","draw","inflate","smooth","flatten","pinch","crease","twist"};
constexpr const char* kBrushLabels[8]={"Grab","Draw","Inflate","Smooth","Flatten","Pinch","Crease","Twist"};
constexpr int kGrab=0,kDraw=1,kInflate=2,kSmooth=3,kCrease=6,kTwist=7;
constexpr size_t kStrokesPerFeature=64;  // native.strokes holds 1..64 rows
constexpr size_t kMaxDragStrokes=256;    // at most four chained edits per release
constexpr int kEnter=49870,kBrush0=49871,kRadiusDown=49879,kRadiusUp=49880,kStrengthDown=49881,kStrengthUp=49882,
    kFalloff=49883,kSymmetry=49884,kValues=49885,kSubdivide=49886,kExit=49887;
// Strength units of the contract: mm for draw, inflate and crease, degrees for
// twist, a share of the full effect (0..1] for grab, smooth, flatten and pinch.
inline bool millimetres(int brush){return brush==kDraw||brush==kInflate||brush==kCrease;}
inline const char* unitName(int brush){return millimetres(brush)?"mm":brush==kTwist?"deg":"share 0..1";}
inline double roundSignificant(double value){if(!(std::abs(value)>0))return value;const double scale=std::pow(10.,2-std::floor(std::log10(std::abs(value))));return std::round(value*scale)/scale;}
inline std::string shortNumber(double value){char text[32];std::snprintf(text,sizeof text,"%.3g",value);return text;}
inline std::atomic_bool workerFault{false}; // self-test only: the next preview batch throws
inline arkjson::Value point3(Vec3 v){auto out=arkjson::Value::makeArr();for(double c:{v.x,v.y,v.z})out.arr.push_back(arkjson::Value::makeNum(c));return out;}

// Applies proposed strokes to a private copy of the input mesh off the UI
// thread. By the contract a stroke changes only the vertices inside its sphere
// (and its mirror image's), reading their incident triangles and neighbours. A
// batch therefore runs sculptPreviewStrokes on that patch, with vertex and
// triangle order kept, which gives the positions a call on the whole mesh
// gives. Display normals of the patch are then recomputed from the whole mesh
// as Mesh::computeNormals does.
class PreviewWorker {
public:
    struct Proposal{u64 seq=0;arkjson::Value stroke;bool replace=false;};
    struct Verdict{u64 seq=0;bool accepted=false;std::string error;};
    struct Result{u64 gesture=0;std::vector<Verdict> verdicts;std::vector<float> pos,nrm;bool changed=false,failed=false;std::string failure;double workerMs=0,maxBatchMs=0;size_t batches=0,patchTriangles=0,wholeMeshCalls=0;};
    ~PreviewWorker(){shutdown();}
    void begin(u64 gesture,std::shared_ptr<const Mesh> base,int symmetry,double origin){
        std::lock_guard lock(mutex_);
        if(!thread_.joinable()&&!stop_)thread_=std::thread([this]{run();});
        gesture_=gesture;base_=std::move(base);symmetry_=symmetry;origin_=origin;queue_.clear();result_.reset();
    }
    void propose(u64 gesture,Proposal proposal){std::lock_guard lock(mutex_);if(gesture!=gesture_||!gesture)return;queue_.push_back(std::move(proposal));wake_.notify_one();}
    std::optional<Result> take(u64 gesture){std::lock_guard lock(mutex_);if(!result_||result_->gesture!=gesture)return std::nullopt;std::optional<Result> out=std::move(result_);result_.reset();return out;}
    bool idle(u64 gesture){std::lock_guard lock(mutex_);return gesture_!=gesture||(queue_.empty()&&!busy_);}
    void cancel(){std::lock_guard lock(mutex_);gesture_=0;queue_.clear();result_.reset();base_.reset();}
    void shutdown(){{std::lock_guard lock(mutex_);stop_=true;queue_.clear();}wake_.notify_all();if(thread_.joinable())thread_.join();}
private:
    static void incidence(const Mesh& mesh,std::vector<u32>& start,std::vector<u32>& incident){
        const size_t vertices=mesh.vertCount(),triangles=mesh.triCount();start.assign(vertices+1,0);
        for(u32 index:mesh.idx)if(index<vertices)++start[index+1];
        for(size_t v=0;v<vertices;++v)start[v+1]+=start[v];
        incident.assign(start[vertices],0);std::vector<u32> fill(start.begin(),start.end()-1);
        for(u32 t=0;t<triangles;++t)for(int k=0;k<3;++k){const u32 index=mesh.idx[3*(size_t)t+k];if(index<vertices)incident[fill[index]++]=t;}
    }
    // Mesh::computeNormals for one vertex: the same float sums in triangle order.
    static void vertexNormal(Mesh& mesh,u32 v,const std::vector<u32>& start,const std::vector<u32>& incident){
        float n[3]={0,0,0};
        for(u32 k=start[v];k<start[v+1];++k){const size_t t=(size_t)incident[k]*3;
            const f32* p0=&mesh.pos[(size_t)mesh.idx[t]*3];const f32* p1=&mesh.pos[(size_t)mesh.idx[t+1]*3];const f32* p2=&mesh.pos[(size_t)mesh.idx[t+2]*3];
            f64 ax=p1[0]-p0[0],ay=p1[1]-p0[1],az=p1[2]-p0[2],bx=p2[0]-p0[0],by=p2[1]-p0[1],bz=p2[2]-p0[2];
            f64 nx=ay*bz-az*by,ny=az*bx-ax*bz,nz=ax*by-ay*bx;
            n[0]+=(f32)nx;n[1]+=(f32)ny;n[2]+=(f32)nz; // a corner repeated in one triangle is listed once per corner
        }
        f64 x=n[0],y=n[1],z=n[2],l=std::sqrt(x*x+y*y+z*z);f32* out=&mesh.nrm[(size_t)v*3];
        if(l>1e-20f){out[0]=(f32)(x/l);out[1]=(f32)(y/l);out[2]=(f32)(z/l);}else{out[0]=0;out[1]=1;out[2]=0;}
    }
    bool apply(Mesh& mesh,const std::vector<const arkjson::Value*>& rows,int symmetry,double origin,std::string& error,Result& stats){
        using V=arkjson::Value;V strokes=V::makeArr();for(const auto* row:rows)strokes.arr.push_back(*row);
        const std::string axis=symmetry<0?std::string():std::string(1,"xyz"[symmetry]);
        struct Sphere{Vec3 center;double radius;};std::vector<Sphere> spheres;bool readable=true;
        for(const auto* row:rows){const V* c=row->find("center");const V* r=row->find("radius");
            if(!c||c->t!=V::Arr||c->arr.size()!=3||!r||r->t!=V::Num||!(r->num>0)){readable=false;break;}
            Vec3 center{c->arr[0].num,c->arr[1].num,c->arr[2].num};spheres.push_back({center,r->num});
            if(symmetry>=0){double& k=symmetry==0?center.x:symmetry==1?center.y:center.z;k=2*origin-k;spheres.push_back({center,r->num});}}
        std::vector<u32> touched,triangles,vertices;
        if(readable){const u32 count=(u32)mesh.vertCount();for(u32 v=0;v<count;++v){const Vec3 p{mesh.pos[3*(size_t)v],mesh.pos[3*(size_t)v+1],mesh.pos[3*(size_t)v+2]};
            for(const auto& s:spheres)if((p-s.center).len()<=s.radius*(1+1e-9)){touched.push_back(v);break;}}
            for(u32 v:touched)for(u32 k=start_[v];k<start_[v+1];++k)triangles.push_back(incident_[k]);
            std::sort(triangles.begin(),triangles.end());triangles.erase(std::unique(triangles.begin(),triangles.end()),triangles.end());}
        // A patch over most of the mesh gains nothing: run on the whole mesh.
        if(!readable||triangles.size()*10>mesh.triCount()*6){++stats.wholeMeshCalls;stats.patchTriangles+=mesh.triCount();return sculptPreviewStrokes(mesh,strokes,axis,origin,error);}
        vertices=touched;for(u32 t:triangles)for(int k=0;k<3;++k)vertices.push_back(mesh.idx[3*(size_t)t+k]);
        std::sort(vertices.begin(),vertices.end());vertices.erase(std::unique(vertices.begin(),vertices.end()),vertices.end());
        Mesh patch;patch.pos.reserve(vertices.size()*3);
        for(u32 i=0;i<vertices.size();++i){remap_[vertices[i]]=i;patch.pos.insert(patch.pos.end(),mesh.pos.begin()+3*(size_t)vertices[i],mesh.pos.begin()+3*(size_t)vertices[i]+3);}
        patch.idx.reserve(triangles.size()*3);for(u32 t:triangles)for(int k=0;k<3;++k)patch.idx.push_back(remap_[mesh.idx[3*(size_t)t+k]]);
        for(u32 v:vertices)remap_[v]=UINT32_MAX;
        stats.patchTriangles+=triangles.size();
        if(!sculptPreviewStrokes(patch,strokes,axis,origin,error))return false;
        for(size_t i=0;i<vertices.size();++i)std::copy_n(patch.pos.begin()+3*i,3,mesh.pos.begin()+3*(size_t)vertices[i]);
        if(mesh.nrm.size()!=mesh.pos.size())mesh.computeNormals();else for(u32 v:vertices)vertexNormal(mesh,v,start_,incident_);
        return true;
    }
    void run(){
        Mesh work,scratch;u64 workGesture=0,failedGesture=0;std::shared_ptr<const Mesh> base;int symmetry=-1;double origin=0;
        for(;;){
            std::vector<Proposal> batch;Result result;u64 gesture=0;bool replace=false;
            {std::unique_lock lock(mutex_);wake_.wait(lock,[&]{return stop_||!queue_.empty();});if(stop_)return;
                gesture=gesture_;if(workGesture!=gesture){base=base_;symmetry=symmetry_;origin=origin_;}
                // A replacing stroke (grab) supersedes every earlier unprocessed one.
                if(queue_.back().replace){for(size_t i=0;i+1<queue_.size();++i)result.verdicts.push_back({queue_[i].seq,false,{}});batch.push_back(std::move(queue_.back()));queue_.clear();replace=true;}
                else while(!queue_.empty()&&batch.size()<kStrokesPerFeature){batch.push_back(std::move(queue_.front()));queue_.pop_front();}
                busy_=true;}
            const auto started=std::chrono::steady_clock::now();
            // After a failure the preview no longer matches the accepted strokes:
            // the gesture ends, and nothing more of it is applied.
            if(gesture==failedGesture){for(const auto& proposal:batch)result.verdicts.push_back({proposal.seq,false,"the sculpt preview stopped after a failure"});result.failed=true;result.failure="the sculpt preview stopped after a failure";}
            else try{
                if(workerFault.exchange(false))throw std::runtime_error("injected sculpt preview fault");
                if(!base)throw std::runtime_error("Sculpt preview has no input mesh");
                if(workGesture!=gesture){work=*base;scratch=*base;incidence(work,start_,incident_);remap_.assign(work.vertCount(),UINT32_MAX);workGesture=gesture;}
                if(replace){
                    // A grab is one stroke on the input: start again from it, and keep
                    // the last accepted state when the new direction is refused.
                    scratch.pos=base->pos;scratch.nrm=base->nrm;std::string error;
                    const bool ok=apply(scratch,{&batch[0].stroke},symmetry,origin,error,result);
                    if(ok){std::swap(work.pos,scratch.pos);std::swap(work.nrm,scratch.nrm);result.changed=true;}
                    result.verdicts.push_back({batch[0].seq,ok,error});
                }else{
                    std::vector<const arkjson::Value*> rows;for(const auto& proposal:batch)rows.push_back(&proposal.stroke);std::string error;
                    if(apply(work,rows,symmetry,origin,error,result)){for(const auto& proposal:batch)result.verdicts.push_back({proposal.seq,true,{}});result.changed=true;}
                    else if(batch.size()==1)result.verdicts.push_back({batch[0].seq,false,error});
                    else for(const auto& proposal:batch){std::string single;const bool ok=apply(work,{&proposal.stroke},symmetry,origin,single,result);result.verdicts.push_back({proposal.seq,ok,single});result.changed=result.changed||ok;}
                }
            }catch(const std::exception& failure){for(const auto& proposal:batch)result.verdicts.push_back({proposal.seq,false,failure.what()});result.failed=true;result.failure=failure.what();failedGesture=gesture;workGesture=0;}
            const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
            std::lock_guard lock(mutex_);busy_=false;if(gesture_!=gesture||!gesture)continue;
            if(!result_){result_.emplace();result_->gesture=gesture;}
            auto& out=*result_;for(auto& verdict:result.verdicts)out.verdicts.push_back(std::move(verdict));
            if(result.failed){out.failed=true;out.failure=result.failure;}
            else if(result.changed){out.pos=work.pos;out.nrm=work.nrm;out.changed=true;}
            out.workerMs+=ms;out.maxBatchMs=std::max(out.maxBatchMs,ms);++out.batches;out.patchTriangles+=result.patchTriangles;out.wholeMeshCalls+=result.wholeMeshCalls;
        }
    }
    std::mutex mutex_;std::condition_variable wake_;std::thread thread_;
    std::deque<Proposal> queue_;std::optional<Result> result_;std::shared_ptr<const Mesh> base_;
    u64 gesture_=0;int symmetry_=-1;double origin_=0;bool busy_=false,stop_=false;
    std::vector<u32> start_,incident_,remap_; // worker thread only
};
}

struct SculptSettings090B {int brush=sculpt090b::kDraw;double radius=5;std::array<double,8> strength{1,.4,.4,.5,.4,.25,.4,5};std::string falloff="smooth";int symmetry=-1;double origin=0;bool originSet=false,scaled=false;int smoothIterations=1;};
struct SculptProposal090B {u64 seq=0;arkjson::Value stroke;int state=0;}; // 0 pending, 1 accepted, -1 refused or superseded
struct SculptCursor090B {bool hit=false;int body=-1;Vec3 local,normal;};
struct SculptDisplay090B {bool active=false;size_t part=0;Mesh original;PartPick picks;GPULines edges;MeshReport report;GPUMesh saved,mine;std::optional<MeshBVH> bvh;};
struct SculptStats090B {size_t proposals=0,refused=0,batches=0,results=0,patchTriangles=0,wholeMeshCalls=0;double workerMs=0,workerMaxMs=0,applyMs=0,applyMaxMs=0,publishMs=0;};
struct SculptMode090B {
    bool active=false,dragging=false,orbiting=false,publishing=false,haveLast=false,moved=false,limitReached=false;
    u64 feature=0,revision=0,epoch=0,documentEpoch=0,gesture=0,seq=0;int body=-1,dragBrush=sculpt090b::kDraw,savedSelection=-1;size_t part=0;
    std::string featureKey; // sculptIdentity090B of the target: a reused feature id is not the target
    Mat4 world,inverse;Vec3 last,grabCenter,grabWorld,grabNormal;
    std::shared_ptr<const Mesh> input;std::string topology;u64 inputFeature=0,inputRevision=~u64(0),inputEpoch=~u64(0);bool inputExact=false;
    // Sampling confirmations are kept per exact body identity; the lineage of the
    // edits made here remembers each result's source for Undo.
    struct Link{std::string key;u64 parent=0;std::string parentKey;};
    std::set<std::string> sampledConfirmed;std::map<u64,Link> parent;
    std::vector<SculptProposal090B> proposals;std::string lastRefusal,lastPublishError;
    SculptCursor090B cursor;SculptStats090B stats;std::vector<u64> lastPublished;size_t lastPublishedStrokes=0;
};
static SculptSettings090B g_sculptSettings090B;
static SculptMode090B g_sculpt090B;
static SculptDisplay090B g_sculptDisplay090B;
static u64 g_sculptGestures090B=0;
static sculpt090b::PreviewWorker& sculptWorker090B(){static sculpt090b::PreviewWorker worker;return worker;}
static bool sculptModeActive090B(){return g_sculpt090B.active;}
static bool sculptDragging090B(){return g_sculpt090B.dragging;}

static int sculptBodyOf090B(u64 feature){
    for(size_t i=0;i<g_bodyIds.size();++i)if(g_bodyIds[i]==feature&&(i>=g_instanceIds.size()||!g_instanceIds[i])&&displayInstance(i))return (int)i;
    return -1;
}
// 0 mesh result, 1 exact B-rep (sampling needed), -1 measured scan, -2 not a mesh body.
static int sculptEligibility090B(u64 feature){
    const Feature* f=g_doc.find(feature);if(!f)return -2;
    switch(f->type){
        case FeatureType::MeshBody:case FeatureType::MeshEdit:case FeatureType::MeshWeld:case FeatureType::MeshSmooth:case FeatureType::MeshDecimate:case FeatureType::MeshOffset:case FeatureType::MeshFill:return 0;
        case FeatureType::ScanMesh:return -1;
        default:break;
    }
    for(const auto& body:g_doc.evalBodies)if(body.id==feature)return body.nativeData.find("brep_base64")?1:-2;
    return -2;
}
// A feature as the document holds it now: id, type, inputs and, for an exact
// body, its B-rep digest. A feature id that Undo freed and a later edit reused
// gives a different identity.
static std::string sculptIdentity090B(u64 id){
    const Feature* f=g_doc.find(id);if(!f)return {};
    std::string key=std::to_string(id)+"|"+std::to_string((int)f->type)+"|";for(u64 input:f->inputs)key+=std::to_string(input)+",";
    for(const auto& body:g_doc.evalBodies)if(body.id==id){if(const auto* topology=body.nativeData.find("topology"))if(const auto* sha=topology->find("brep_sha256"))key+="|"+sha->asStr();break;}
    return key;
}
// A mesh result, or an exact body whose sampling was confirmed in this session.
static bool sculptMayTarget090B(u64 id){const int e=sculptEligibility090B(id);return e==0||(e==1&&g_sculpt090B.sampledConfirmed.count(sculptIdentity090B(id)));}
static void sculptSetTarget090B(u64 id){auto& m=g_sculpt090B;if(id!=m.feature)m.input.reset();m.feature=id;m.featureKey=sculptIdentity090B(id);}
// The source of a sculpt or subdivide edit, read from the document.
static u64 sculptLineageParent090B(u64 id){
    const Feature* f=g_doc.find(id);if(!f||f->type!=FeatureType::MeshEdit||f->inputs.size()!=1)return 0;
    const auto* op=f->nativeSpec.find("op");return op&&op->t==arkjson::Value::Str&&(op->str=="sculpt"||op->str=="subdivide")?f->inputs[0]:0;
}
// The target body. After Undo or Redo the mode follows the sculpt lineage: down
// through the document's edits of the target, or up through the sources this
// mode recorded, each identity checked. Every candidate must be sculptable.
static int sculptTargetBody090B(){
    auto& m=g_sculpt090B;if(!m.active)return -1;
    int body=sculptBodyOf090B(m.feature);
    if(body>=0&&sculptIdentity090B(m.feature)==m.featureKey&&sculptMayTarget090B(m.feature))return body;
    if(sculptIdentity090B(m.feature)==m.featureKey)for(size_t i=0;i<g_bodyIds.size();++i){u64 f=g_bodyIds[i];
        for(int guard=0;guard<4096&&f;++guard){const u64 up=sculptLineageParent090B(f);if(up==m.feature){if((body=sculptBodyOf090B(g_bodyIds[i]))>=0&&sculptMayTarget090B(g_bodyIds[i])){sculptSetTarget090B(g_bodyIds[i]);return body;}break;}f=up;}}
    u64 f=m.feature;std::string key=m.featureKey;
    for(int guard=0;guard<4096;++guard){auto link=m.parent.find(f);if(link==m.parent.end()||link->second.key!=key)break;f=link->second.parent;key=link->second.parentKey;
        if(sculptIdentity090B(f)!=key)break;if((body=sculptBodyOf090B(f))>=0&&sculptMayTarget090B(f)){sculptSetTarget090B(f);return body;}}
    return -1;
}
static std::string sculptName090B(){const Feature* f=g_doc.find(g_sculpt090B.feature);return f?f->name:std::string("mesh");}
// The mesh the mesh_edit evaluation reads (inputMesh in mesh_model.cpp), its
// topology fingerprint, and whether it is sampled from an exact B-rep.
static void sculptPrepareInput090B(){
    auto& m=g_sculpt090B;if(m.input&&m.inputFeature==m.feature&&m.inputRevision==g_session.revision&&m.inputEpoch==g_objectDocumentEpoch)return;
    const Body* input=nullptr;for(const auto& body:g_doc.evalBodies)if(body.id==m.feature)input=&body;
    if(!input)throw std::runtime_error("The sculpt mesh has no evaluated body");
    Mesh mesh=input->baked&&input->baked->triCount()?*input->baked:input->tessellate(g_doc.tessOpt);
    if(!mesh.triCount())throw std::runtime_error("The sculpt mesh has no triangles");
    if(mesh.triCount()>kSculptMaxTriangles||mesh.vertCount()>kSculptMaxVertices)throw std::runtime_error("Sculpt edits take at most "+std::to_string(kSculptMaxTriangles)+" triangles and vertices; this mesh has "+std::to_string(mesh.triCount())+" triangles");
    if(mesh.nrm.size()!=mesh.pos.size())mesh.computeNormals();
    m.inputExact=input->nativeData.find("brep_base64")!=nullptr;m.topology=meshTopologyFingerprint(mesh);
    m.input=std::make_shared<const Mesh>(std::move(mesh));m.inputFeature=m.feature;m.inputRevision=g_session.revision;m.inputEpoch=g_objectDocumentEpoch;
}

// The display of the target part is swapped for a private dynamic copy while a
// drag lasts, as the live cable stream does; the exact handles come back on
// restore, which rebuildScene also calls first.
static bool sculptUpload090B(bool create){
    auto& d=g_sculptDisplay090B;if(!d.active||d.part>=g_cpuMeshes.size()||d.part>=g_meshes.size())return false;
    const Mesh& mesh=g_cpuMeshes[d.part];
    using SubData=void(APIENTRY*)(GLenum,GLsizeiptr,GLsizeiptr,const void*);
    static const auto subData=reinterpret_cast<SubData>(studio_shader_cache::address("glBufferSubData"));
    if(!subData||mesh.nrm.size()!=mesh.pos.size())return false;
    for(int i=0;i<16&&glGetError()!=GL_NO_ERROR;++i){}
    const auto bytes=(GLsizeiptr)(mesh.pos.size()*sizeof(float));
    if(create){
        glGenVertexArrays(1,&d.mine.vao);glGenBuffers(1,&d.mine.vbo);glGenBuffers(1,&d.mine.ibo);g_meshes[d.part]=d.mine; // restore releases what was made
        if(!d.mine.vao||!d.mine.vbo||!d.mine.ibo)return false;
        glBindVertexArray(d.mine.vao);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,d.mine.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,(GLsizeiptr)(mesh.idx.size()*sizeof(u32)),mesh.idx.data(),GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER,d.mine.vbo);glBufferData(GL_ARRAY_BUFFER,bytes*2,nullptr,GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,0,nullptr);
        glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,0,reinterpret_cast<void*>(bytes));
        glBindVertexArray(0);d.mine.count=(int)mesh.triCount();
    }else if(g_meshes[d.part].vao!=d.mine.vao)return false; // another display writer replaced, and released, this preview
    glBindBuffer(GL_ARRAY_BUFFER,d.mine.vbo);subData(GL_ARRAY_BUFFER,0,bytes,mesh.pos.data());subData(GL_ARRAY_BUFFER,bytes,bytes,mesh.nrm.data());
    if(glGetError()!=GL_NO_ERROR)return false;
    d.mine.serial=++g_displayMeshSerial;g_meshes[d.part]=d.mine;return true;
}
static void restoreSculptDisplay090B(){
    auto& d=g_sculptDisplay090B;if(!d.active)return;const size_t p=d.part;
    // Only a part that still shows this preview gets its exact display back. If
    // another display writer replaced it meanwhile, uploadMesh has already
    // released the preview's names, which may now belong to new objects: the
    // writer's display stands and only what this swap still holds is released.
    const bool ours=p<g_meshes.size()&&g_meshes[p].vao==d.mine.vao;
    if(ours){
        deleteDisplayMesh056(d.mine);g_meshes[p]=std::move(d.saved);
        if(p<g_cpuMeshes.size())g_cpuMeshes[p]=std::move(d.original);
        if(p<g_partPicks.size())g_partPicks[p]=std::move(d.picks);
        if(p<g_reports.size())g_reports[p]=d.report;
        if(p<g_bvhs.size()&&d.bvh)g_bvhs[p]=std::move(*d.bvh);
    }else releaseMesh(d.saved);
    if(ours&&p<g_edgeLines.size()&&!g_edgeLines[p].vao&&!g_edgeLines[p].vbo)g_edgeLines[p]=d.edges;
    else{if(d.edges.vbo)glDeleteBuffers(1,&d.edges.vbo);if(d.edges.vao)glDeleteVertexArrays(1,&d.edges.vao);}
    d=SculptDisplay090B{};++g_displayMeshSerial;
}
static bool sculptSwapIn090B(size_t part){
    restoreSculptDisplay090B();
    if(!g_sculpt090B.input||part>=g_cpuMeshes.size()||part>=g_meshes.size()||part>=g_bvhs.size()||part>=g_reports.size())return false;
    const Mesh& base=*g_sculpt090B.input;
    // Reuse the display hierarchy when the input has the same triangles.
    MeshBVH spare=g_cpuMeshes[part].idx==base.idx?g_bvhs[part]:MeshBVH(base);if(!spare.refit(base))spare=MeshBVH(base);
    auto& d=g_sculptDisplay090B;d.part=part;d.original=std::move(g_cpuMeshes[part]);g_cpuMeshes[part]=base;
    if(part<g_partPicks.size()){d.picks=std::move(g_partPicks[part]);g_partPicks[part]=PartPick{};}
    if(part<g_edgeLines.size())d.edges=std::exchange(g_edgeLines[part],GPULines{});
    d.report=g_reports[part];d.saved=std::exchange(g_meshes[part],GPUMesh{});
    d.bvh.emplace(std::move(g_bvhs[part]));g_bvhs[part]=std::move(spare);d.active=true;
    if(!sculptUpload090B(true)){restoreSculptDisplay090B();return false;}
    return true;
}

static bool sculptCast090B(int body,Vec3 eye,Vec3 ray,SculptCursor090B& out){
    if(body<0||(size_t)body>=g_instancePart.size())return false;const size_t part=g_instancePart[(size_t)body];if(part>=g_bvhs.size()||part>=g_cpuMeshes.size())return false;
    const Mat4 inverse=g_instanceWorld[(size_t)body].inverted();const auto& mesh=g_cpuMeshes[part];
    const auto hit=g_bvhs[part].raycast(mesh,{inverse.transformPoint(eye),inverse.transformDir(ray)});if(!hit.hit)return false;
    Vec3 normal=hit.normal;if(normal.len()<1e-12&&(size_t)hit.triangle*3+2<mesh.idx.size())normal=directTriangleNormal(mesh,hit.triangle);
    out={true,body,hit.point,normal.len()>1e-12?normal.normalized():Vec3{0,0,1}};return true;
}
static void sculptUpdateCursor090B(int x,int y){
    auto& m=g_sculpt090B;m.cursor={};if(!m.active||m.publishing||m.orbiting)return;
    if(x<viewX||y<viewY||x>=viewX+viewW||y>=viewY+viewH)return;
    if(!m.dragging)for(const auto& z:g_zones)if(x>=z.x&&x<=z.x+z.w&&y>=z.y&&y<=z.y+z.h)return;
    const int body=m.dragging?m.body:sculptTargetBody090B();Vec3 eye,ray;viewRay(x,y,eye,ray);sculptCast090B(body,eye,ray,m.cursor);
}
// The surface point behind a local point, along the line of sight.
static Vec3 sculptOnSurface090B(Vec3 local){
    auto& m=g_sculpt090B;const Vec3 world=m.world.transformPoint(local),eye=camEye(),forward=(target-eye).normalized();
    Vec3 origin=eye,ray=(world-eye).normalized();if(g_cameraOrtho){ray=forward;origin=world-forward*(dist*4+g_sculptSettings090B.radius*4+1);}
    SculptCursor090B hit;if(sculptCast090B(m.body,origin,ray,hit)&&(hit.local-local).len()<=g_sculptSettings090B.radius)return hit.local;
    return local;
}

static void sculptPropose090B(arkjson::Value row,bool replace){
    auto& m=g_sculpt090B;const u64 seq=++m.seq;m.proposals.push_back({seq,row,0});++m.stats.proposals;
    sculptWorker090B().propose(m.gesture,{seq,std::move(row),replace});
}
static void sculptEmit090B(Vec3 center,WPARAM keys){
    using namespace sculpt090b;using V=arkjson::Value;auto& m=g_sculpt090B;const auto& s=g_sculptSettings090B;
    if(m.proposals.size()>=kMaxDragStrokes){if(!m.limitReached){m.limitReached=true;g_status="Sculpt / "+std::to_string(kMaxDragStrokes)+" strokes in this drag / release to save them, then continue";}return;}
    // Shift smooths for as long as it is held; Ctrl inverts draw, inflate and crease.
    const int brush=(keys&MK_SHIFT)?kSmooth:m.dragBrush;double strength=s.strength[(size_t)brush];
    if((keys&MK_CONTROL)&&(brush==kDraw||brush==kInflate||brush==kCrease))strength=-strength;
    V row=V::makeObj();row.set("brush",V::makeStr(kBrushes[brush]));row.set("center",point3(center));row.set("radius",V::makeNum(s.radius));row.set("strength",V::makeNum(strength));
    if(s.falloff!="smooth")row.set("falloff",V::makeStr(s.falloff));if(brush==kSmooth&&s.smoothIterations>1)row.set("iterations",V::makeNum(s.smoothIterations));
    sculptPropose090B(std::move(row),false);
}
static bool sculptDragCurrent090B();static void cancelSculptDrag090B(const std::string& status);
static void sculptApplyResults090B(){
    auto& m=g_sculpt090B;if(!m.dragging||!sculptDragCurrent090B())return;auto result=sculptWorker090B().take(m.gesture);if(!result)return;
    if(result->failed){cancelSculptDrag090B("Sculpt preview failed / nothing published / "+result->failure);g_error=true;return;}
    const auto started=std::chrono::steady_clock::now();
    for(const auto& verdict:result->verdicts){if(verdict.seq<1||verdict.seq>m.proposals.size())continue;auto& proposal=m.proposals[(size_t)verdict.seq-1];proposal.state=verdict.accepted?1:-1;
        if(!verdict.accepted&&!verdict.error.empty()){m.lastRefusal=verdict.error;++m.stats.refused;}}
    auto& d=g_sculptDisplay090B;
    if(result->changed&&d.active&&d.part<g_cpuMeshes.size()&&result->pos.size()==g_cpuMeshes[d.part].pos.size()){
        auto& mesh=g_cpuMeshes[d.part];mesh.pos=std::move(result->pos);mesh.nrm=std::move(result->nrm);
        if(!sculptUpload090B(false)){cancelSculptDrag090B("Sculpt preview upload failed / nothing published");g_error=true;return;}
        if(!g_bvhs[d.part].refit(mesh))g_bvhs[d.part]=MeshBVH(mesh);
    }
    auto& stats=m.stats;const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    ++stats.results;stats.batches+=result->batches;stats.workerMs+=result->workerMs;stats.workerMaxMs=std::max(stats.workerMaxMs,result->maxBatchMs);stats.applyMs+=ms;stats.applyMaxMs=std::max(stats.applyMaxMs,ms);stats.patchTriangles+=result->patchTriangles;stats.wholeMeshCalls+=result->wholeMeshCalls;
    size_t accepted=0;for(const auto& proposal:m.proposals)accepted+=proposal.state==1;
    if(!m.lastRefusal.empty()){g_error=true;g_status="Sculpt stroke refused / "+m.lastRefusal;}
    else if(!m.limitReached&&!m.proposals.empty())g_status="Sculpt / "+m.proposals.back().stroke.find("brush")->str+" / "+std::to_string(accepted)+(accepted==1?" stroke":" strokes")+" previewed / release saves / Esc cancels";
}
static bool sculptDragCurrent090B(){const auto& m=g_sculpt090B;const auto& d=g_sculptDisplay090B;
    return m.revision==g_session.revision&&m.epoch==g_objectDocumentEpoch&&m.body>=0&&(size_t)m.body<g_bodyIds.size()&&g_bodyIds[(size_t)m.body]==m.feature&&
        d.active&&d.part<g_meshes.size()&&g_meshes[d.part].vao==d.mine.vao;}
static void cancelSculptDrag090B(const std::string& status){
    auto& m=g_sculpt090B;sculptWorker090B().cancel();const bool had=m.dragging;
    m.dragging=m.orbiting=m.haveLast=m.moved=m.limitReached=false;m.proposals.clear();m.cursor={};
    restoreSculptDisplay090B();if(had&&m.savedSelection>=0&&(size_t)m.savedSelection<g_bodyIds.size())selBody=m.savedSelection;
    g_dragged=true;g_status=status;
}
static void exitSculptMode090B(const std::string& status){
    auto& m=g_sculpt090B;if(m.dragging||g_sculptDisplay090B.active)cancelSculptDrag090B(status);
    sculptWorker090B().cancel();const int body=m.active&&m.documentEpoch==g_objectDocumentEpoch&&sculptIdentity090B(m.feature)==m.featureKey?sculptBodyOf090B(m.feature):-1;
    const auto stats=m.stats;m=SculptMode090B{};m.stats=stats;if(body>=0)selBody=body;g_status=status;
}
// rebuildScene calls this first: the exact display handles return before the
// scene is rebuilt, and a drag the rebuild invalidates is cancelled unpublished.
static void restoreSculptPreview090B(){
    auto& m=g_sculpt090B;
    if(m.dragging&&!m.publishing){cancelSculptDrag090B("Stroke cancelled: the drawing changed during the stroke / nothing published");return;}
    restoreSculptDisplay090B();
}

static void beginSculptMode090B(){
    using namespace sculpt090b;auto& m=g_sculpt090B;
    if(m.active){exitSculptMode090B("Sculpt closed / the drawing is unchanged");return;}
    if(g_busy||g_preparingEdit)throw std::runtime_error("Wait for the current drawing operation before sculpting");
    int body=selBody>=0&&(size_t)selBody<g_bodyIds.size()&&displayInstance((size_t)selBody)?selBody:-1;
    if(body<0){int only=-1,count=0;for(size_t i=0;i<g_bodyIds.size();++i)if(displayInstance(i)&&sculptEligibility090B(g_bodyIds[i])==0){only=(int)i;++count;}if(count==1)body=only;}
    if(body<0)throw std::runtime_error("Select one mesh body to sculpt");
    if(body<(int)g_instanceIds.size()&&g_instanceIds[(size_t)body])throw std::runtime_error("This is a placed occurrence. Sculpt its part definition outside the assembly");
    const u64 feature=g_bodyIds[(size_t)body];const int eligibility=sculptEligibility090B(feature);
    if(eligibility==-1)throw std::runtime_error("A measured scan is immutable reference evidence and cannot be sculpted; build editable geometry beside it");
    if(eligibility==-2)throw std::runtime_error("Sculpt works on mesh bodies (mesh_body and mesh_edit results). Use Sample mesh to make an editable mesh of this body first");
    if(eligibility==1){
        std::vector<EditorField> fields{{"Sample the exact body as a mesh (p.sample=1)","0",true}};
        if(!editFields("Sculpt an exact body","Sculpting reads the display tessellation of this exact B-rep. The result is a sampled mesh, never exact geometry; the exact body stays in history.",fields)||fields[0].value!="1"){g_status="Sculpt not started / the exact body is unchanged";return;}
        if(sculptBodyOf090B(feature)!=body)throw std::runtime_error("The drawing changed while confirming; select the body again");
    }
    if(g_directAuthoring.active)cancelDirectAuthoring();if(g_cableGuide035.active)cancelCableGuide035();if(g_sketchEditing.active)cancelSketchEditing();if(g_sketchDrawing.active)cancelSketchDrawing();
    if(g_componentMove.armed||g_componentMove.active)cancelComponentMove();if(surfaceEditActive059())cancelSurfaceEdit059();if(measurementActive())endMeasurement();
    m=SculptMode090B{};m.active=true;m.documentEpoch=g_objectDocumentEpoch;sculptSetTarget090B(feature);if(eligibility==1)m.sampledConfirmed.insert(m.featureKey);
    try{sculptPrepareInput090B();}catch(...){m=SculptMode090B{};throw;}
    auto& s=g_sculptSettings090B;const AABB bounds=m.input->computeBBox();
    if(!s.scaled&&bounds.valid()){const double size=std::max(bounds.diagonal(),1e-3);s.radius=roundSignificant(size*.08);
        for(int brush:{kDraw,kInflate,kCrease})s.strength[(size_t)brush]=roundSignificant(s.radius*.05);s.scaled=true;}
    if(s.symmetry>=0&&!s.originSet&&bounds.valid()){const Vec3 c=bounds.center();s.origin=s.symmetry==0?c.x:s.symmetry==1?c.y:c.z;}
    g_pickKind=0;g_picked.clear();refreshSelectionLines();g_componentDragIntent={};g_activeSketch.clear();g_showSketches=false;g_toolModule=1;selBody=body;layout();
    g_error=false;g_status="Sculpt "+sculptName090B()+" / drag on the mesh / Ctrl inverts draw, inflate, crease / Shift smooths / Esc exits";
}

static void beginSculptDrag090B(int x,int y,WPARAM keys){
    using namespace sculpt090b;auto& m=g_sculpt090B;const auto& s=g_sculptSettings090B;
    if(!m.active||m.dragging||m.publishing)return;
    if(m.documentEpoch!=g_objectDocumentEpoch){exitSculptMode090B("Sculpt closed / the document was replaced; nothing was published");return;}
    if(g_busy||g_preparingEdit)throw std::runtime_error("Wait for the current drawing operation before sculpting");
    const int body=sculptTargetBody090B();if(body<0)throw std::runtime_error("The sculpt mesh is not displayed; select a mesh body and start Sculpt again");
    sculptUpdateCursor090B(x,y);
    if(!m.cursor.hit){m.orbiting=true;m.cursor={};beginCameraDrag(x,y);g_status="Sculpt / start a stroke on the mesh / dragging off it orbits the view";return;}
    const SculptCursor090B pressed=m.cursor;g_error=false;
    sculptPrepareInput090B();
    const size_t part=g_instancePart[(size_t)body];
    if(!sculptSwapIn090B(part))throw std::runtime_error("The sculpt preview could not be allocated on the GPU; the drawing is unchanged");
    m.gesture=++g_sculptGestures090B;sculptWorker090B().begin(m.gesture,m.input,s.symmetry,s.origin);
    m.dragging=true;m.moved=m.haveLast=m.limitReached=false;m.seq=0;m.proposals.clear();m.lastRefusal.clear();m.lastPublishError.clear();
    m.body=body;m.part=part;m.world=g_instanceWorld[(size_t)body];m.inverse=m.world.inverted();m.revision=g_session.revision;m.epoch=g_objectDocumentEpoch;
    m.savedSelection=body;selBody=-1; // the halo of a moving mesh would be rebuilt at every preview
    // Shift smooths per stroke while held; only a grab, being one stroke, decides at the press.
    m.dragBrush=s.brush==kGrab&&(keys&MK_SHIFT)?kSmooth:s.brush;m.cursor=pressed;
    if(m.dragBrush==kGrab){m.grabCenter=pressed.local;m.grabWorld=m.world.transformPoint(pressed.local);m.grabNormal=cameraFrame(yaw,pitch,cameraRoll).outward;
        g_status="Sculpt / Grab / drag moves the mesh in the view plane / release saves / Esc cancels";}
    else{sculptEmit090B(pressed.local,keys);m.last=pressed.local;m.haveLast=true;
        g_status="Sculpt / "+std::string(kBrushLabels[(keys&MK_SHIFT)?kSmooth:m.dragBrush])+" / release saves / Esc cancels";}
}
// Returns true when the move belongs to the sculpt mode.
static bool moveSculpt090B(int x,int y,WPARAM keys){
    using namespace sculpt090b;using V=arkjson::Value;auto& m=g_sculpt090B;const auto& s=g_sculptSettings090B;
    if(!m.active)return false;
    if(m.orbiting){if(keys&MK_LBUTTON){moveCameraDrag(x,y,false,false);g_dragged=true;}return true;}
    if(!m.dragging){sculptUpdateCursor090B(x,y);return false;}
    if(!(keys&MK_LBUTTON))return true;
    if(!sculptDragCurrent090B()){cancelSculptDrag090B("Stroke cancelled: the drawing changed during the stroke / nothing published");return true;}
    sculptApplyResults090B();
    if(m.dragBrush==kGrab){
        // The pointer's displacement in the view plane through the grabbed point.
        Vec3 eye,ray;viewRay(x,y,eye,ray);const double den=m.grabNormal.dot(ray);if(std::abs(den)<1e-12)return true;
        const double t=m.grabNormal.dot(m.grabWorld-eye)/den;if(!std::isfinite(t))return true;
        Vec3 local=m.inverse.transformDir(eye+ray*t-m.grabWorld);if(!(local.len()>1e-9)||!std::isfinite(local.len()))return true;
        local={std::clamp(local.x,-1e6,1e6),std::clamp(local.y,-1e6,1e6),std::clamp(local.z,-1e6,1e6)};
        V row=V::makeObj();row.set("brush",V::makeStr("grab"));row.set("center",point3(m.grabCenter));row.set("radius",V::makeNum(s.radius));row.set("strength",V::makeNum(s.strength[kGrab]));row.set("direction",point3(local));
        if(s.falloff!="smooth")row.set("falloff",V::makeStr(s.falloff));
        sculptPropose090B(std::move(row),true);m.moved=true;g_dragged=true;
        m.cursor={true,m.body,m.grabCenter+local*s.strength[kGrab],m.cursor.normal};return true;
    }
    sculptUpdateCursor090B(x,y);if(!m.cursor.hit){m.haveLast=false;return true;}
    const Vec3 hit=m.cursor.local;
    if(!m.haveLast){sculptEmit090B(hit,keys);m.last=hit;m.haveLast=true;g_dragged=m.moved=true;return true;}
    // Dabs about a third of the radius apart along the path, each on the surface.
    const double spacing=std::max(s.radius/3,1e-6),distance=(hit-m.last).len();if(distance<spacing)return true;
    const int count=std::min(64,(int)std::floor(distance/spacing));const Vec3 from=m.last;
    for(int k=1;k<=count;++k){const Vec3 center=sculptOnSurface090B(from+(hit-from)*(k*spacing/distance));sculptEmit090B(center,keys);m.last=center;}
    g_dragged=m.moved=true;return true;
}
static void sculptFlush090B(){
    auto& m=g_sculpt090B;const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(120);
    for(;;){sculptApplyResults090B();if(!m.dragging)return; // a failed preview ended the gesture
        if(sculptWorker090B().idle(m.gesture)){sculptApplyResults090B();return;}
        if(std::chrono::steady_clock::now()>deadline)throw std::runtime_error("The sculpt preview did not finish; nothing was published");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));}
}
static void publishSculpt090B(const std::vector<arkjson::Value>& rows){
    using namespace sculpt090b;using V=arkjson::Value;auto& m=g_sculpt090B;const auto& s=g_sculptSettings090B;
    const size_t chunks=(rows.size()+kStrokesPerFeature-1)/kStrokesPerFeature;const u64 first=g_doc.nextFeatureId_;
    std::string brush=rows.front().find("brush")->str;for(const auto& row:rows)if(row.find("brush")->str!=brush){brush="mixed";break;}
    V commands=V::makeArr();u64 input=m.feature;
    for(size_t c=0;c<chunks;++c){
        V command=V::makeObj(),native=V::makeObj(),strokes=V::makeArr(),inputs=V::makeArr(),p=V::makeObj();
        for(size_t i=c*kStrokesPerFeature;i<std::min(rows.size(),(c+1)*kStrokesPerFeature);++i)strokes.arr.push_back(rows[i]);
        command.set("op",V::makeStr("feature.add"));command.set("type",V::makeStr("mesh_edit"));
        command.set("name",V::makeStr("Sculpt / "+brush+(chunks>1?" "+std::to_string(c+1)+" of "+std::to_string(chunks):"")));
        inputs.arr.push_back(V::makeNum((double)input));command.set("inputs",inputs);
        // Sculpt keeps the topology, so every chained edit carries the same fingerprint.
        native.set("op",V::makeStr("sculpt"));native.set("source_topology",V::makeStr(m.topology));native.set("strokes",strokes);
        if(s.symmetry>=0){native.set("symmetry",V::makeStr(std::string(1,"xyz"[s.symmetry])));p.set("symmetry_origin",V::makeStr(drawingNumber(s.origin)));}
        if(c==0&&m.inputExact)p.set("sample",V::makeStr("1"));
        command.set("native",native);if(!p.obj.empty())command.set("p",p);commands.arr.push_back(command);input=first+c;
    }
    V args=V::makeObj(),actor=V::makeObj();actor.set("kind",V::makeStr("human"));actor.set("id",V::makeStr("studio"));
    args.set("actor",actor);args.set("commands",commands);args.set("expected_revision",V::makeNum((double)m.revision));
    const u64 source=m.feature;const std::string sourceKey=m.featureKey;const auto started=std::chrono::steady_clock::now();
    m.publishing=true;struct Done{SculptMode090B& m;~Done(){m.publishing=false;}} done{m};
    runTool("doc_apply",args);m.stats.publishMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    if(g_error){const std::string message=g_status;restoreSculptDisplay090B();if(m.savedSelection>=0&&(size_t)m.savedSelection<g_bodyIds.size())selBody=m.savedSelection;
        m.lastPublishError=message;g_error=true;g_status="Sculpt refused / nothing published / "+message;return;}
    restoreSculptDisplay090B();
    const u64 last=first+chunks-1;const Feature* made=g_doc.find(last);
    if(!made||made->type!=FeatureType::MeshEdit){g_error=true;g_status="Sculpt saved, but its result is not the expected mesh edit; inspect the history";return;}
    m.lastPublished.clear();std::string previousKey=sourceKey;
    for(size_t c=0;c<chunks;++c){const u64 id=first+c;const std::string key=sculptIdentity090B(id);m.parent[id]={key,c?id-1:source,previousKey};previousKey=key;m.lastPublished.push_back(id);}
    sculptSetTarget090B(last);m.lastPublishedStrokes=rows.size();const int body=sculptBodyOf090B(last);if(body>=0)selBody=body;
    g_status="Sculpt saved / "+std::to_string(rows.size())+(rows.size()==1?" stroke":" strokes")+(chunks>1?" in "+std::to_string(chunks)+" chained edits":"")+" / one Undo / r"+std::to_string(g_session.revision);
}
static void finishSculpt090B(){
    using namespace sculpt090b;auto& m=g_sculpt090B;
    if(m.orbiting){m.orbiting=false;g_cameraDrag.active=false;return;}
    if(!m.dragging)return;
    if(!sculptDragCurrent090B()){cancelSculptDrag090B("Stroke cancelled: the drawing changed during the stroke / nothing published");return;}
    sculptFlush090B();if(!m.dragging)return;
    std::vector<arkjson::Value> rows;
    if(m.dragBrush==kGrab){for(auto it=m.proposals.rbegin();it!=m.proposals.rend();++it)if(it->state==1){rows.push_back(it->stroke);break;}}
    else for(const auto& proposal:m.proposals)if(proposal.state==1)rows.push_back(proposal.stroke);
    const std::string refusal=m.lastRefusal;m.dragging=false;m.haveLast=false;m.cursor={};
    const size_t refused=m.dragBrush==kGrab?0:(size_t)std::count_if(m.proposals.begin(),m.proposals.end(),[](const SculptProposal090B& p){return p.state==-1;});
    if(rows.empty()){restoreSculptDisplay090B();if(m.savedSelection>=0&&(size_t)m.savedSelection<g_bodyIds.size())selBody=m.savedSelection;m.proposals.clear();sculptWorker090B().cancel();
        if(refusal.empty())g_status=m.dragBrush==kGrab?"Sculpt / a grab needs a drag / nothing published":"Sculpt / the stroke moved nothing / nothing published";
        else{g_error=true;g_status="Sculpt stroke refused / nothing published / "+refusal;}return;}
    sculptWorker090B().cancel();m.proposals.clear();
    publishSculpt090B(rows);
    if(!g_error&&refused)g_status+=" / "+std::to_string(refused)+" refused "+(refused==1?"stroke":"strokes")+" left out: "+refusal;
}
static void subdivideSculpt090B(){
    using V=arkjson::Value;auto& m=g_sculpt090B;
    if(!m.active)throw std::runtime_error("Start Sculpt on a mesh body first");if(m.dragging||m.publishing)return;
    if(sculptTargetBody090B()<0)throw std::runtime_error("The sculpt mesh is not displayed");
    sculptPrepareInput090B();const u64 source=m.feature;const std::string sourceKey=m.featureKey;const size_t triangles=m.input->triCount();
    V command=V::makeObj(),native=V::makeObj(),inputs=V::makeArr(),p=V::makeObj(),commands=V::makeArr();
    std::string base=sculptName090B();while(base.rfind("Subdivide / ",0)==0)base.erase(0,12);
    command.set("op",V::makeStr("feature.add"));command.set("type",V::makeStr("mesh_edit"));command.set("name",V::makeStr("Subdivide / "+base));
    inputs.arr.push_back(V::makeNum((double)source));command.set("inputs",inputs);
    native.set("op",V::makeStr("subdivide"));native.set("scheme",V::makeStr("midpoint"));native.set("source_topology",V::makeStr(m.topology));command.set("native",native);
    p.set("levels",V::makeStr("1"));if(m.inputExact)p.set("sample",V::makeStr("1"));command.set("p",p);commands.arr.push_back(command);
    V args=V::makeObj(),actor=V::makeObj();actor.set("kind",V::makeStr("human"));actor.set("id",V::makeStr("studio"));
    args.set("actor",actor);args.set("commands",commands);args.set("expected_revision",V::makeNum((double)g_session.revision));
    const u64 created=g_doc.nextFeatureId_;runTool("doc_apply",args);if(g_error){g_status="Subdivide refused / "+g_status;return;}
    if(const Feature* made=g_doc.find(created);made&&made->type==FeatureType::MeshEdit){m.parent[created]={sculptIdentity090B(created),source,sourceKey};sculptSetTarget090B(created);const int body=sculptBodyOf090B(created);if(body>=0)selBody=body;}
    g_status="Subdivided "+std::to_string(triangles)+" into "+std::to_string(triangles*4)+" triangles / midpoint: the surface stays where it was / one Undo";
}
static void sculptValuesDialog090B(){
    using namespace sculpt090b;auto& s=g_sculptSettings090B;const int brush=s.brush;
    std::vector<EditorField> fields{{"Brush radius / mm",drawingNumber(s.radius)},{std::string(kBrushLabels[brush])+" strength / "+unitName(brush),drawingNumber(s.strength[(size_t)brush])},
        choiceField("Falloff",s.falloff,{"smooth","linear","sharp","constant"}),choiceField("Mirror symmetry",s.symmetry<0?"off":std::string(1,"xyz"[s.symmetry]),{"off","x","y","z"}),
        {"Mirror plane origin / mm",drawingNumber(s.origin)},{"Smooth iterations / 1..16",std::to_string(s.smoothIterations)}};
    if(!editFields("Sculpt brush","Applies to the next drag. Strength is in mm for draw, inflate and crease, degrees for twist, and a share 0..1 of the full effect for grab, smooth, flatten and pinch. The mirror plane lies in the mesh coordinates.",fields))return;
    const double radius=formNumber(fields[0].value),strength=formNumber(fields[1].value),origin=formNumber(fields[4].value),iterations=formNumber(fields[5].value);
    if(!(radius>0)||radius>1e6)throw std::runtime_error("The radius must be greater than 0 and at most 1e6 mm");
    if(millimetres(brush)?(std::abs(strength)<1e-9||std::abs(strength)>1e4):brush==kTwist?(std::abs(strength)<1e-9||std::abs(strength)>360):(strength<1e-6||strength>1))
        throw std::runtime_error(std::string(kBrushLabels[brush])+" strength is outside the contract: "+(millimetres(brush)?"nonzero signed mm up to 1e4":brush==kTwist?"nonzero degrees up to 360":"a share in (0, 1]"));
    if(!std::isfinite(origin)||std::abs(origin)>1e6)throw std::runtime_error("The mirror origin must lie within 1e6 mm");
    if(iterations<1||iterations>16||iterations!=std::floor(iterations))throw std::runtime_error("Smooth iterations must be an integer in 1..16");
    const std::array<std::string,4> falloffs{"smooth","linear","sharp","constant"};if(std::find(falloffs.begin(),falloffs.end(),fields[2].value)==falloffs.end())throw std::runtime_error("Choose a listed falloff");
    s.radius=radius;s.strength[(size_t)brush]=strength;s.falloff=fields[2].value;s.symmetry=fields[3].value=="x"?0:fields[3].value=="y"?1:fields[3].value=="z"?2:-1;s.origin=origin;s.originSet=true;s.smoothIterations=(int)iterations;s.scaled=true;
    g_status="Sculpt brush / radius "+shortNumber(s.radius)+" mm / "+kBrushLabels[brush]+" "+shortNumber(strength)+" "+unitName(brush)+(s.symmetry<0?"":" / mirror "+std::string(1,"XYZ"[s.symmetry])+" at "+shortNumber(s.origin));
}
static void sculptStep090B(int id){
    using namespace sculpt090b;auto& s=g_sculptSettings090B;const int brush=s.brush;s.scaled=true;
    if(id==kRadiusDown||id==kRadiusUp){s.radius=std::clamp(roundSignificant(s.radius*(id==kRadiusUp?1.25:.8)),1e-4,1e6);g_status="Sculpt radius "+shortNumber(s.radius)+" mm";return;}
    double& value=s.strength[(size_t)brush];const double sign=value<0?-1.:1.;double next=std::abs(value)*(id==kStrengthUp?1.25:.8);
    next=millimetres(brush)?std::clamp(next,1e-4,1e4):brush==kTwist?std::clamp(next,.1,360.):std::clamp(next,.01,1.);
    value=sign*roundSignificant(next);g_status=std::string(kBrushLabels[brush])+" strength "+shortNumber(value)+" "+unitName(brush);
}
static bool sculptAction090B(int id){
    using namespace sculpt090b;if(id<kEnter||id>kExit)return false;auto& m=g_sculpt090B;auto& s=g_sculptSettings090B;
    if(id==kEnter){beginSculptMode090B();return true;}
    if(id==kExit){if(m.active)exitSculptMode090B("Sculpt closed / saved strokes remain in history");return true;}
    if(!m.active)throw std::runtime_error("Start Sculpt on a mesh body first");
    if(m.dragging)return true;
    if(m.documentEpoch!=g_objectDocumentEpoch){exitSculptMode090B("Sculpt closed / the document was replaced; nothing was published");return true;}
    g_error=false; // a refusal shown earlier is replaced by this action's own status
    if(id>=kBrush0&&id<kBrush0+8){s.brush=id-kBrush0;g_status="Sculpt brush / "+std::string(kBrushLabels[s.brush])+" / strength "+shortNumber(s.strength[(size_t)s.brush])+" "+unitName(s.brush);}
    else if(id>=kRadiusDown&&id<=kStrengthUp)sculptStep090B(id);
    else if(id==kFalloff){static const char* order[]={"smooth","linear","sharp","constant"};size_t at=0;while(at<4&&s.falloff!=order[at])++at;s.falloff=order[(at+1)%4];g_status="Sculpt falloff / "+s.falloff;}
    else if(id==kSymmetry){s.symmetry=s.symmetry>=2?-1:s.symmetry+1;
        if(s.symmetry>=0&&!s.originSet&&m.input){const AABB bounds=m.input->computeBBox();if(bounds.valid()){const Vec3 c=bounds.center();s.origin=s.symmetry==0?c.x:s.symmetry==1?c.y:c.z;}}
        g_status=s.symmetry<0?"Sculpt mirror off":"Sculpt mirror "+std::string(1,"XYZ"[s.symmetry])+" about "+shortNumber(s.origin)+" mm / Values sets the plane";}
    else if(id==kValues)sculptValuesDialog090B();
    else if(id==kSubdivide)subdivideSculpt090B();
    return true;
}
// WM_KEYDOWN while sculpting. 0: not the mode's key; 1: swallowed, nothing
// ended (Ctrl and Shift held during a drag auto-repeat here, and every other
// key waits until the drag ends); 2: the key ended a drag, an orbit or the mode,
// and the caller releases the pointer capture.
static int sculptKey090B(WPARAM key,LPARAM flags){
    auto& m=g_sculpt090B;if(!m.active)return 0;const bool repeat=(flags&(1LL<<30))!=0;
    if(m.dragging||m.orbiting){
        if(key!=VK_ESCAPE||repeat)return 1;
        if(m.orbiting){m.orbiting=false;g_cameraDrag.active=false;}else cancelSculptDrag090B("Stroke cancelled / nothing published");
        return 2;
    }
    if(key==VK_ESCAPE){if(repeat)return 1; // a held Esc that cancelled a drag does not also leave the mode
        exitSculptMode090B("Sculpt closed / saved strokes remain in history");return 2;}
    return 0;
}
static void processSculpt090B(){
    auto& m=g_sculpt090B;if(!m.active||m.publishing)return;
    if(m.documentEpoch!=g_objectDocumentEpoch){exitSculptMode090B("Sculpt closed / the document was replaced; nothing was published");return;}
    if(g_directAuthoring.active||g_cableGuide035.active||g_sketchEditing.active||g_sketchDrawing.active||g_componentMove.armed||g_componentMove.active||surfaceEditActive059()||measurementActive()||g_drawingViewport.active||g_rubber059.active||g_pickKind!=0){
        exitSculptMode090B("Sculpt closed / another tool started");return;}
    if(m.dragging){if(!sculptDragCurrent090B())cancelSculptDrag090B("Stroke cancelled: the drawing changed during the stroke / nothing published");else sculptApplyResults090B();return;}
    const int body=sculptTargetBody090B();
    if(body<0){exitSculptMode090B("Sculpt closed / its mesh is no longer displayed");return;}
    // Selecting another mesh body (for example in the model tree) sculpts it next.
    if(selBody>=0&&selBody!=body&&(size_t)selBody<g_bodyIds.size()&&!g_instanceIds[(size_t)selBody]&&displayInstance((size_t)selBody)){
        const u64 other=g_bodyIds[(size_t)selBody];
        if(sculptMayTarget090B(other)){sculptSetTarget090B(other);g_status="Sculpt "+sculptName090B();}
    }else if(selBody<0)selBody=body;
    try{sculptPrepareInput090B();}catch(const std::exception& error){exitSculptMode090B(error.what());g_error=true;}
}

static void drawSculptCursor090B(){
    using namespace sculpt090b;auto& m=g_sculpt090B;if(!m.active)return;
    if(!m.dragging)sculptUpdateCursor090B(g_pointerX,g_pointerY);
    if(!m.cursor.hit||m.cursor.body<0||(size_t)m.cursor.body>=g_instanceWorld.size())return;
    const auto& s=g_sculptSettings090B;const Mat4& world=g_instanceWorld[(size_t)m.cursor.body];
    std::vector<float> lines;auto put=[&](Vec3 p){lines.insert(lines.end(),{(float)p.x,(float)p.y,(float)p.z});};
    auto sphere=[&](Vec3 local,Vec3 normal){
        const Vec3 c=world.transformPoint(local);Vec3 n=world.transformDir(normal);n=n.len()>1e-12?n.normalized():Vec3{0,0,1};
        const double r=s.radius*world.transformDir(Vec3{1,0,0}).len();Vec3 u=std::abs(n.x)<.9?n.cross(Vec3{1,0,0}):n.cross(Vec3{0,1,0});u=u.normalized();const Vec3 v=n.cross(u);
        const Vec3 planes[3][2]={{u,v},{u,n},{v,n}};constexpr int segments=48;
        for(const auto& plane:planes)for(int k=0;k<segments;++k){const double a=2*K_PI*k/segments,b=2*K_PI*(k+1)/segments;put(c+(plane[0]*std::cos(a)+plane[1]*std::sin(a))*r);put(c+(plane[0]*std::cos(b)+plane[1]*std::sin(b))*r);}
        put(c);put(c+n*(r*.6));
    };
    sphere(m.cursor.local,m.cursor.normal);
    if(s.symmetry>=0){Vec3 mirrored=m.cursor.local,normal=m.cursor.normal;double& k=s.symmetry==0?mirrored.x:s.symmetry==1?mirrored.y:mirrored.z;k=2*s.origin-k;(s.symmetry==0?normal.x:s.symmetry==1?normal.y:normal.z)*=-1;sphere(mirrored,normal);}
    static GLuint vao=0,vbo=0;if(!vao){glGenVertexArrays(1,&vao);glGenBuffers(1,&vbo);glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,12,nullptr);glBindVertexArray(0);}
    glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(lines.size()*sizeof(float)),lines.data(),GL_DYNAMIC_DRAW);
    glViewport(viewX,winH-viewY-viewH,viewW,viewH);glDisable(GL_DEPTH_TEST);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glUseProgram(pSketch);
    const auto matrix=cameraProjection()*cameraView();float vp[16];for(int i=0;i<16;++i)vp[i]=(float)matrix.m[i];glUniformMatrix4fv(UNIFORM_ONCE_090B(pSketch,"vp"),1,GL_FALSE,vp);
    // Teal for the brush, blue while Shift smooths, amber while Ctrl inverts.
    const bool shift=(GetKeyState(VK_SHIFT)&0x8000)!=0,control=(GetKeyState(VK_CONTROL)&0x8000)!=0;const int brush=m.dragging?m.dragBrush:s.brush;
    float r=.13f,g=.9f,b=.87f;if(shift&&brush!=kGrab){r=.45f;g=.66f;b=1.f;}else if(control&&(brush==kDraw||brush==kInflate||brush==kCrease)){r=1.f;g=.72f;b=.25f;}
    const GLsizei perSphere=(GLsizei)(3*48*2+2);const int spheres=s.symmetry>=0?2:1;
    for(int i=0;i<spheres;++i){const GLint first=i*perSphere;const float alpha=i?.45f:1.f;
        glLineWidth(2.f);glUniform4f(UNIFORM_ONCE_090B(pSketch,"tint"),r,g,b,.95f*alpha);glDrawArrays(GL_LINES,first,48*2);
        glLineWidth(1.f);glUniform4f(UNIFORM_ONCE_090B(pSketch,"tint"),r,g,b,.38f*alpha);glDrawArrays(GL_LINES,first+48*2,48*4);
        glUniform4f(UNIFORM_ONCE_090B(pSketch,"tint"),r,g,b,.8f*alpha);glDrawArrays(GL_LINES,first+48*6,2);}
    glBindVertexArray(0);glViewport(0,0,winW,winH);
}
template<class Rect,class Button>static void drawSculptPanel090B(Rect rect,Button button){
    using namespace sculpt090b;const auto& m=g_sculpt090B;if(!m.active)return;const auto& s=g_sculptSettings090B;
    // Keep clear of the "Inspect failed operation" button a refusal shows at the top right.
    const float besideCube=g_showViewCube?(float)(g_cubeX+g_cubeS+16):(float)viewX+12;float right=(float)(viewX+viewW)-12;
    if(right-222-besideCube>=560)right-=210;
    float x=besideCube,y=(float)viewY+12,w=std::min(760.f,right-besideCube);
    if(w<560){x=(float)viewX+12;y=g_showViewCube?(float)(g_cubeY+g_cubeS+10):(float)viewY+12;w=std::min(760.f,(float)viewW-24);}
    const float h=106;const size_t zoneStart=g_zones.size();
    rect(x+2,y+4,w,h,8,0,0,0,.22f,0,0,0,0,0);rect(x,y,w,h,8,.077f,.08f,.087f,.97f,.463f,.483f,.522f,1,1);
    const Feature* feature=g_doc.find(m.feature);const size_t triangles=m.input?m.input->triCount():0;
    std::string title="SCULPT / "+(feature?feature->name:std::string("mesh"))+(triangles?" / "+std::to_string(triangles)+" triangles":"")+(m.inputExact?" / sampled from exact":"");
    ::textOut(fitText(title,.6f,w-20),x+10,y+7,.6f,.65f,.97f,.9f);
    const float gap=6,bw=(w-20-7*gap)/8;
    for(int i=0;i<8;++i)button(fitText(kBrushLabels[i],.76f,bw-8).c_str(),x+10+i*(bw+gap),y+30,bw,kBrush0+i,false,s.brush==i);
    const int brush=s.brush;const std::string strength=(millimetres(brush)?"Strength ":brush==kTwist?"Twist ":"Strength ")+shortNumber(s.strength[(size_t)brush])+(millimetres(brush)?" mm":brush==kTwist?" deg":"");
    const std::string mirror=s.symmetry<0?"Mirror off":"Mirror "+std::string(1,"XYZ"[s.symmetry])+" "+shortNumber(s.origin);
    struct Item{std::string label;int id;float weight;};const Item items[]={{"-",kRadiusDown,0},{"Radius "+shortNumber(s.radius)+" mm",kValues,1.35f},{"+",kRadiusUp,0},{"-",kStrengthDown,0},{strength,kValues,1.45f},{"+",kStrengthUp,0},{"Falloff "+s.falloff,kFalloff,1.15f},{mirror,kSymmetry,1.05f},{"Subdivide",kSubdivide,1.f}};
    float weights=0;for(const auto& item:items)weights+=item.weight;const float stepWidth=28,unit=std::max(10.f,(w-20-4*stepWidth-8*gap)/weights);float cx=x+10;
    for(const auto& item:items){const float iw=item.weight>0?unit*item.weight:stepWidth;button(fitText(item.label,.76f,iw-8).c_str(),cx,y+68,iw,item.id,false,false);cx+=iw+gap;}
    g_zones.push_back({x,y,w,h,0});std::rotate(g_zones.begin(),g_zones.begin()+(std::ptrdiff_t)zoneStart,g_zones.end());
}
