static DrawElementsInstancedProc testInstancedDraw;
static size_t testInstanceCount;
static void APIENTRY countInstancedDraw(GLenum mode, GLsizei count, GLenum type, const void* start, GLsizei instances) {
    testInstanceCount += static_cast<size_t>(instances);
    testInstancedDraw(mode,count,type,start,instances);
}

static int studioRepeatedViewportTest(const std::string& shotPath) {
    namespace fs = std::filesystem;
    using V=arkjson::Value;
    const auto originalDraw=glDrawElementsInstanced;
    const auto originalDpi=g_editorDpiOverride;
    auto readViewport=[]{
        drawViewportScene059(false);
        glFinish();
        std::vector<u8> pixels(static_cast<size_t>(viewW)*viewH*3);
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(viewX,winH-viewY-viewH,viewW,viewH,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
        return pixels;
    };
    try {
        fs::create_directories(fs::u8path(shotPath).parent_path());
        g_session.suppressIterationHistory(true);
        Document fixture;
        Feature body; body.type=FeatureType::NativeSolid; body.name="Repeated fixing";
        body.nativeSpec=V::makeObj(); body.nativeSpec.set("op",V::makeStr("box"));
        body.p={{"width","12"},{"depth","8"},{"height","6"}};
        const auto opaque=fixture.addFeature(body);
        body.name="Transparent cover"; body.appearance=V::makeObj(); body.appearance.set("opacity",V::makeNum(.45));
        const auto glass=fixture.addFeature(body);
        for(int i=0;i<512;++i) {
            AssemblyNode node; node.id=fixture.nextAssemblyId_++; node.feature=(i%65==64)?glass:opaque;
            node.name="Occurrence "+std::to_string(i+1);
            node.p={{"tx",std::to_string((i%32)*15)},{"ty",std::to_string((i/32)*12)},{"rz",std::to_string(i%4*10)}};
            fixture.assembly.push_back(std::move(node));
        }
        fixture.recompute();
        if(!saveDocument(fixture,(shotPath+".ark").c_str())) throw std::runtime_error("Cannot save repeat fixture");
        g_doc=std::move(fixture); rebuildScene(); g_assistantDockOpen=false; g_toolsOpen=false;
        g_grid=false; g_showEdges=true; g_occlusionMode=3; g_swap=false; layout(); frameScene();
        dist=tDist; target=tTarget; yaw=tYaw; pitch=tPitch; selBody=17; g_hiddenBodies[45]=true;
        const auto source=documentToJson(g_doc);
        if(!originalDraw) throw std::runtime_error("OpenGL instanced drawing unavailable");
        glDrawElementsInstanced=nullptr;
        readViewport(); // initialize render targets before the matched pair
        const auto reference=readViewport();
        testInstancedDraw=originalDraw; testInstanceCount=0; glDrawElementsInstanced=countInstancedDraw;
        const auto batched=readViewport();
        if(!testInstanceCount || reference!=batched) throw std::runtime_error("Instanced depth/normal rendering differs from individual draws");
        g_editorDpiOverride=96;
        const auto normal=readViewport();
        g_editorDpiOverride=192;
        const auto high=readViewport();
        if(normal==high) throw std::runtime_error("High-DPI feature edges did not change");
        Image image; image.w=viewW; image.h=viewH; image.px.resize(high.size());
        for(int y=0;y<viewH;++y)std::copy_n(high.data()+static_cast<size_t>(viewH-1-y)*viewW*3,viewW*3,image.px.data()+static_cast<size_t>(y)*viewW*3);
        if(!writePNG(shotPath.c_str(),image) || glGetError()!=GL_NO_ERROR || source!=documentToJson(g_doc))
            throw std::runtime_error("Viewport capture or source parity failed");
        std::fprintf(stderr,"Studio repeated viewport: %zu instanced occurrences, identical matched pixels\n",testInstanceCount);
    } catch (const std::exception& e) {
        glDrawElementsInstanced=originalDraw; g_editorDpiOverride=originalDpi;
        std::fprintf(stderr,"Studio repeated viewport: %s\n",e.what()); return 967;
    }
    glDrawElementsInstanced=originalDraw; g_editorDpiOverride=originalDpi;
    return 0;
}
