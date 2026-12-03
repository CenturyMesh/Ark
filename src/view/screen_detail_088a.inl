#include <utility>

// Optional raster representations. A job owns an immutable evaluated body;
// neither that job nor its result can modify document geometry or pick spans.
struct ScreenDetailPart088 {
    std::weak_ptr<const Body> source;
    bool analytic=false;
    double deviation=0, screenError=0, radius=0;
    Vec3 centre;
    u64 feature=0;
    unsigned level=1, wanted=1, failed=0;
    size_t bytes=0,cpuBytes=0;
    std::uint64_t baseGpu=0,detailSerial=0;
    std::unique_ptr<Mesh> highlightMesh;
    GPUMesh gpu;
};
struct ScreenDetailJob088 {
    size_t part=0; unsigned level=1;
    std::uint64_t epoch=0, baseGpu=0;
    std::shared_ptr<std::atomic_bool> cancelled;
    std::future<Mesh> result;
};
static std::vector<ScreenDetailPart088> g_screenParts088;
static std::vector<size_t> g_curvedParts088;
static std::optional<ScreenDetailJob088> g_screenJob088;
static std::uint64_t g_screenEpoch088=0;
static size_t g_screenBytes088=0,g_screenCpuBytes088=0;
static u64 g_screenDetailSerial088=0;
static std::chrono::steady_clock::time_point g_lastDetailMotion088;
static std::string g_detailFailure088;

static void screenDetailPoseChanged088(){
    g_lastDetailMotion088=std::chrono::steady_clock::now();
}

static void resetScreenDetail088() {
    ++g_screenEpoch088;screenDetailPoseChanged088();g_detailFailure088.clear();
    if(g_screenJob088)g_screenJob088->cancelled->store(true);
}

static void stopScreenDetailWorker088() {
    if(!g_screenJob088)return;
    g_screenJob088->cancelled->store(true);
    g_screenJob088->result.wait();g_screenJob088.reset();
}

static void releaseScreenPart088(ScreenDetailPart088& part){
    if(!part.gpu.vao)return;
    releaseMesh(part.gpu);part.highlightMesh.reset();
    g_screenBytes088-=part.bytes;g_screenCpuBytes088-=part.cpuBytes;
    part.bytes=0;part.cpuBytes=0;part.level=1;part.detailSerial=0;
}

static void collectScreenDetailSources088() {
    // A joint release can rebuild the scene while retaining every immutable
    // body. Transfer its already-displayed detail with the original GL handle.
    auto previous=std::move(g_screenParts088);
    auto previousCurves=std::move(g_curvedParts088);
    g_screenParts088.clear();g_curvedParts088.clear();
    struct ReleaseStale {
        std::vector<ScreenDetailPart088>& previous;
        ~ReleaseStale(){for(auto& part:previous)releaseScreenPart088(part);}
    } release{previous};
    if(g_scenePartCache.empty())return;
    std::unordered_map<u64,size_t> retained;
    for(size_t i:previousCurves)if(previous[i].gpu.vao)retained.emplace(previous[i].feature,i);
    std::unordered_set<u64> cables;
    for(const auto& feature:g_doc.features)if(feature.type==FeatureType::CableRoute)cables.insert(feature.id);
    g_screenParts088.resize(g_scenePartCache.size());
    for(size_t p=0;p<g_scenePartCache.size();++p){
        const auto body=g_scenePartCache[p].body.lock();
        if(!body || cables.count(g_scenePartCache[p].feature))continue;
        if(g_scenePartCache[p].nativeOwner.lock()!=body->nativeData.weakOwner().lock())continue;
        const bool analytic=curvedDisplayRecipe(*body);
        const auto tris=g_cpuMeshes[p].triCount();
        // Very large sheets and already dense bodies retain their producer's
        // representation. Plane boxes and unowned/imported triangle meshes
        // need no curved refinement.
        if(!analytic && (!body->nativeData.ownerIdentity() || tris<32 || tris>40000))continue;
        const double diagonal=g_reports[p].bounds.diagonal();
        if(!std::isfinite(diagonal)||diagonal<=0)continue;
        auto& item=g_screenParts088[p];
        item.source=body;item.analytic=analytic;item.baseGpu=g_meshes[p].serial;
        item.centre=g_reports[p].bounds.center();item.radius=diagonal*.5;item.feature=g_scenePartCache[p].feature;
        if(auto it=retained.find(item.feature);it!=retained.end()){
            auto& old=previous[it->second];
            if(old.baseGpu==item.baseGpu && old.source.lock()==body){
                item.gpu=std::exchange(old.gpu,GPUMesh{});
                item.level=old.level;item.wanted=old.wanted;item.bytes=old.bytes;
                item.highlightMesh=std::move(old.highlightMesh);item.cpuBytes=old.cpuBytes;item.detailSerial=old.detailSerial;
            }
        }
        if(analytic){
            const double radius=body->kind=="sphere"||body->kind=="cylinder"?body->pd1.x:diagonal*.5;
            item.deviation=radius*(1.-std::cos(K_PI/48.));
        }else item.deviation=diagonal<=250?.025:std::clamp(diagonal*1e-4,.025,.5);
        g_curvedParts088.push_back(p);
    }
}

static void bindScreenDetail088() {
    try{collectScreenDetailSources088();}
    catch(const std::bad_alloc&){
        // Quality caching is optional. A source retained for editing remains
        // available through its canonical GPU representation when RAM is tight.
        for(auto& part:g_screenParts088)releaseScreenPart088(part);
        g_screenParts088=std::vector<ScreenDetailPart088>{};g_curvedParts088=std::vector<size_t>{};
    }
}

static void queueScreenDetail088(size_t p) {
    auto& part=g_screenParts088[p];
    const auto body=part.source.lock();
    if(!body){part.failed=part.wanted;return;}
    const auto cancel=std::make_shared<std::atomic_bool>(false);
    const auto level=part.wanted;
    auto task=std::make_shared<std::packaged_task<Mesh()>>([body,cancel,level,analytic=part.analytic]{
        if(cancel->load())return Mesh{};
        if(analytic)return refinedAnalyticDisplayMesh(*body,level);
        NativeRequestControlScope control([cancel]{return cancel->load();},nativeRequestLimitMs());
        const int before=setNativeThreadBudget(1);
        struct Restore {int before;~Restore(){setNativeThreadBudget(before);}} restore{before};
        using V=arkjson::Value;
        V request=V::makeObj();
        request.set("operation",V::makeStr("display_tessellate"));
        const auto* encoded=body->nativeData.find("brep_base64");
        if(!encoded || encoded->t!=V::Str || encoded->str.empty() || encoded->str.size()>8*1024*1024)
            throw std::runtime_error("Screen detail requires an eligible exact B-rep");
        request.set("brep_base64",*encoded);
        request.set("level",V::makeNum(level));
        return nativeDisplayTessellation(request).displayMesh();
    });
    auto result=task->get_future();
    ThreadPool::get().submit([task]{(*task)();});
    g_screenJob088.emplace(ScreenDetailJob088{p,level,g_screenEpoch088,g_meshes[p].serial,cancel,std::move(result)});
}

static void applyReadyScreenDetail088(bool allowUpload,size_t budget) {
    if(!g_screenJob088 || g_screenJob088->result.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    auto& job=*g_screenJob088;
    if(job.epoch!=g_screenEpoch088 || job.part>=g_screenParts088.size() ||
       job.baseGpu!=g_meshes[job.part].serial || job.cancelled->load()){
        g_screenJob088.reset();return;
    }
    if(!allowUpload)return;
    auto& part=g_screenParts088[job.part];
    try{
        Mesh mesh=job.result.get();
        const size_t bytes=mesh.vertCount()*sizeof(PackedDisplayVertex056)+mesh.idx.size()*sizeof(u32);
        const size_t cpuBytes=sizeof(Mesh)+mesh.pos.capacity()*sizeof(float)+mesh.idx.capacity()*sizeof(u32);
        auto required=[&]{return g_screenBytes088-part.bytes+g_screenCpuBytes088-part.cpuBytes+bytes+cpuBytes;};
        if(job.level==part.wanted && mesh.triCount()>g_cpuMeshes[job.part].triCount() && bytes+cpuBytes<=budget){
            // Preserve currently visible refinements before reclaiming details
            // that a more distant camera no longer needs.
            for(size_t p:g_curvedParts088){
                if(required()<=budget)break;
                auto& idle=g_screenParts088[p];
                if(p!=job.part && idle.gpu.vao && idle.wanted==1){
                    releaseScreenPart088(idle);
                }
            }
            if(required()<=budget){
                auto highlight=std::make_unique<Mesh>();
                const auto priorError=g_displayMeshAllocationError078;
                const bool ready=uploadMesh(part.gpu,mesh,MeshUploadUse::ScreenDetail);
                g_displayMeshAllocationError078=priorError;
                if(ready){
                    g_screenBytes088=g_screenBytes088-part.bytes+bytes;
                    g_screenCpuBytes088=g_screenCpuBytes088-part.cpuBytes+cpuBytes;
                    highlight->pos=std::move(mesh.pos);highlight->idx=std::move(mesh.idx);
                    part.highlightMesh=std::move(highlight);part.cpuBytes=cpuBytes;part.detailSerial=++g_screenDetailSerial088;
                    part.bytes=bytes;part.level=job.level;
                }
            }
        }
        if(job.level==part.wanted && part.level!=job.level){
            part.failed=job.level;
            g_detailFailure088="Finer mesh was unchanged or exceeded the display allowance";
        }
    }catch(const std::exception& error){part.failed=job.level;g_detailFailure088=error.what();}
    g_screenJob088.reset();
}

static void updateScreenDetail088(SurfaceFrame& frame,const Vec3& eye) {
    if(g_curvedParts088.empty()){
        applyReadyScreenDetail088(false,0);return;
    }
    if(g_screenParts088.size()!=frame.parts.size() || sectionActive062() || wireframe || g_pickKind!=0 || !g_picked.empty() ||
       !g_doc.stamps.empty() || g_pathTracing || g_preparingEdit)return;
    auto bindAvailable=[&]{
        for(size_t p:g_curvedParts088){
            const auto& part=g_screenParts088[p];
            const auto* feature=frame.parts[p].feature;
            if(part.wanted>1 && part.gpu.vao && part.baseGpu==g_meshes[p].serial && !part.source.expired() && feature && feature->faceAppearances.empty()){
                frame.parts[p].detail=&part.gpu;
                frame.parts[p].highlightMesh=part.highlightMesh.get();frame.parts[p].highlightSerial=part.detailSerial;
            }
        }
    };
    const bool moving=g_cameraDrag.active || g_componentMove.dragging || g_motionPlaying || g_bakedMotions.playing ||
        g_allSheetsPlaying || g_foldPlaying || g_suspSpinPlaying || g_explode.animating ||
        std::abs(yaw-tYaw)>1e-6 || std::abs(pitch-tPitch)>1e-6 || std::abs(dist-tDist)>1e-6*std::max(1.,dist);
    const auto now=std::chrono::steady_clock::now();
    if(moving){
        g_lastDetailMotion088=now;
        if(g_screenJob088 && g_screenJob088->result.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
            g_screenJob088->cancelled->store(true);
    }
    // Interaction uses its current buffers immediately. Defer CPU meshing,
    // cache eviction and GL uploads until the pointer and camera have settled.
    if(moving || now-g_lastDetailMotion088<std::chrono::milliseconds(100)){
        bindAvailable();return;
    }
    const auto basis=cameraFrame(yaw,pitch,cameraRoll);
    const double tanHalf=std::tan(35.*K_PI/360.);
    const double focal=std::max(viewH,1)/(2.*tanHalf);
    const double aspect=static_cast<double>(viewW)/std::max(1,viewH);
    for(size_t p:g_curvedParts088)g_screenParts088[p].screenError=0;
    auto project=[&](size_t i){
        const auto p=g_instancePart[i];
        auto& part=g_screenParts088[p];
        if(part.deviation<=0 || part.baseGpu!=g_meshes[p].serial || (frame.parts[p].feature && !frame.parts[p].feature->faceAppearances.empty()))return;
        const auto& m=g_instanceWorld[i];
        const Vec3 delta=m.transformPoint(part.centre)-eye;
        const double scale=std::sqrt(std::max({m.transformDir({1,0,0}).lensq(),m.transformDir({0,1,0}).lensq(),m.transformDir({0,0,1}).lensq()}));
        const double radius=part.radius*scale;
        const double depth=-delta.dot(basis.outward);
        const double plane=g_cameraOrtho?dist:depth+radius;
        const double height=g_cameraOrtho?std::max(2.,dist*tanHalf):plane*tanHalf;
        if(depth+radius<=0 || std::abs(delta.dot(basis.right))>height*aspect+radius ||
                              std::abs(delta.dot(basis.up))>height+radius)return;
        const double pixels=g_cameraOrtho?std::max(viewH,1)/(2.*height):focal/std::max(.05,depth-radius);
        part.screenError=std::max(part.screenError,part.deviation*scale*pixels);
    };
    for(size_t i:frame.opaque)project(i);
    for(size_t i:frame.transparent)project(i);
    size_t next=SIZE_MAX;
    for(size_t p:g_curvedParts088){
        auto& part=g_screenParts088[p];
        const unsigned prior=part.wanted;
        part.wanted=part.screenError>(prior==4?1.8:2.6)?4:part.screenError>(prior>1?.42:.65)?2:1;
        if(part.wanted!=prior)part.failed=0;
        if(part.wanted>part.level && part.failed!=part.wanted &&
           (next==SIZE_MAX || part.screenError>g_screenParts088[next].screenError))next=p;
    }
    const size_t budget=std::min<size_t>(32*1024*1024,displayMeshBudget070());
    if(g_screenBytes088+g_screenCpuBytes088>budget){
        for(size_t p:g_curvedParts088){
            auto& part=g_screenParts088[p];
            releaseScreenPart088(part);
            if(g_screenBytes088+g_screenCpuBytes088<=budget)break;
        }
    }
    applyReadyScreenDetail088(true,budget);
    if(budget && !g_screenJob088 && next!=SIZE_MAX && g_screenParts088[next].level<g_screenParts088[next].wanted &&
       g_screenParts088[next].failed!=g_screenParts088[next].wanted){
        try{queueScreenDetail088(next);}
        catch(const std::exception&){g_screenParts088[next].failed=g_screenParts088[next].wanted;}
    }
    bindAvailable();
}
