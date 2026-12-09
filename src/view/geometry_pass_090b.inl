// 090B: a depth-only (key light) or depth/normal pass as data: the target, the GL
// state the pass inherits, its program uniforms and every draw in order. The
// issue below makes from it the calls drawSurfaces made for these passes, so a
// record bitwise equal to the one that last filled a retained texture redraws
// that texture texel for texel; the clear and the draws are then skipped.
// A display array never changes under its serial: uploadMesh builds new arrays
// (cache hits renumber), the live cable stream renumbers after each write and
// screen detail renumbers each upload. A drawn array without a serial is never
// retained. Callers set blending, depth test/function and viewport explicitly;
// depth writes, scissor and culling are inherited and recorded here.
struct GeometryDraw090B {GLuint vao=0;GLsizei elements=0,instances=0;std::uint32_t hard=0;std::uint64_t content=0;size_t matrix=0;};
struct GeometryPass090B {
    GLuint program=0;GLfloat view[16]{},proj[16]{},depthFar=0,ortho=0;bool offset=false,retainable=false;
    std::vector<std::uint64_t> state;std::vector<GeometryDraw090B> draws;std::vector<GLfloat> matrices;
    bool sameAs(const GeometryPass090B& other) const {
        if(!retainable||!other.retainable||program!=other.program||offset!=other.offset||state!=other.state||
           draws.size()!=other.draws.size()||matrices.size()!=other.matrices.size())return false;
        if(std::memcmp(view,other.view,sizeof view)||std::memcmp(proj,other.proj,sizeof proj)||
           std::memcmp(&depthFar,&other.depthFar,sizeof depthFar)||std::memcmp(&ortho,&other.ortho,sizeof ortho))return false;
        for(size_t k=0;k<draws.size();++k){const auto& a=draws[k];const auto& b=other.draws[k];
            if(a.vao!=b.vao||a.elements!=b.elements||a.instances!=b.instances||a.hard!=b.hard||a.content!=b.content||a.matrix!=b.matrix)return false;}
        return matrices.empty()||!std::memcmp(matrices.data(),other.matrices.data(),matrices.size()*sizeof(GLfloat));
    }
};
static std::uint32_t floatBits090B(float value){std::uint32_t bits;std::memcpy(&bits,&value,sizeof bits);return bits;}

// The opaque geometry branches of drawSurfaces (geometry=true, no overlay), in
// the same order and with the same CPU side effects (hinge uploads, emission owner).
static void recordGeometryPass090B(const SurfaceFrame& frame,const Mat4& view,const Mat4& proj,const ShadowDepthProgram088* shadow,GeometryPass090B& pass){
    pass.state.clear();pass.draws.clear();pass.matrices.clear();pass.retainable=true;
    pass.program=shadow?shadow->id:pGeom;pass.offset=!wireframe;
    for(int i=0;i<16;++i){pass.view[i]=static_cast<GLfloat>(view.m[i]);pass.proj[i]=static_cast<GLfloat>(proj.m[i]);}
    pass.depthFar=shadow?0.f:(float)g_projectionFar;pass.ortho=shadow?0.f:g_cameraOrtho?1.f:0.f;
    GLint viewport[4]{},framebuffer=0;GLboolean depthWrite=GL_FALSE;
    glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(0x8CA6 /* DRAW_FRAMEBUFFER_BINDING */,&framebuffer);glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);
    pass.state.push_back(static_cast<std::uint32_t>(framebuffer));for(GLint value:viewport)pass.state.push_back(static_cast<std::uint32_t>(value));
    pass.state.push_back(depthWrite?1:0);
    if(glIsEnabled(GL_SCISSOR_TEST)){GLint box[4]{};glGetIntegerv(GL_SCISSOR_BOX,box);pass.state.push_back(1);for(GLint value:box)pass.state.push_back(static_cast<std::uint32_t>(value));}
    else pass.state.push_back(0);
    if(glIsEnabled(GL_CULL_FACE)){GLint mode=0;glGetIntegerv(GL_CULL_FACE_MODE,&mode);pass.state.push_back(1);pass.state.push_back(static_cast<std::uint32_t>(mode));}
    else pass.state.push_back(0);
    float hard=0.f;
    auto add=[&](const GPUMesh& mesh,std::uint64_t content){
        if(mesh.count&&!content)pass.retainable=false;
        pass.draws.push_back({mesh.vao,static_cast<GLsizei>(mesh.count*3),0,floatBits090B(hard),content,pass.matrices.size()});
    };
    auto matrix=[&](const Mat4& world){for(int k=0;k<16;++k)pass.matrices.push_back(static_cast<GLfloat>(world.m[k]));};
    auto single=[&](const GPUMesh& mesh,const Mat4& world){add(mesh,mesh.serial);matrix(world);};
    const auto& order=frame.opaque;
    for(size_t position=0;position<order.size();++position){
        const size_t i=order[position],definition=g_instancePart[i];
        const auto& partMaterial=frame.parts[definition];
        const Feature* feature=partMaterial.feature;
        const GPUMesh& drawing=partMaterial.detail?*partMaterial.detail:g_meshes[definition];
        const std::uint64_t drawingContent=partMaterial.detail?(partMaterial.highlightSerial?(1ull<<63)|partMaterial.highlightSerial:0):drawing.serial;
        // drawSurfaceInstances: consecutive occurrences of one ordinary solid.
        if(glDrawElementsInstanced&&!sectionActive062()&&position+1<order.size()&&g_instancePart[order[position+1]]==definition&&drawing.count&&ordinarySurfaceMesh(feature)){
            hard=feature&&(feature->type==FeatureType::Extrude||feature->type==FeatureType::SketchCut)&&!wireframe?1.f:0.f;
            add(drawing,drawingContent);size_t count=0;
            while(count<32&&position+count<order.size()&&g_instancePart[order[position+count]]==definition){matrix(g_instanceWorld[order[position+count]]);++count;}
            pass.draws.back().instances=static_cast<GLsizei>(count);position+=count-1;continue;
        }
        g_mediaEmissionFeature=g_bodyIds[i];
        if(sectionActive062()){
            auto found=g_section062.parts.find(i);if(found==g_section062.parts.end())continue;auto& p=found->second;
            hard=0.f;if(p.gpu.count)single(p.gpu,Mat4::identity());
            continue;
        }
        if(feature&&feature->type==FeatureType::SourceTube){
            auto& cache=g_sourceViews.at(feature->id);auto matrices=displayedSourceTransforms(i);double progress=(int)i==selBody?g_foldProgress:0.;updateSourceHinges(cache,progress);
            hard=0.f;
            for(size_t k=0;k<cache.preview.rigid.size();++k)if(cache.rigidGpu[k].count)single(cache.rigidGpu[k],g_instanceWorld[i]*matrices[k]);
            for(size_t k=0;k<cache.preview.bends.size();++k){const GPUMesh& mesh=progress>0?cache.hingeGpu[k]:cache.flatHingeGpu[k];if(mesh.count)single(mesh,g_instanceWorld[i]*matrices[k]);}
            continue;
        }
        if(feature&&feature->type==FeatureType::NotchedTube){
            auto& cache=g_notchViews.at(feature->id);auto transforms=displayedNotchTransforms(i);
            hard=wireframe?0.f:1.f;
            for(size_t segment=0;segment<transforms.size();++segment)single(cache.gpu[segment],g_instanceWorld[i]*transforms[segment]);
            continue;
        }
        if(feature&&feature->type==FeatureType::Suspension){
            auto found=g_suspViews.find(feature->id);if(found==g_suspViews.end())continue;
            hard=0.f;auto& cache=found->second;
            for(size_t part=0;part<cache.preview.parts.size()&&part<cache.gpu.size();++part)single(cache.gpu[part],g_instanceWorld[i]*cache.preview.parts[part].pose);
            continue;
        }
        hard=feature&&(feature->type==FeatureType::Extrude||feature->type==FeatureType::SketchCut)&&!wireframe?1.f:0.f;
        if(!drawing.count)continue;
        add(drawing,drawingContent);matrix(g_instanceWorld[i]);
    }
}

static void issueGeometryPass090B(const GeometryPass090B& pass,const ShadowDepthProgram088* shadow){
    glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glUseProgram(pass.program);
    glUniformMatrix4fv(shadow?shadow->view:guView,1,GL_FALSE,pass.view);glUniformMatrix4fv(shadow?shadow->proj:guProj,1,GL_FALSE,pass.proj);
    if(!shadow){glUniform1f(UNIFORM_ONCE_090B(pGeom,"depthFar"),pass.depthFar);glUniform1f(UNIFORM_ONCE_090B(pGeom,"cameraOrtho"),pass.ortho);}
    if(pass.offset){glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(1.f,1.f);}else glDisable(GL_POLYGON_OFFSET_FILL);
    const GLint modelLoc=shadow?shadow->model:guModel,modelsLoc=shadow?shadow->models:guModels,instancedLoc=shadow?shadow->instanced:guInstanced,hardLoc=shadow?-1:guHard;
    for(const auto& draw:pass.draws){
        const GLfloat* matrices=pass.matrices.data()+draw.matrix;
        if(hardLoc>=0){float hard;std::memcpy(&hard,&draw.hard,sizeof hard);glUniform1f(hardLoc,hard);}
        if(draw.instances){
            glUniform1i(instancedLoc,1);glUniformMatrix4fv(modelsLoc,draw.instances,GL_FALSE,matrices);glBindVertexArray(draw.vao);
            glDrawElementsInstanced(GL_TRIANGLES,draw.elements,GL_UNSIGNED_INT,nullptr,draw.instances);glUniform1i(instancedLoc,0);
        }else{glUniformMatrix4fv(modelLoc,1,GL_FALSE,matrices);glBindVertexArray(draw.vao);glDrawElements(GL_TRIANGLES,draw.elements,GL_UNSIGNED_INT,nullptr);}
    }
    glDisable(GL_POLYGON_OFFSET_FILL);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
}

// The key-light depth map and the normal/depth texture keep the record that
// filled them. g_occlusionTargets090B renumbers recreated occlusion textures;
// g_gbufferGeneration090B renumbers each normal/depth redraw for the occlusion key.
static GeometryPass090B g_shadowRecord090B,g_normalDepthRecord090B,g_geometryScratch090B;
static bool g_retainGeometryPasses090B=true; // false redraws every pass (diagnostic comparison)
// Submission points in drawViewportScene059: 2 after the key-light depth map, the
// opaque shaded pass and the scene passes; 1 only after the scene passes; 0 none
// (the driver submits at the end of the frame). Diagnostic comparison only.
static int g_flushScenePasses090B=2;
static std::uint64_t g_occlusionTargets090B=0,g_gbufferGeneration090B=0;
static unsigned long long g_geometryPassesReused090B=0,g_geometryPassesDrawn090B=0,g_occlusionReused090B=0;
// Records the pass with the caller's state already set; clears and draws only
// when the record differs from the one that filled the retained target.
static bool drawRetainedGeometryPass090B(const SurfaceFrame& frame,const Mat4& view,const Mat4& proj,const ShadowDepthProgram088* shadow,
                                         GeometryPass090B& retained,std::initializer_list<std::uint64_t> target,GLbitfield clear){
    auto& next=g_geometryScratch090B;recordGeometryPass090B(frame,view,proj,shadow,next);next.state.insert(next.state.end(),target);
    if(g_retainGeometryPasses090B&&next.sameAs(retained)){++g_geometryPassesReused090B;return false;}
    retained.retainable=false;glClear(clear);issueGeometryPass090B(next,shadow);std::swap(retained,next);++g_geometryPassesDrawn090B;return true;
}
