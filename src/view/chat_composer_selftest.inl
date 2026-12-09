// #72 Studio composer: pasted images for discussion, several objects for the
// agent, the voice prompt and the first-run connector choice. Offline: fake
// transports stand in for providers; no microphone, network or browser.
// Include in Studio's main test-driver body after the GL context is ready.
if(chatComposerUiTest){
    using V=arkjson::Value;auto failure=[&](int code,const std::string& detail){std::fprintf(stderr,"Chat composer UI %d: %s (%s)\n",code,detail.c_str(),g_status.c_str());std::ofstream(shotPath+".chat-composer.log")<<"FAIL "<<code<<": "<<detail<<"\n";return code;};
    // Native EDIT painting checks ancestor visibility: show the real window offscreen.
    struct OffscreenWindow {RECT bounds{};LONG_PTR exStyle=0;bool visible=false;
        OffscreenWindow(){GetWindowRect(g_window,&bounds);exStyle=GetWindowLongPtr(g_window,GWL_EXSTYLE);visible=(GetWindowLongPtr(g_window,GWL_STYLE)&WS_VISIBLE)!=0;if(!visible){SetWindowLongPtr(g_window,GWL_EXSTYLE,exStyle|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE);SetWindowPos(g_window,nullptr,-32000,-32000,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);UpdateWindow(g_window);}}
        ~OffscreenWindow(){if(!visible){ShowWindow(g_window,SW_HIDE);SetWindowLongPtr(g_window,GWL_EXSTYLE,exStyle);SetWindowPos(g_window,nullptr,bounds.left,bounds.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);}}} offscreen;
    // The test environment has no interactive clipboard (OpenClipboard is
    // denied without an input desktop): the paste path reads through the seam.
    auto putBitmap=[&](int w,int h){BITMAPINFOHEADER header{};header.biSize=sizeof header;header.biWidth=w;header.biHeight=h;header.biPlanes=1;header.biBitCount=24;header.biCompression=BI_RGB;const size_t stride=((size_t)w*3+3)&~(size_t)3;std::vector<unsigned char> dib(sizeof header+stride*h);std::memcpy(dib.data(),&header,sizeof header);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){auto* p=dib.data()+sizeof header+(size_t)y*stride+(size_t)x*3;p[0]=(unsigned char)(x*255/w);p[1]=(unsigned char)(y*255/h);p[2]=(unsigned char)((x/40+y/40)%2?220:40);}
        ClipboardImages clip;clip.encoded=clipboardDibAsBmp(dib.data(),dib.size());g_clipboardTestImages=clip;return true;};
    auto putText=[&]{ClipboardImages clip;clip.text=true;g_clipboardTestImages=clip;};
    auto putFiles=[&](const std::string& path){ClipboardImages clip;clip.files={path};g_clipboardTestImages=clip;};
    auto composerText=[&]{const int n=GetWindowTextLengthW(g_chatInput);std::wstring text((size_t)n+1,L'\0');GetWindowTextW(g_chatInput,text.data(),n+1);text.resize((size_t)n);return text;};
    auto draw=[&]{g_swap=false;drawFrame(hdc);glFinish();};
    auto zone=[&](int id)->const Zone*{auto found=std::find_if(g_zones.begin(),g_zones.end(),[&](const Zone& z){return z.id==id;});return found==g_zones.end()?nullptr:&*found;};
    auto click=[&](int id){draw();const Zone* z=zone(id);if(!z)return false;const int x=(int)(z->x+z->w*.5f),y=(int)(z->y+z->h*.5f);SendMessage(g_window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessage(g_window,WM_LBUTTONUP,0,MAKELPARAM(x,y));draw();return true;};
    auto pump=[&](const std::function<bool()>& done,int seconds=10){const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(seconds);while(!done()&&std::chrono::steady_clock::now()<deadline){MSG message{};while(PeekMessage(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessage(&message);}Sleep(1);}return done();};
    auto shot=[&](const char* suffix){layout();assistant_chat::sync(true);draw();captureChatDockFrame(shotPath+suffix);};
    auto fresh=[&]{V args=V::makeObj();args.set("expected_revision",V::makeNum((double)g_session.revision));runTool("doc_new",args);g_picked.clear();selBody=-1;g_pickKind=0;g_sidebarTab=0;g_toolModule=1;g_toolsOpen=false;layout();};
    auto apply=[&](const char* source){V args;arkjson::parse(source,args);args.set("expected_revision",V::makeNum((double)g_session.revision));runTool("doc_apply",args);};
    std::atomic_int providerRequests=0;std::string lastBody;
    AssistantTransport provider=[&](const auto&,const V& request,const auto*){++providerRequests;lastBody=request.dump();V reply;arkjson::parse(R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"Offline reply: received."}}]})",reply);return reply;};
    auto offlineConnector=[&]{auto config=assistantProviderPreset("ollama");config.model="offline-composer";return config;};
    const bool ownInput=!g_chatInput;HFONT inputFont=nullptr;
    if(ownInput){g_chatInput=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN,0,0,1,1,g_window,(HMENU)499,GetModuleHandleW(nullptr),nullptr);inputFont=CreateFontW(-18,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");SendMessage(g_chatInput,WM_SETFONT,(WPARAM)inputFont,TRUE);SendMessage(g_chatInput,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(8,8));SendMessage(g_chatInput,EM_SETLIMITTEXT,12000,0);installChatComposerInput();}
    assistant_chat::testing=true;g_testPointer=POINT{-50,-50};g_assistantDockOpen=true;setChatDockMode(1);g_chatDockUserWidth=0;g_teamMode=false;g_teamStarted=false;g_chatBusy=false;g_assistantResponseFinished=false;g_pendingObjectTarget.reset();g_chatLog.clear();g_conversation=V::makeArr();g_error=false;
    const auto savedVoice=g_voiceSettings;const auto savedConfig=g_assistantConfig;const auto savedAuth=g_authStatus;

    // ---- 4. First run: no connector and no conversation show the three routes.
    fresh();g_assistantConfig=AssistantConfig{};g_authStatus=ChatGptAuthStatus{};g_authBusy=false;
    if(!connectorOnboardingVisible())return failure(1001,"an unconfigured, empty assistant must show the connector choice");
    draw();for(int id:{44470,44471,44472,44473})if(!zone(id))return failure(1002,"connector route "+std::to_string(id)+" has no visible button");
    {const Zone* openai=zone(44470);const Zone* claude=zone(44471);const Zone* api=zone(44472);const auto dock=chatDockGeometry();
     for(const Zone* z:{openai,claude,api})if(z->x<dock.x||z->x+z->w>dock.x+dock.w||z->y<dock.chatTop||z->y+z->h>dock.chatBottom)return failure(1003,"a connector button leaves the conversation area");
     if(!(openai->y<claude->y&&claude->y<api->y))return failure(1004,"routes must read OpenAI, Claude, API key from top to bottom");}
    shot(".onboarding.png");
    if(assistant_chat::window&&IsWindowVisible(assistant_chat::window))return failure(1005,"the empty conversation must give way to the connector choice");
    setChatDockMode(2);layout();draw();if(!zone(44470)||!zone(44472))return failure(1006,"the expanded dock lost a route");shot(".onboarding-expanded.png");setChatDockMode(1);layout();
    connector_onboarding::claudeCliOverride=false;if(!click(44471)||g_assistantConfig.authMode==AssistantAuthMode::CliAccount||!connectorOnboardingVisible()||g_status.find("not found")==std::string::npos)return failure(1007,"a missing claude CLI must keep the choice and say how to install it");
    shot(".onboarding-claude-missing.png");
    connector_onboarding::claudeCliOverride=true;if(!click(44471)||g_assistantConfig.provider!="claude-code"||g_assistantConfig.authMode!=AssistantAuthMode::CliAccount||connectorOnboardingVisible())return failure(1008,"Claude must select the Claude Code route without inference");
    g_assistantConfig=AssistantConfig{};connector_onboarding::claudeCliOverride.reset();
    g_dialogSmoke=3;g_dialogOverrideQueue={{"openai","0"},{"https://api.openai.com/v1/responses","offline-gpt","OPENAI_API_KEY","responses","auto","","0"}};
    if(!click(44472)||g_assistantConfig.model!="offline-gpt"||connectorOnboardingVisible())return failure(1009,"API key must open the connector settings and leave the choice once a model is set");
    g_dialogSmoke=0;g_dialogOverrideQueue.clear();
    g_assistantConfig=AssistantConfig{};g_chatLog.push_back({"You","An earlier conversation"});if(connectorOnboardingVisible())return failure(1010,"an existing conversation stays visible");g_chatLog.clear();
    if(providerRequests!=0)return failure(1011,"choosing a connector must not contact a provider");

    // ---- 2. Several objects for the agent.
    g_assistantConfig=offlineConnector();fresh();
    apply(R"({"commands":[{"op":"feature.add","type":"box","name":"Left bracket","p":{"dx":30,"dy":20,"dz":10}},{"op":"feature.add","type":"box","name":"Right bracket","p":{"dx":20,"dy":20,"dz":10}}]})");
    if(g_error||g_bodyIds.size()<2)return failure(1020,"two-body fixture rejected");
    const u64 left=g_bodyIds[0],right=g_bodyIds[1];
    selBody=-1;g_picked.clear();draw();if(zone(kChatRefAddSelection))return failure(1021,"+ Selection must wait for a selection");
    selectBody062(0,false);selectBody062(1,true);if(g_picked.size()!=2)return failure(1022,"Ctrl-click fixture must select both bodies");
    if(!click(kChatRefAddSelection)||g_chatContextRefs.size()!=2)return failure(1023,"+ Selection must add both selected bodies");
    if(!click(kChatRefAddSelection)||g_chatContextRefs.size()!=2||g_status.find("already")==std::string::npos)return failure(1024,"adding the same selection twice must not duplicate chips");
    draw();if(!zone(kChatRefRemoveBase)||!zone(kChatRefRemoveBase+1))return failure(1025,"each object needs a removable chip");
    {const auto dock=chatDockGeometry();const Zone* chip=zone(kChatRefRemoveBase);if(dock.refsH!=28||chip->y<dock.refsTop||chip->y+chip->h>dock.labelY||dock.chatBottom>dock.refsTop-8)return failure(1026,"chips must sit in their own row above the message label");}
    {const auto menu=contextEntries(ContextTarget::Body,0);if(std::none_of(menu.begin(),menu.end(),[](const ContextEntry& entry){return entry.action==44401&&entry.enabled;}))return failure(1027,"the body context menu must offer Add selection to chat");}
    SetWindowTextW(g_chatInput,L"Compare these two brackets.");shot(".objects.png");
    if(!click(kChatRefRemoveBase+1)||g_chatContextRefs.size()!=1||g_chatContextRefs[0].ref.feature!=left)return failure(1028,"x must remove only that object");
    selectBody062(1,false);uiAction(44401);if(g_chatContextRefs.size()!=2)return failure(1029,"the context-menu action adds the clicked body");
    sendAssistant("",provider);if(!pump([&]{return !g_chatBusy;}))return failure(1030,"the object message did not finish");
    // The block travels inside the message text, so its quotes are JSON-escaped.
    if(providerRequests!=1||lastBody.find("ark.chat-references.v1")==std::string::npos||lastBody.find("feature_id\\\":"+std::to_string(left))==std::string::npos||lastBody.find("feature_id\\\":"+std::to_string(right))==std::string::npos||lastBody.find("object_context")==std::string::npos)return failure(1031,"the provider request must carry both objects as structured references");
    {const auto row=std::find_if(g_chatLog.begin(),g_chatLog.end(),[](const auto& item){return item.first=="You";});
     if(!g_chatContextRefs.empty()||row==g_chatLog.end()||row->second.rfind("[Objects: ",0)!=0||row->second.find("Compare these two brackets.")==std::string::npos)return failure(1032,"Send consumes the chips and the conversation row names the objects");}
    selectBody062(1,false);uiAction(44401);apply((R"({"commands":[{"op":"feature.remove","id":)"+std::to_string(right)+"}]}").c_str());
    SetWindowTextW(g_chatInput,L"And this one?");const int before=providerRequests;sendAssistant("",provider);
    if(providerRequests!=before||g_chatContextRefs.size()!=1||g_chatContextRefs[0].invalid.empty()||!g_error)return failure(1033,"a deleted object must block the send and stay marked");
    shot(".objects-stale.png");uiAction(kChatRefClear);if(!g_chatContextRefs.empty())return failure(1034,"Clear removes every object");
    g_chatLog.clear();g_conversation=V::makeArr();g_error=false;SetWindowTextW(g_chatInput,L"");

    // ---- 1. Paste images as conversation context.
    g_picked.clear();selBody=-1;clearPendingAssistantImage();
    putBitmap(2400,1200);
    SetFocus(g_chatInput);SendMessageW(g_chatInput,WM_PASTE,0,0);
    if(g_pendingAssistantImages.size()!=1||g_assistantImageMode!=AssistantImageMode::Discuss)return failure(1041,"a pasted bitmap must become one Discuss image");
    {const auto& image=g_pendingAssistantImages.front();if(std::max(image.width,image.height)!=assistantPastedImageSide||image.width!=1568||image.height!=784||image.base64.size()>(assistantPastedImageBytes+2)/3*4)return failure(1042,"a large paste must be scaled to the long-side bound and the byte bound");
     if(image.name.rfind("Pasted image ",0)!=0||image.viewportRevision)return failure(1043,"a pasted image is a named user reference");}
    if(!composerText().empty())return failure(1044,"an image paste must not insert text");
    draw();if(!zone(44460)||!zone(733))return failure(1045,"the image card needs the Discuss intent and Remove");
    SetWindowTextW(g_chatInput,L"What do you think of this layout?");shot(".pasted.png");
    putText();if(pasteAssistantClipboardImages()||g_pendingAssistantImages.size()!=1)return failure(1046,"a text clipboard must keep the ordinary text paste");
    {Image file;file.w=64;file.h=48;file.px.assign((size_t)64*48*3,90);const auto path=shotPath+".paste-file.png";if(!writePNG(path.c_str(),file))return failure(1047,"could not write a file fixture");
     putFiles(path);SendMessageW(g_chatInput,WM_PASTE,0,0);std::error_code ignored;std::filesystem::remove(std::filesystem::u8path(path),ignored);
     if(g_pendingAssistantImages.size()!=2||g_pendingAssistantImages.back().width!=64)return failure(1048,"a copied image file must paste as an image");}
    // Ctrl+V reaches the same paste through the message loop.
    putBitmap(320,200);MSG key{};key.hwnd=g_chatInput;key.message=WM_KEYDOWN;key.wParam='V';
    {BYTE keys[256]{};GetKeyboardState(keys);BYTE saved=keys[VK_CONTROL];keys[VK_CONTROL]=0x80;SetKeyboardState(keys);const bool handled=chatComposerPasteKey(key);keys[VK_CONTROL]=saved;SetKeyboardState(keys);
     if(!handled||g_pendingAssistantImages.size()!=3)return failure(1049,"Ctrl+V with a bitmap must attach it");}
    SetWindowTextW(g_chatInput,L"Is this hinge too thin?");
    // A connector without image input says so before anything is sent.
    g_assistantConfig=assistantProviderPreset("grok-build");draw();shot(".pasted-refused.png");
    {bool refused=false;try{sendAssistant("",provider);}catch(const std::exception& error){refused=std::string(error.what()).find("does not take images")!=std::string::npos;}
     if(!refused||g_pendingAssistantImages.size()!=3||composerText()!=L"Is this hinge too thin?"||providerRequests!=before)return failure(1050,"an image-less connector must refuse visibly and keep the composer");}
    g_assistantConfig=offlineConnector();
    {const auto first=g_pendingAssistantImages.front().base64;sendAssistant("",provider);if(!pump([&]{return !g_chatBusy;}))return failure(1051,"the discussion message did not finish");
     if(providerRequests!=before+1||lastBody.find("mode: Discuss")==std::string::npos||lastBody.find(first)==std::string::npos||lastBody.find("never geometry authority")==std::string::npos)return failure(1052,"the provider request must carry the pasted pixels with the Discuss label");
     if(!g_pendingAssistantImages.empty()||g_conversation.dump().find(first)==std::string::npos)return failure(1053,"Send consumes the images and the conversation keeps them");}
    // Drops follow the same route.
    {Image file;file.w=40;file.h=30;file.px.assign((size_t)40*30*3,150);const auto path=shotPath+".drop.png";writePNG(path.c_str(),file);const auto wide=std::filesystem::u8path(path).wstring()+L'\0';const auto bytes=(wide.size()+1)*sizeof(wchar_t);HGLOBAL packet=GlobalAlloc(GHND,sizeof(DROPFILES)+bytes);auto* header=(DROPFILES*)GlobalLock(packet);header->pFiles=sizeof(DROPFILES);header->fWide=TRUE;std::memcpy(header+1,wide.c_str(),bytes);GlobalUnlock(packet);
     SendMessageW(g_window,WM_DROPFILES,(WPARAM)packet,0);std::error_code ignored;std::filesystem::remove(std::filesystem::u8path(path),ignored);
     if(g_pendingAssistantImages.size()!=1||g_assistantImageMode!=AssistantImageMode::Discuss)return failure(1054,"a dropped image must join as a Discuss image");clearPendingAssistantImage();}
    g_chatLog.clear();g_conversation=V::makeArr();SetWindowTextW(g_chatInput,L"");

    // ---- 3. Voice prompt: explicit engine, consent per host, review before Send.
    g_voiceSettings={};voice_prompt::localOverride=0;
    g_dialogSmoke=3;g_dialogShot=shotPath+".voice-settings.png";g_dialogOverrideQueue={{"Windows recognizer (offline)","gpt-4o-mini-transcribe","","0"}};
    {bool refused=false;try{uiAction(voice_prompt::kMic);}catch(const std::exception& error){refused=std::string(error.what()).find("No Windows speech recognizer")!=std::string::npos;}
     if(!refused||voicePromptActive()||g_voiceSettings.engine!="local")return failure(1060,"without a local recognizer the microphone must say so and record nothing");}
    g_dialogShot.clear();
    auto loopback=assistantProviderPreset("custom");loopback.endpoint="http://127.0.0.1:9/v1/chat/completions";loopback.protocol=AssistantProtocol::ChatCompletions;loopback.apiKeyEnv.clear();loopback.model="offline-voice";g_assistantConfig=loopback;
    std::vector<std::int16_t> tone(16000);for(size_t i=0;i<tone.size();++i)tone[i]=(std::int16_t)(8000*std::sin(i*2*3.14159265*440/16000.));voice_prompt::testSamples=tone;
    int posts=0;std::string postedBody;voice_prompt::testTransport=[&](const AssistantConfig& route,const std::string&,const std::string& body){++posts;postedBody=body;if(route.endpoint!="http://127.0.0.1:9/v1/audio/transcriptions")throw std::runtime_error("wrong route");return std::string(R"({"text":"Faz um suporte com dois furos M6."})");};
    g_dialogOverrideQueue={{"Connector transcription (sends audio)","gpt-4o-mini-transcribe","pt","0"}};
    {bool refused=false;try{uiAction(44452);}catch(const std::exception& error){refused=std::string(error.what()).find("No audio was sent")!=std::string::npos;}
     if(!refused||g_voiceSettings.engine!="local")return failure(1061,"connector transcription needs the explicit consent box");}
    g_dialogOverrideQueue={{"Connector transcription (sends audio)","gpt-4o-mini-transcribe","pt","1"}};uiAction(44452);
    if(g_voiceSettings.engine!="connector"||g_voiceSettings.consentHost!="127.0.0.1:9"||g_voiceSettings.language!="pt")return failure(1062,"consent is recorded for the exact host");
    SetWindowTextW(g_chatInput,L"Notes:");SendMessageW(g_chatInput,EM_SETSEL,6,6);
    if(!click(voice_prompt::kMic)||voice_prompt::state!=voice_prompt::State::Recording)return failure(1063,"the microphone must start recording");
    draw();if(!zone(voice_prompt::kDiscard))return failure(1064,"recording needs a visible Discard");shot(".recording.png");
    if(!click(voice_prompt::kMic))return failure(1065,"Stop must be clickable");
    if(!pump([&]{return voice_prompt::state==voice_prompt::State::Idle;}))return failure(1066,"the transcription did not finish");
    if(posts!=1||postedBody.find("name=\"language\"\r\n\r\npt")==std::string::npos||postedBody.find("RIFF")==std::string::npos)return failure(1067,"the recording must be posted once as WAV with the chosen language");
    if(composerText()!=L"Notes: Faz um suporte com dois furos M6."||!g_chatLog.empty()||providerRequests!=before+1)return failure(1068,"the transcript must land in the composer for review, with nothing sent");
    shot(".transcribed.png");
    if(!click(voice_prompt::kMic)||!click(voice_prompt::kDiscard)||voicePromptActive()||posts!=1||composerText()!=L"Notes: Faz um suporte com dois furos M6.")return failure(1069,"Discard must drop the recording without sending it");
    loopback.endpoint="http://127.0.0.1:10/v1/chat/completions";g_assistantConfig=loopback;g_dialogOverrideQueue={{"Connector transcription (sends audio)","gpt-4o-mini-transcribe","pt","0"}};
    {bool refused=false;try{uiAction(voice_prompt::kMic);}catch(const std::exception& error){refused=std::string(error.what()).find("No audio was sent")!=std::string::npos;}
     if(!refused||voicePromptActive()||posts!=1)return failure(1070,"a new transcription host needs consent again");}
    g_clipboardTestImages.reset();g_dialogSmoke=0;g_dialogOverrideQueue.clear();voice_prompt::testSamples.reset();voice_prompt::testTransport={};voice_prompt::localOverride=-1;

    // Restore the shared Studio state.
    g_voiceSettings=savedVoice;g_assistantConfig=savedConfig;g_authStatus=savedAuth;g_chatLog.clear();g_conversation=V::makeArr();g_chatContextRefs.clear();clearPendingAssistantImage();SetWindowTextW(g_chatInput,L"");assistant_chat::testing=false;g_testPointer.reset();
    if(ownInput){RemoveWindowSubclass(g_chatInput,chatComposerProc,72);DestroyWindow(g_chatInput);g_chatInput=nullptr;if(inputFont)DeleteObject(inputFont);}
    g_error=false;g_status="Chat composer verified: connector choice, objects, pasted images and voice prompt.";std::fprintf(stderr,"Chat composer UI checks passed\n");
}
