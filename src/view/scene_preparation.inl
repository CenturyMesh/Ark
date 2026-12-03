struct PreparedSceneMesh {
    Mesh mesh;
    PartPick pick;
    MeshReport report;
    MeshBVH bvh;

    PreparedSceneMesh(const Body& body, const TessOptions& options)
        : mesh(body.tessellate(options)), pick(partPickFrom(body)), report(analyzeMesh(mesh)), bvh(mesh) {}
};

struct SceneDefinitionPlan {
    size_t prior;
    bool stable;
    bool reuse;
    std::unique_ptr<PreparedSceneMesh> prepared;
};

// Prepare CPU-only data before transferring any ownership out of the live scene.
// Special presentations still build on the GL owner thread in placement order.
static auto prepareSceneDefinitions(const std::vector<AssemblyPlacement>& placements,
                                    const std::unordered_map<u64, const Body*>& bodies) {
    std::unordered_map<u64, size_t> previous;
    for (size_t i = 0; i < g_scenePartCache.size(); ++i) previous.emplace(g_scenePartCache[i].feature, i);
    std::unordered_map<u64, SceneDefinitionPlan> plans;
    struct Job { const Body* body; SceneDefinitionPlan* plan; std::exception_ptr error; };
    std::vector<Job> jobs;
    for (const auto& placement : placements) {
        if (!placement.visible || plans.count(placement.feature)) continue;
        const auto found = bodies.find(placement.feature);
        if (found == bodies.end()) continue;
        const Body& body = *found->second;
        const auto* source = g_doc.find(body.id);
        const bool stable = source && source->type != FeatureType::SheetMetal && source->type != FeatureType::SourceSheet &&
            source->type != FeatureType::Suspension && source->type != FeatureType::NotchedTube &&
            source->type != FeatureType::SourceTube && source->type != FeatureType::Tube;
        auto it = previous.find(body.id);
        const size_t prior = it == previous.end() ? g_scenePartCache.size() : it->second;
        const auto evaluated = g_doc.evaluationCache.find(body.id);
        // A read may promote an analytic body without replacing its evaluation owner.
        const bool reuse = stable && g_sceneReuseEnabled && evaluated != g_doc.evaluationCache.end() &&
            prior < g_scenePartCache.size() && prior < g_cpuMeshes.size() && prior < g_partPicks.size() && prior < g_reports.size() &&
            prior < g_bvhs.size() && prior < g_meshes.size() && prior < g_edgeLines.size() &&
            g_scenePartCache[prior].body.lock() == evaluated->second.body &&
            g_scenePartCache[prior].gpuSerial == g_meshes[prior].serial &&
            g_scenePartCache[prior].hadNativeOwner == (body.nativeData.ownerIdentity() != nullptr) &&
            g_scenePartCache[prior].nativeOwner.lock() == body.nativeData.weakOwner().lock();
        auto entry = plans.emplace(body.id, SceneDefinitionPlan{prior, stable, reuse, {}}).first;
        if (stable && !reuse) jobs.push_back({&body, &entry->second, {}});
    }
    if (jobs.size() < 2) return plans;
    const auto policy = selectResourcePolicy071D(probeResourceHardware071D(), resourceOverrides071D(), jobs.size(), 0, jobs.size());
    if (policy.featureWorkers < 2) return plans;
    const auto options = g_doc.tessOpt;
    const i64 grain = 1 + (static_cast<i64>(jobs.size()) - 1) / policy.featureWorkers;
    parallel_for(0, static_cast<i64>(jobs.size()), grain, [&](i64 begin, i64 end) {
        for (auto i = begin; i < end; ++i) {
            auto& job = jobs[static_cast<size_t>(i)];
            try { job.plan->prepared = std::make_unique<PreparedSceneMesh>(*job.body, options); }
            catch (...) { job.error = std::current_exception(); }
        }
    });
    for (const auto& job : jobs) if (job.error) std::rethrow_exception(job.error);
    return plans;
}
