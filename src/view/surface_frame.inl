// Per view: material edits and transient placement changes are visible on the
// very next draw. Pointers stay on the UI thread for this render only.
struct SurfaceFrame {
    struct Part { const Feature* feature=nullptr; Appearance appearance; const GPUMesh* detail=nullptr; const Mesh* highlightMesh=nullptr; u64 highlightSerial=0; };
    std::vector<Part> parts;
    std::vector<size_t> opaque, transparent;

    explicit SurfaceFrame(const Vec3& eye) : parts(g_meshes.size()) {
        std::unordered_map<u64, size_t> byFeature;
        for (size_t i=0; i<g_bodyIds.size(); ++i) byFeature.emplace(g_bodyIds[i], g_instancePart[i]);
        for (const auto& feature : g_doc.features) {
            auto it = byFeature.find(feature.id);
            if (it != byFeature.end()) parts[it->second] = {&feature, resolvedAppearance(g_doc,feature)};
        }
        for (size_t i=0; i<g_bodyIds.size(); ++i) {
            if (!displayInstance(i)) continue;
            (parts[g_instancePart[i]].appearance.opacity < .999 ? transparent : opaque).push_back(i);
        }
        if (transparent.size() < 2) return;
        std::vector<double> distances(g_bodyIds.size());
        for (size_t i : transparent)
            distances[i]=(g_reports[g_instancePart[i]].bounds.transformed(g_instanceWorld[i]).center()-eye).lensq();
        std::stable_sort(transparent.begin(),transparent.end(),[&](size_t a,size_t b){return distances[a]>distances[b];});
    }
};

// Batch only consecutive occurrences of the same ordinary solid. Keeping order
// preserves coincident-depth behavior and leaves individual face/selection passes intact.
static bool ordinarySurfaceMesh(const Feature* feature) {
    return !feature || (feature->type!=FeatureType::SourceTube && feature->type!=FeatureType::NotchedTube &&
                        feature->type!=FeatureType::Suspension);
}

static size_t drawSurfaceInstances(const std::vector<size_t>& order, size_t first, const Feature* feature, const GPUMesh& mesh, bool geometry,const ShadowDepthProgram088* shadow=nullptr) {
    constexpr size_t capacity=32; // Matches VS_GEOM, below the OpenGL 3.3 minimum uniform capacity.
    if (!glDrawElementsInstanced || sectionActive062() || first+1>=order.size()) return 0;
    const auto part=g_instancePart[order[first]];
    if (g_instancePart[order[first+1]]!=part || !mesh.count) return 0;
    if (!ordinarySurfaceMesh(feature)) return 0;
    auto highlighted=[&](size_t i){return static_cast<int>(i)==selBody || static_cast<int>(i)==hoverBody;};
    if (!geometry && (highlighted(order[first]) || highlighted(order[first+1]))) return 0;
    GLfloat matrices[capacity*16];
    size_t count=0;
    while (count<capacity && first+count<order.size() && g_instancePart[order[first+count]]==part) {
        if (!geometry && highlighted(order[first+count])) break;
        const auto& transform=g_instanceWorld[order[first+count]];
        for (size_t k=0;k<16;++k) matrices[count*16+k]=static_cast<GLfloat>(transform.m[k]);
        ++count;
    }
    const bool hard=feature && (feature->type==FeatureType::Extrude || feature->type==FeatureType::SketchCut);
    if(!shadow)glUniform1f(geometry ? guHard : suHard,hard && !wireframe ? 1.f : 0.f);
    if(!geometry)glUniform1f(suSel,0.f);
    const auto instanced=shadow ? shadow->instanced : geometry ? guInstanced : suInstanced;
    // 090B: drawSurfaces sets the fill mode and the zero outline once per pass; batches are never drawn in wireframe.
    glUniform1i(instanced,1);
    glUniformMatrix4fv(shadow ? shadow->models : geometry ? guModels : suModels,static_cast<GLsizei>(count),GL_FALSE,matrices);
    glBindVertexArray(mesh.vao);
    glDrawElementsInstanced(GL_TRIANGLES,mesh.count*3,GL_UNSIGNED_INT,nullptr,static_cast<GLsizei>(count));
    glUniform1i(instanced,0);
    return count;
}
