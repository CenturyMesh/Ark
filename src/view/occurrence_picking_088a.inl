static ark::studio::OccurrencePickIndex g_occurrencePickIndex;
static bool g_occurrencePickTopologyDirty=true, g_occurrencePickPoseDirty=true, g_occurrencePickUnavailable=false;
static std::vector<size_t> g_occurrencePickCandidates;
struct PickPose088 {Mat4 world;AABB local;bool dynamic=false;};
static std::vector<PickPose088> g_pickPoses088;
static size_t g_pickChanged088=0;

static void resetOccurrencePicking() {
    g_occurrencePickIndex={};
    g_occurrencePickCandidates=std::vector<size_t>{};
    g_pickPoses088=std::vector<PickPose088>{};
    g_occurrencePickUnavailable=false;g_occurrencePickTopologyDirty=true;
    g_occurrencePickPoseDirty=true;
}

static const std::vector<size_t>* indexedOccurrenceCandidates(const Ray& ray) {
    // Tiny mechanisms have little to reject and change pose on every gesture.
    if(g_bodyIds.size()<32) return nullptr;
    if(g_occurrencePickPoseDirty) {
        g_pickPoses088.resize(g_bodyIds.size());
        g_pickChanged088=0;
        g_occurrencePickIndex.update(g_bodyIds.size(),g_occurrencePickTopologyDirty,[](size_t i,const AABB& previous){
            auto& memo=g_pickPoses088[i];
            const auto& world=g_instanceWorld[i];const auto& local=g_reports[g_instancePart[i]].bounds;
            if(g_occurrencePickTopologyDirty)memo.dynamic=g_sourceViews.count(g_bodyIds[i])||g_notchViews.count(g_bodyIds[i]);
            // These moving presentations cast their segment meshes separately.
            if(memo.dynamic)return AABB{};
            if(!g_occurrencePickTopologyDirty &&
               std::equal(world.m,world.m+16,memo.world.m) && ark::studio::OccurrencePickIndex::equalBounds(local,memo.local))return previous;
            memo.world=world;memo.local=local;++g_pickChanged088;
            return ark::studio::OccurrencePickIndex::worldBounds(local,world);
        });
        g_occurrencePickTopologyDirty=g_occurrencePickPoseDirty=false;
    }
    g_occurrencePickIndex.query(ray,g_occurrencePickCandidates);
    return &g_occurrencePickCandidates;
}
static const std::vector<size_t>* occurrenceCandidates(const Ray& ray) {
    if(g_occurrencePickUnavailable)return nullptr;
    try{return indexedOccurrenceCandidates(ray);}
    catch(const std::bad_alloc&){
        // The narrow phase is independently usable, including after releasing
        // a partially allocated broad phase. Retry after the next scene change.
        resetOccurrencePicking();g_occurrencePickUnavailable=true;return nullptr;
    }
}
