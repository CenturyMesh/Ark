// A.02/A.04/B.01. Exercise document-owned textures with an actual GL context.
static int studioSessionResourcesTest(HDC dc, const std::string& shotPath) {
    using V = arkjson::Value;
    namespace fs = std::filesystem;
    const auto root = fs::u8path(shotPath + ".session") / std::to_string(GetCurrentProcessId());
    auto utf8 = [](const fs::path& path) {
        const auto text = path.u8string();
        return std::string(text.begin(), text.end());
    };
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    auto call = [&](const char* tool, V args = V::makeObj()) {
        args.set("expected_revision", V::makeNum(static_cast<double>(g_session.revision)));
        runTool(tool, args);
        if (g_error) throw std::runtime_error(std::string(tool) + ": " + g_status);
    };
    try {
        fs::create_directories(root);
        g_session.suppressIterationHistory(true);
        g_swap = false;
        g_assistantDockOpen = false;
        Document fixture;
        fixture.setParam("width", "20");
        Feature box; box.name = "Housing"; box.type = FeatureType::Box;
        box.p = {{"dx","width"},{"dy","12"},{"dz","8"}};
        fixture.addFeature(box);
        PlaneCanvas canvas; canvas.name = "Reference"; fixture.canvases.push_back(canvas);
        Image image; image.w = image.h = 64; image.px.assign(64 * 64 * 3, 150);
        unsigned retained = 0;
        V samples = V::makeArr();
        for (int cycle = 0; cycle < 100; ++cycle) {
            const auto bitmap = utf8(root / ("drawing-" + std::to_string(cycle) + ".png"));
            check(writePNG(bitmap.c_str(), image), "Cannot create synthetic image");
            fixture.canvases.front().path = bitmap;
            const auto path = utf8(root / "model.ark");
            check(saveDocument(fixture, path.c_str()), "Cannot save test model");
            V load = V::makeObj(); load.set("path", V::makeStr(path));
            call("doc_load", load);
            frameScene(); target=tTarget; dist=tDist; yaw=tYaw; pitch=tPitch;
            drawFrame(dc);
            auto it = std::find_if(g_canvasTextures.begin(), g_canvasTextures.end(), [&](const CanvasTexture& t){return t.path == bitmap;});
            check(it != g_canvasTextures.end() && it->tex && glIsTexture(it->tex), "Canvas texture did not reach OpenGL");
            const auto texture = it->tex;
            V edit; check(arkjson::parse(R"({"commands":[{"op":"param.set","name":"width","expr":"25"}]})",edit),"Invalid edit fixture");
            call("doc_apply", edit);
            check(!g_reports.empty() && std::abs(g_reports.front().bounds.extent().x-25)<1e-6, "Edited width mismatch");
            call("doc_undo");
            check(std::abs(g_reports.front().bounds.extent().x-20)<1e-6,"Undo width mismatch");
            call("doc_redo");
            check(std::abs(g_reports.front().bounds.extent().x-25)<1e-6,"Redo width mismatch");
            check(glIsTexture(texture), "Live canvas was evicted");
            call("doc_new");
            glFinish();
            retained += glIsTexture(texture) == GL_TRUE;
            if (cycle % 10 == 9) {
                PROCESS_MEMORY_COUNTERS_EX memory{};
                auto query = reinterpret_cast<BOOL(WINAPI*)(HANDLE, PPROCESS_MEMORY_COUNTERS, DWORD)>(
                    GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32GetProcessMemoryInfo"));
                V row = V::makeObj();
                row.set("cycles", V::makeNum(cycle+1));
                row.set("retained_textures", V::makeNum(retained));
                if (query && query(GetCurrentProcess(), reinterpret_cast<PPROCESS_MEMORY_COUNTERS>(&memory), sizeof(memory)))
                    row.set("studio_private_bytes", V::makeNum(static_cast<double>(memory.PrivateUsage)));
                DWORD handles = 0;
                if (GetProcessHandleCount(GetCurrentProcess(), &handles)) row.set("handles", V::makeNum(handles));
                row.set("gdi", V::makeNum(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS)));
                row.set("mesh_active_bytes", V::makeNum(static_cast<double>(g_displayMeshResidentBytes078 - g_displayMeshIdleBytes056)));
                sampleStudioResources();
                if (g_resources.vramKnown) row.set("driver_vram_bytes", V::makeNum(static_cast<double>(g_resources.vram)));
                samples.arr.push_back(std::move(row));
            }
        }
        std::ofstream receipt(root / "resources.json", std::ios::binary);
        receipt << samples.dump();
        receipt.close();
        check(bool(receipt),"Cannot write session resource samples");
        for (const auto& entry : g_interfaceTextures)
            check(!entry.tex || glIsTexture(entry.tex),"Closing a drawing evicted an interface atlas");
        check(retained == 0, "Closed documents retained external canvas textures");
        // Also remove the last embedded asset while the drawing stays open. It
        // must release its GL name even if a stamp is never rendered again.
        const auto bitmap=utf8(root / "drawing-99.png");
        const auto asset=imageAssetFromPath("Embedded reference",bitmap);
        auto apply=[&](V command){
            V args=V::makeObj(),commands=V::makeArr();
            commands.arr.push_back(std::move(command));args.set("commands",std::move(commands));call("doc_apply",args);
        };
        auto add=imageAssetToJson(asset,true);
        V set=V::makeObj();set.set("op",V::makeStr("image_asset.set"));set.set("asset",std::move(add));apply(std::move(set));
        const auto embedded=stampAssetTexture(asset.name);
        check(embedded && glIsTexture(embedded),"Embedded image was not uploaded");
        V remove=V::makeObj();remove.set("op",V::makeStr("image_asset.remove"));remove.set("name",V::makeStr(asset.name));apply(std::move(remove));
        check(!glIsTexture(embedded),"Removing the last embedded image retained its texture");
        check(glGetError() == GL_NO_ERROR,"OpenGL error in session soak");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Studio session resources: %s\n", e.what());
        return 966;
    }
}
