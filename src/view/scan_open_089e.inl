// 089E: opening a raw measured-scan document offers "Polish model with ARK" or
// "Open as scanned". The document is already loaded and unchanged either way;
// Polish stages the reconstruction brief exactly as Arkitfy does, sending it
// only to an idle, configured connector.
static bool g_pendingScanChoice089=false;
static const char* kScanPolish089="Polish model with ARK";
static const char* kScanAsScanned089="Open as scanned";
static void beginScanPolish089(u64 scan){
    const auto prompt=scanPolishPrompt(g_doc,scan);
    for(size_t i=0;i<g_bodyIds.size();++i)if(g_bodyIds[i]==scan){selBody=(int)i;break;}
    showAssistantDock();layout();
    const auto wide=cadPathWide(prompt);if(g_chatInput)SetWindowTextW(g_chatInput,wide.c_str());
    if(g_chatBusy||(g_teamStarted&&g_agentTeam.snapshot().running)){g_status="Scan opened. The Polish model with ARK task is ready in Assistant; send it after the current task finishes.";return;}
    try{validateAssistantConfig(g_assistantConfig);}catch(const std::exception&){g_status="Scan opened. Configure an agent, then send the prepared Polish model with ARK task in Assistant.";return;}
    sendAssistant(prompt);
}
static void offerScanChoice089(const std::string& testMode){
    g_pendingScanChoice089=false;
    const u64 scan=rawScanFeature(g_doc);if(!scan)return;
    std::string mode=testMode;
    if(mode.empty()){
        std::vector<EditorField> fields{choiceField("Open this scan",kScanAsScanned089,{kScanPolish089,kScanAsScanned089})};
        const bool accepted=editFields("Measured scan","Measured mesh and photo colour, kept as reference. Polish model with ARK has your agents rebuild an editable model beside it.",fields,false,"Open");
        mode=accepted&&fields[0].value==kScanPolish089?"polish":"scanned";
    }
    if(mode=="polish"){beginScanPolish089(scan);return;}
    g_status="Scan opened as measured. Polish scan with ARK is in Tools > CAD exchange.";
}
static void offerPendingScanChoice089(){
    if(!g_pendingScanChoice089||g_headless||g_dialog||g_busy)return;
    offerScanChoice089("");
}
static void polishSelectedScan089(){
    u64 scan=0;
    if(selBody>=0&&(size_t)selBody<g_bodyIds.size())if(const auto* feature=g_doc.find(g_bodyIds[(size_t)selBody]);feature&&feature->type==FeatureType::ScanMesh)scan=feature->id;
    if(!scan)for(const auto& feature:g_doc.features)if(feature.type==FeatureType::ScanMesh){if(scan)throw std::runtime_error("Select the scan to polish");scan=feature.id;}
    if(!scan)throw std::runtime_error("Open a measured scan document first");
    beginScanPolish089(scan);
}
static bool arkDocumentPath089(const std::string& path){auto extension=std::filesystem::u8path(path).extension().string();std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return(char)std::tolower(c);});return extension==".ark"||extension==".arkjson";}
static void openDocumentPath089(const std::string& path,const std::string& testMode=""){
    if(!confirmDiscard())return;
    using V=arkjson::Value;V args=V::makeObj();args.set("path",V::makeStr(path));runTool("doc_load",args);
    if(g_error)return;frameScene();offerScanChoice089(testMode);
}
