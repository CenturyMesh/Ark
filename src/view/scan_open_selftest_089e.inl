if(scanOpenUiTest){
    using V=arkjson::Value;int stage=1600;
    struct ScanOpenUiRestore {
        AssistantConfig config=g_assistantConfig;
        HWND priorInput=g_chatInput;HFONT font=nullptr;bool ownsInput=false;
        ~ScanOpenUiRestore(){if(ownsInput){DestroyWindow(g_chatInput);g_chatInput=priorInput;}if(font)DeleteObject(font);g_assistantConfig=config;g_dialogSmoke=0;g_dialogOverrides.clear();g_dialogOverrideQueue.clear();g_dialogShot.clear();}
    } scanOpenUiRestore;
    struct ScanOpenUiNativeWindow {
        RECT bounds{};LONG_PTR exStyle=0;bool visible=false;
        ScanOpenUiNativeWindow(){GetWindowRect(g_window,&bounds);exStyle=GetWindowLongPtr(g_window,GWL_EXSTYLE);visible=(GetWindowLongPtr(g_window,GWL_STYLE)&WS_VISIBLE)!=0;if(!visible){SetWindowLongPtr(g_window,GWL_EXSTYLE,exStyle|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE);SetWindowPos(g_window,nullptr,-32000,-32000,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);UpdateWindow(g_window);}}
        ~ScanOpenUiNativeWindow(){if(!visible){ShowWindow(g_window,SW_HIDE);SetWindowLongPtr(g_window,GWL_EXSTYLE,exStyle);SetWindowPos(g_window,nullptr,bounds.left,bounds.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);}}
    } scanOpenUiNativeWindow;
    auto verify=[](bool ok,const std::string& message){if(!ok)throw std::runtime_error(message);};
    auto draw=[&]{target=tTarget;dist=tDist;yaw=tYaw;pitch=tPitch;g_swap=false;drawFrame(hdc);glFinish();};
    auto pixels=[&]{draw();std::vector<u8> rgb((size_t)winW*winH*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadBuffer(GL_BACK);glReadPixels(0,0,winW,winH,GL_RGB,GL_UNSIGNED_BYTE,rgb.data());return rgb;};
    auto capture=[&](const std::string& suffix){const auto rgb=pixels();Image shot;shot.w=winW;shot.h=winH;shot.px.resize(rgb.size());for(int y=0;y<winH;++y)std::copy_n(rgb.begin()+(size_t)(winH-1-y)*winW*3,(size_t)winW*3,shot.px.begin()+(size_t)y*winW*3);
        // The native Assistant EDIT control paints outside OpenGL: copy it in, as the CAD import test does.
        if(g_chatInput&&(GetWindowLongPtr(g_chatInput,GWL_STYLE)&WS_VISIBLE)){
            RECT bounds{};GetWindowRect(g_chatInput,&bounds);const int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;POINT origin{bounds.left,bounds.top};ScreenToClient(g_window,&origin);HDC screen=GetDC(g_chatInput),dc=CreateCompatibleDC(screen);BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* bits=nullptr;HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);auto old=SelectObject(dc,bitmap);for(int i=0;i<width*height;++i){auto* pixel=(u8*)bits+i*4;pixel[0]=255;pixel[1]=0;pixel[2]=255;pixel[3]=255;}
            RedrawWindow(g_chatInput,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_FRAME);SendMessageW(g_chatInput,WM_PRINT,(WPARAM)dc,PRF_CLIENT|PRF_NONCLIENT|PRF_ERASEBKGND);
            for(int y=0;y<height;++y)for(int x=0;x<width;++x){auto* src=(u8*)bits+((size_t)y*width+x)*4;if(src[0]==255&&src[1]==0&&src[2]==255)continue;const int dx=origin.x+x,dy=origin.y+y;if(dx<0||dy<0||dx>=winW||dy>=winH)continue;auto* dst=shot.px.data()+((size_t)dy*winW+dx)*3;dst[0]=src[2];dst[1]=src[1];dst[2]=src[0];}SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(g_chatInput,screen);
        }
        return writePNG((shotPath+suffix).c_str(),shot);};
    // Red-dominant and blue-dominant viewport pixels: the measured colours of the
    // synthetic scan (left half red, right half blue). The default material is grey.
    auto colourCounts=[&]{const auto rgb=pixels();size_t red=0,blue=0;for(size_t i=0;i+2<rgb.size();i+=3){const int r=rgb[i],g=rgb[i+1],b=rgb[i+2];if(r>g+60&&r>b+60)++red;if(b>r+60&&b>g+30)++blue;}return std::pair<size_t,size_t>{red,blue};};
    auto stagedText=[&]{if(!g_chatInput)return std::wstring();std::wstring text((size_t)GetWindowTextLengthW(g_chatInput)+1,L'\0');GetWindowTextW(g_chatInput,text.data(),(int)text.size());text.resize(wcslen(text.c_str()));return text;};
    auto failure=[&](int code,const std::string& message){g_dialogSmoke=0;g_dialogShot.clear();g_dialogOverrideQueue.clear();capture(".scan-open-failure.png");fprintf(stderr,"Scan open UI %d: %s / %s\n",code,message.c_str(),g_status.c_str());return code;};
    auto markSaved=[&]{g_savedRevision=g_session.revision;g_savedUsageSerial=g_doc.usage.serial;g_savedActivitySerial=agentActivitySerial(g_doc);};
    auto fresh=[&]{cancelDirectAuthoring();cancelSketchEditing();cancelSketchDrawing();g_picked.clear();g_error=false;g_toolsOpen=false;g_assistantDockOpen=false;g_showViewCube=false;g_explorerFeature=0;V args=V::makeObj();args.set("expected_revision",V::makeNum((double)g_session.revision));runTool("doc_new",args);verify(!g_error,g_status);if(g_chatInput)SetWindowTextW(g_chatInput,L"");markSaved();layout();};
    auto prepare=[&](const char* choice,int smoke,const std::string& suffix){g_error=false;g_dialogOverrides.clear();g_dialogOverrideQueue={{choice}};g_dialogSmoke=smoke;g_dialogShot=shotPath+suffix;};
    auto finish=[&](const std::string& suffix){g_dialogSmoke=0;g_dialogShot.clear();verify(g_dialogOverrideQueue.empty(),"The scan choice dialog did not consume its choice control");verify(std::filesystem::is_regular_file(shotPath+suffix),"Scan choice dialog capture missing");};
    auto drop=[&](const std::string& path){
        const auto wide=cadPathWide(path);const SIZE_T bytes=sizeof(DROPFILES)+(wide.size()+2)*sizeof(wchar_t);HGLOBAL memory=GlobalAlloc(GHND,bytes);verify(memory!=nullptr,"Synthetic file-drop allocation failed");
        auto* file=static_cast<DROPFILES*>(GlobalLock(memory));if(!file){GlobalFree(memory);throw std::runtime_error("Synthetic file-drop lock failed");}file->pFiles=sizeof(DROPFILES);file->fWide=TRUE;auto* names=reinterpret_cast<wchar_t*>(reinterpret_cast<unsigned char*>(file)+sizeof(DROPFILES));std::copy(wide.begin(),wide.end(),names);names[wide.size()]=L'\0';names[wide.size()+1]=L'\0';GlobalUnlock(memory);
        SendMessage(hwnd,WM_DROPFILES,reinterpret_cast<WPARAM>(memory),0);
    };
    try{
        if(!g_chatInput){g_chatInput=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN,0,0,1,1,g_window,(HMENU)499,hi,nullptr);verify(g_chatInput!=nullptr,"Real Assistant input fixture creation failed");scanOpenUiRestore.ownsInput=true;scanOpenUiRestore.font=CreateFontA(-16,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,"Segoe UI");SendMessage(g_chatInput,WM_SETFONT,(WPARAM)scanOpenUiRestore.font,TRUE);SendMessage(g_chatInput,EM_SETLIMITTEXT,12000,0);}
        // An empty model fails configuration before any provider call: Polish is staged offline.
        g_assistantConfig.model.clear();g_teamStarted=false;g_chatBusy=false;
        // Synthetic measured dome, 48 x 48 cells, one colour level: red for x<0, blue for x>0.
        constexpr int cells=48,n=cells+1;std::vector<float> positions;std::vector<u32> indices;
        for(int y=0;y<n;++y)for(int x=0;x<n;++x){const float u=(x-cells*.5f)/(cells*.5f),v=(y-cells*.5f)/(cells*.5f);for(float c:{u*40.f,v*40.f,std::max(0.f,1.f-.6f*(u*u+v*v))*30.f})positions.push_back(c);}
        for(int y=0;y<cells;++y)for(int x=0;x<cells;++x){const u32 i00=(u32)(y*n+x),i10=i00+1,i01=i00+(u32)n,i11=i01+1;for(u32 index:{i00,i10,i11,i00,i11,i01})indices.push_back(index);}
        std::vector<float> fine=positions;std::vector<u32> fineIndices=indices;scanMeshSubdivide(fine,fineIndices,1);std::vector<u8> colors;
        for(size_t v=0;v<fine.size()/3;++v){const bool left=fine[v*3]<0;for(u8 c:{left?(u8)230:(u8)40,left?(u8)40:(u8)70,left?(u8)40:(u8)235})colors.push_back(c);}
        auto base64=[](const std::string& bytes){static const char* a="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";std::string out;for(size_t i=0;i<bytes.size();i+=3){const u32 x=(u32)(u8)bytes[i]<<16|(i+1<bytes.size()?(u32)(u8)bytes[i+1]<<8:0)|(i+2<bytes.size()?(u32)(u8)bytes[i+2]:0);out+=a[x>>18&63];out+=a[x>>12&63];out+=i+1<bytes.size()?a[x>>6&63]:'=';out+=i+2<bytes.size()?a[x&63]:'=';}return out;};
        const std::string p((const char*)positions.data(),positions.size()*4),ix((const char*)indices.data(),indices.size()*4),cs((const char*)colors.data(),colors.size());
        V scan=V::makeObj();scan.set("format",V::makeStr("ark-scan-mesh"));scan.set("version",V::makeNum(1));scan.set("generator",V::makeStr("ark-studio scan-open self-test"));scan.set("vertices",V::makeNum((double)positions.size()/3));scan.set("triangles",V::makeNum((double)indices.size()/3));
        scan.set("positions_f32le_base64",V::makeStr(base64(p)));scan.set("indices_u32le_base64",V::makeStr(base64(ix)));scan.set("color_levels",V::makeNum(1));scan.set("colors_rgb8_base64",V::makeStr(base64(cs)));scan.set("payload_sha256",V::makeStr(iterationSha256(p+ix+cs)));
        V measured;arkjson::parse(R"({"envelope":{"length_mm":80,"width_mm":80,"height_mm":30,"base_mm":[0,0,0],"x_dir":[1,0,0]},"planes":[],"cylinders":[],"edges":[]})",measured);scan.set("measured",measured);
        fresh();V add=V::makeObj(),commands=V::makeArr(),command=V::makeObj();command.set("op",V::makeStr("feature.add"));command.set("type",V::makeStr("scan_mesh"));command.set("name",V::makeStr("Synthetic dome scan"));command.set("scan",scan);commands.arr.push_back(command);add.set("commands",commands);add.set("expected_revision",V::makeNum((double)g_session.revision));runTool("doc_apply",add);verify(!g_error&&rawScanFeature(g_doc)!=0,"Synthetic scan authoring failed: "+g_status);
        const auto scanPath=shotPath+".synthetic-scan.ark";V save=V::makeObj();save.set("path",V::makeStr(scanPath));runTool("doc_save",save);verify(!g_error&&std::filesystem::is_regular_file(scanPath),"Synthetic scan save failed");

        stage=1601;fresh();const auto tokens=usageTotals(g_doc).totalTokens;prepare(kScanAsScanned089,3,".scan-open-choice.png");openDocumentPath089(scanPath);finish(".scan-open-choice.png");
        verify(!g_error&&rawScanFeature(g_doc)!=0&&g_doc.evalBodies.size()==1,"Open as scanned did not load the scan: "+g_status);verify(stagedText().empty(),"Open as scanned staged an agent task");verify(g_status.find("Scan opened as measured")!=std::string::npos,"Open as scanned status missing: "+g_status);
        verify(g_meshes.size()==1&&g_meshes[0].colored&&g_meshes[0].cbo,"The scan display buffer has no colour channel");
        frameScene();const auto [red,blue]=colourCounts();verify(red>800&&blue>800,"Viewport does not show the measured scan colours: red "+std::to_string(red)+" blue "+std::to_string(blue));verify(capture(".scan-open-as-scanned.png"),"As-scanned viewport capture failed");
        std::fprintf(stderr,"scan open UI: measured colour pixels red %zu blue %zu\n",red,blue);

        stage=1602;fresh();prepare(kScanPolish089,2,".scan-open-cancel.png");openDocumentPath089(scanPath);finish(".scan-open-cancel.png");
        verify(!g_error&&rawScanFeature(g_doc)!=0&&stagedText().empty(),"Cancelling the choice must keep the scan open as measured without an agent task");

        stage=1603;fresh();prepare(kScanPolish089,3,".scan-open-polish-choice.png");drop(scanPath);finish(".scan-open-polish-choice.png");
        verify(!g_error&&rawScanFeature(g_doc)!=0,"Dropping a scan .ark did not open it: "+g_status);
        verify(!g_chatBusy&&!g_teamStarted&&usageTotals(g_doc).totalTokens==tokens,"Offline Polish unexpectedly called a provider");
        {const auto staged=stagedText();verify(staged.find(L"Polish model with ARK")!=std::wstring::npos&&staged.find(L"compare_id")!=std::wstring::npos&&staged.find(L"expected_revision")!=std::wstring::npos&&staged.find(L"Never edit, replace or delete the scan")!=std::wstring::npos,"Staged Polish task lost its scan evidence, atomicity or scan-preservation boundaries");}
        verify(g_status.find("Configure an agent")!=std::string::npos,"Unconfigured Polish must leave the task ready: "+g_status);
        g_assistantDockOpen=true;layout();frameScene();verify(capture(".scan-open-polish-staged.png"),"Polish staged capture failed");

        stage=1604;SetWindowTextW(g_chatInput,L"");uiAction(912);verify(!g_error&&stagedText().find(L"compare_id")!=std::wstring::npos,"Tools > Polish scan with ARK did not stage the task: "+g_status);

        stage=1605;// Authored geometry ends the raw-scan state: no choice dialog appears.
        V box;arkjson::parse(R"({"commands":[{"op":"feature.add","type":"box","name":"Rebuilt body","p":{"dx":20,"dy":20,"dz":10}}]})",box);box.set("expected_revision",V::makeNum((double)g_session.revision));runTool("doc_apply",box);verify(!g_error&&rawScanFeature(g_doc)==0,"An authored feature must end the raw-scan state");
        const auto polishedPath=shotPath+".synthetic-scan-polished.ark";V savePolished=V::makeObj();savePolished.set("path",V::makeStr(polishedPath));runTool("doc_save",savePolished);verify(!g_error,"Polished document save failed");
        fresh();SetWindowTextW(g_chatInput,L"");g_dialogSmoke=0;openDocumentPath089(polishedPath);verify(!g_error&&g_doc.features.size()==2&&stagedText().empty(),"A worked scan reopened with a choice or an agent task");
        g_status="Scan open UI passed / Open as scanned with measured colour / cancelled choice / dropped Polish staged offline / Tools command / worked document opens directly";g_error=false;
    }catch(const std::exception& error){return failure(stage,error.what());}
}
