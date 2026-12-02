// Called on the GL owner thread after document changes, including changes
// that only affect materials. Interface atlases have application lifetime.
static void releaseUnusedDocumentTextures() {
    if (!g_canvasTextures.empty()) {
        std::unordered_set<std::string> paths;
        for (const auto& canvas : g_doc.canvases)
            if (canvas.asset.empty()) paths.insert(canvas.path);
        auto keepMaterial = [&](const std::string& path) {
            if (path.empty()) return;
            try { paths.insert(materialTexturePath(path)); }
            catch (const std::filesystem::filesystem_error&) {
                // A path that cannot be converted could not have produced a GL texture.
            }
        };
        auto keepOverride = [&](const arkjson::Value& patch) {
            if (const auto* path = patch.find("texture_path"); path && path->t == arkjson::Value::Str)
                keepMaterial(path->str);
        };
        for (const auto& material : g_doc.materials) keepMaterial(material.appearance.texturePath);
        for (const auto& feature : g_doc.features) {
            keepOverride(feature.appearance);
            for (const auto& face : feature.faceAppearances) keepOverride(face.appearance);
        }
        std::erase_if(g_canvasTextures, [&](const CanvasTexture& entry) {
            if (paths.count(entry.path)) return false;
            if (entry.tex) glDeleteTextures(1, &entry.tex);
            return true;
        });
    }
    if (g_stampTextures.empty() && g_mediaPlayers044B.empty()) return;
    std::unordered_set<std::string> assets;
    std::unordered_map<std::string, std::string> players;
    for (const auto& asset : g_doc.imageAssets) {
        assets.insert(asset.sha256);
        if (mediaMime044B(asset.mimeType)) players.emplace(asset.name + "|material", asset.sha256);
    }
    for (const auto& stamp : g_doc.stamps) {
        const auto* asset = findImageAsset(g_doc, stamp.asset);
        if (asset && mediaMime044B(asset->mimeType)) players.emplace(asset->name + "|" + stamp.name, asset->sha256);
    }
    std::erase_if(g_stampTextures, [&](const StampTexture& entry) {
        if (assets.count(entry.hash)) return false;
        glDeleteTextures(1, &entry.id);
        return true;
    });
    std::erase_if(g_mediaPlayers044B, [&](const auto& entry) {
        auto owner = players.find(entry.first);
        if (owner != players.end() && owner->second == entry.second.sha) return false;
        if (entry.second.texture) glDeleteTextures(1, &entry.second.texture);
        return true;
    });
}
