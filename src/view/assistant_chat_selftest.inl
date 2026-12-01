// Render the actual native controls, including children of a hidden test window.
// PrintWindow alone can return an all-black success for a hidden child HWND.
static Image captureChat(HWND window,const std::string& path,bool live=false){
    RECT r{};GetClientRect(window,&r);int w=r.right,h=r.bottom;HDC screen=GetDC(window),dc=CreateCompatibleDC(screen);BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* pixels=nullptr;HBITMAP bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0);auto old=SelectObject(dc,bitmap);
    std::function<void(HWND)> render=[&](HWND control){RECT bounds{};GetClientRect(control,&bounds);int saved=SaveDC(dc);IntersectClipRect(dc,0,0,bounds.right,bounds.bottom);SendMessageW(control,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT|PRF_ERASEBKGND);for(HWND child=GetWindow(control,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)){if(!(GetWindowLongPtr(child,GWL_STYLE)&WS_VISIBLE))continue;POINT offset{};MapWindowPoints(child,control,&offset,1);int childState=SaveDC(dc);OffsetViewportOrgEx(dc,offset.x,offset.y,nullptr);render(child);RestoreDC(dc,childState);}RestoreDC(dc,saved);};
    if(live)BitBlt(dc,0,0,w,h,screen,0,0,SRCCOPY);else render(window);
    Image image;image.w=w;image.h=h;image.px.resize((size_t)w*h*3);for(size_t i=0;i<(size_t)w*h;++i){auto* p=(unsigned char*)pixels+i*4;image.px[i*3]=p[2];image.px[i*3+1]=p[1];image.px[i*3+2]=p[0];}if(!path.empty())writePNG(path.c_str(),image);SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(window,screen);return image;
}
static LRESULT CALLBACK chatScrollPaintProbe(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){if(m==WM_PAINT)++*(int*)data;return DefSubclassProc(w,m,wp,lp);}
#include "claude_reconnect_selftest_071d.inl"
static int testAssistantChat(const std::string& path){
    using namespace assistant_chat;
    auto fail=[&](int code,const char* text){std::fprintf(stderr,"Conversation check %d: %s\n",code,text);return code;};
    testing=true;g_assistantDockOpen=true;g_toolsOpen=false;g_teamMode=false;g_chatBusy=false;g_assistantResponseFinished=false;g_assistantResponseError=false;*g_assistantCancel=false;g_activeToolName.clear();
    {
        arkjson::Value batch,applied;
        arkjson::parse(R"({"isError":false,"structuredContent":{"revision":12,"results":[{"isError":false},{"tool":"object_context","isError":true,"structuredContent":{"error_code":"QUERY_BATCH_ROW_TOO_LARGE"}}]}})",batch);
        arkjson::parse(R"({"isError":false,"structuredContent":{"revision":12}})",applied);
        g_chatLog.clear();
        for(const auto& tool:std::vector<std::pair<std::string,arkjson::Value>>{{"doc_apply",applied},{"query_batch",batch}}){
            g_chatLog.push_back({"Action","Tool: "+tool.first});
            auto update=std::make_unique<UiChatEvent>();update->epoch=g_documentEpoch;update->completedTool=tool.first;
            update->text=assistantToolOutcome(tool.first,tool.second);
            SendMessageW(g_window,WM_ARK_CHAT,0,(LPARAM)update.release());
        }
        if(g_chatLog.size()!=2||g_chatLog[0].second!="Tool: doc_apply / succeeded / revision 12"||
            g_chatLog[1].second.find("1/2 reads succeeded / revision 12 / object_context exceeded the requested size")==std::string::npos)
            return fail(883,"Chat must show the committed revision and the partial verification on their actual action rows");
        arkjson::Value mixed;
        arkjson::parse(R"({"isError":false,"structuredContent":{"revision":18,"results":[{"tool":"assembly_info","isError":false,"structuredContent":{"delivery":"outline","complete":false}},{"tool":"doc_info","isError":false},{"tool":"bom_inspect","isError":true,"structuredContent":{"error_code":"BOM_SELECTION_NOT_COUNTED","error":"Choose a counted physical definition."}}]}})",mixed);
        const auto mixedLabel=assistantToolOutcome("query_batch",mixed);
        if(mixedLabel.find("2/3 reads succeeded / revision 18 / 1 outline available / bom_inspect / Choose a counted physical definition.")==std::string::npos)
            return fail(883,"Chat must distinguish retained outlines from the tool that actually rejected its inputs");
        arkjson::Value page;
        arkjson::parse(R"({"isError":false,"structuredContent":{"revision":18,"delivery":"selection","complete":true,"values":{"instances[0].name":"Fixture part"}}})",page);
        g_chatLog[1]={"Action",assistantToolOutcome("query_batch",page)};
        g_chatLog.push_back({"Action",mixedLabel});
        g_chatBusy=true;g_assistantStatus="Round 3 / waiting for model";layout();sync(true);
        captureChat(window,path+".tool-outcomes.png");
        g_chatBusy=false;g_assistantStatus.clear();
    }
    if(!assistantResumeRequest(" Resume! ")||!assistantResumeRequest("continua")||assistantResumeRequest("resume o estado do projeto")||assistantResumeRequest("summarize"))return fail(835,"Explicit continuation must differ from a summary request");
    g_singleGoal="Improve the equipment display while preserving its mechanical assembly and existing connections.";
    g_chatLog={{"You","Make the display easier to read.\n\nKeep the current mechanical assembly."},{"ARK","I will inspect the display and its connections first.\n\nThe mechanical assembly will stay editable."},{"Action","Inspecting the selected display and its authored references."},{"ARK","The display layout is ready.\n\nPlease confirm the screen dimensions before I continue.\nPortugu\xc3\xaas: a\xc3\xa7\xc3\xa3o, dimens\xc3\xb5" "es / \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e."}};
    if(activity().title!="Ready")return fail(801,"Initial state");
    {const auto savedConfig=g_assistantConfig;const bool connected=g_authStatus.connected,busy=g_authBusy;
     g_assistantConfig=assistantProviderPreset("claude-code");g_authStatus.connected=true;g_authBusy=true;
     if(assistantAccountLabel071()!="Claude Code")return fail(849,"A connected ChatGPT account masked the selected Claude Code route");
     g_authBusy=false;const auto savedLog=g_chatLog;g_assistantResponseError=true;g_assistantResponseFinished=true;
     g_chatLog={{"Error","Claude Code / context_limit / terminal_reason=prompt_too_long. Claude Code rejected the request because its context is too large. Start a fresh ARK chat for the remaining task and inspect the current design; the drawing and committed edits are retained."}};
     layout();sync(true);captureChat(window,path+".claude-context-error.png");
     // 076A: the host error text precedes the run's provider reasoning in an Error row.
     attachChatReasoning(0,"Provider reasoning returned before the host stopped the run.",chatReasoningHidden);layout();sync(true);
     {const auto& b=bubbles.front();RECT text{};if(!b.noteAfter||!b.edit||!GetWindowRect(b.edit,&text))return fail(870,"Error row lost its text control or reasoning placement");MapWindowPoints(nullptr,viewport,(POINT*)&text,2);RECT row=toggleRect(b);OffsetRect(&row,0,-scroll);
      if(row.top<text.bottom-4)return fail(871,"Provider reasoning is drawn between the Error header and the host error text");}
     captureChat(window,path+".error-reasoning-order.png");g_chatReasoningNotes.clear();
     g_chatLog=savedLog;g_assistantResponseError=false;g_assistantResponseFinished=false;g_assistantConfig=savedConfig;g_authStatus.connected=connected;g_authBusy=busy;}
    if(const int result=testClaudeReconnect071(path))return result;
    g_chatBusy=true;g_assistantStatus="Thinking...";if(activity().title!="Thinking")return fail(802,"Provider phase");
    g_activeToolName="object_context";if(activity().title!="Working")return fail(803,"Tool phase");g_activeToolName.clear();
    g_assistantStatus="HTTP 503 / retry 1";if(activity().title!="Waiting for the connection")return fail(804,"Retry phase");
    *g_assistantCancel=true;if(activity().title!="Stopping")return fail(805,"Cancellation in flight");g_chatBusy=false;g_assistantResponseFinished=true;if(activity().title!="Stopped")return fail(806,"Cancellation complete");
    *g_assistantCancel=false;g_assistantResponseError=true;if(activity().title!="Interrupted")return fail(807,"Failure phase");g_assistantResponseError=false;
    if(activity().title!="Reply ready")return fail(808,"A reply is not proof of goal completion");
    // 076A: a finished run that left actions unrated says so in its final status.
    g_assistantFeedbackPending=2;{const auto state=activity();if(state.title!="Feedback pending"||state.detail.rfind("Reply ready.",0)!=0||state.detail.find("Tool feedback is still pending for 2 actions of this run")==std::string::npos||state.color!=attentionInk)return fail(872,"A finished run with pending tool feedback must show it in its final status");}
    layout();sync(true);captureChat(window,path+".feedback-pending.png");g_assistantFeedbackPending=0;
    g_chatLog.back().second="review_pending: BOM review pending. Two definitions lack internal identity; previous CAD work is retained.";
    if(activity().title!="BOM review pending"||messageText(g_chatLog.back()).rfind("review_pending:",0)==0)return fail(834,"Recoverable BOM stop must not appear as Interrupted or completed");
    layout();sync(true);captureChat(window,path+".bom-review-pending.png");
    g_chatLog.back().second="needs_input: What are the display width and height?\n\nThe existing mounting points have been retained.";
    if(activity().title!="Waiting for your input")return fail(809,"Explicit input request");
    layout();sync(true);if(!window||bubbles.size()!=g_chatLog.size())return fail(810,"Native controls unavailable");
    for(const auto& b:bubbles)if(b.bodyHeight>250)return fail(828,"Short messages incorrectly measured as tall blank balloons");
    // Provider progress continues while Studio is minimized. RichEdit can retain
    // the initial 1px wrapping during WM_SIZE until its layout is explicitly
    // refreshed; a later paint cannot repair an already cached bubble height.
    {const auto savedLog=g_chatLog;const bool visible=IsWindowVisible(g_window)!=FALSE;
     ShowWindow(g_window,SW_SHOWNOACTIVATE);ShowWindow(g_window,SW_MINIMIZE);
     g_chatBusy=true;g_assistantStatus="Thinking...";std::string progress;
     for(int i=0;i<30;++i)progress+="Synthetic progress: inspecting an editable assembly and its references. ";
     g_chatLog.push_back({"ARK",progress+"\nEND OF BACKGROUND RESPONSE"});sync(true);
     ShowWindow(g_window,SW_RESTORE);layout();sync(true);SendMessage(window,WM_COMMAND,2,0);
     RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
     const int actual=textHeight(bubbles.back().edit),cachedHeight=bubbles.back().bodyHeight;
     captureChat(window,path+".background-restore.png");
     if(std::abs(actual-cachedHeight)>2){std::fprintf(stderr,"Restored response chars=%d lines=%lld cached=%d actual=%d\n",GetWindowTextLengthW(bubbles.back().edit),(long long)SendMessage(bubbles.back().edit,EM_GETLINECOUNT,0,0),cachedHeight,actual);return fail(844,"Background message retained stale wrapping and a blank oversized bubble");}
     HWND reader=bubbles.back().edit;SendMessage(reader,EM_SETSEL,10,42);
     for(int cycle=0;cycle<3;++cycle){ShowWindow(g_window,SW_MINIMIZE);
         g_chatLog.back().second+="\nUpdated progress while minimized.\nEND OF BACKGROUND RESPONSE";sync(true);
         ShowWindow(g_window,SW_RESTORE);layout();sync(true);CHARRANGE selection{};SendMessage(reader,EM_EXGETSEL,0,(LPARAM)&selection);
         if(bubbles.back().edit!=reader||selection.cpMin!=10||selection.cpMax!=42||std::abs(textHeight(reader)-bubbles.back().bodyHeight)>2)return fail(845,"Background updates lost selection or retained stale height");}
     SendMessage(window,WM_COMMAND,2,0);SetWindowPos(g_window,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
     const bool savedSwap=g_swap;g_swap=true;HDC dc=GetDC(g_window);
     for(int frame=0;frame<4;++frame){drawFrame(dc);MSG message{};while(PeekMessage(&message,nullptr,0,0,PM_REMOVE)){if(message.message!=WM_QUIT){TranslateMessage(&message);DispatchMessage(&message);}}}
     glFinish();DwmFlush();ReleaseDC(g_window,dc);g_swap=savedSwap;
     auto live=captureChat(window,path+".background-restore-live.png",true);POINT tail{};
     SendMessage(reader,EM_POSFROMCHAR,(WPARAM)&tail,SendMessage(reader,EM_LINEINDEX,SendMessage(reader,EM_GETLINECOUNT,0,0)-1,0));MapWindowPoints(reader,window,&tail,1);
     int glyphs=0;for(int y=std::max(0L,tail.y);y<std::min((LONG)live.h,tail.y+25);++y)for(int x=std::max(0L,tail.x);x<std::min((LONG)live.w,tail.x+280);++x){size_t p=((size_t)y*live.w+x)*3;if(live.px[p]>150&&live.px[p+1]>150&&live.px[p+2]>150)++glyphs;}
     if(tail.y<g_chatHeaderHeight||tail.y+18>live.h||glyphs<60)return fail(846,"Restored background response has no visible final text after GL swaps");
     std::fprintf(stdout,"Background response: cached=%d actual=%d; three further minimized updates retain selection; visible final-line glyph pixels=%d\n",cachedHeight,actual,glyphs);
     g_chatBusy=false;if(!visible)ShowWindow(g_window,SW_HIDE);g_chatLog=savedLog;sync(true);}
    // Native selection verifies Unicode/newlines without replacing the user's clipboard.
    scroll=bubbles[1].box.top;place();HWND text=bubbles[1].edit;SendMessage(text,EM_SETSEL,0,-1);std::vector<wchar_t> selected(10000);SendMessageW(text,EM_GETSELTEXT,0,(LPARAM)selected.data());
    if(std::wstring(selected.data()).find(L"mechanical assembly")==std::wstring::npos)return fail(811,"Selectable message");
    if(!(GetWindowLongPtr(text,GWL_STYLE)&ES_READONLY))return fail(812,"Transcript must be read-only");
    auto copied=transcript();if(copied.find(L"GOAL\r\n")!=0||copied.find(L"\r\n\r\nKeep the current") == std::wstring::npos)return fail(813,"Copy preserves goal and paragraphs");
    const std::string international="Portugu\xc3\xaas: a\xc3\xa7\xc3\xa3o, dimens\xc3\xb5" "es / \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e.";
    g_chatLog.push_back({"ARK",international});sync(true);SendMessage(window,WM_COMMAND,2,0);HWND unicodeReader=bubbles.back().edit;SendMessage(unicodeReader,EM_SETSEL,0,-1);std::fill(selected.begin(),selected.end(),0);SendMessageW(unicodeReader,EM_GETSELTEXT,0,(LPARAM)selected.data());
    if(std::wstring(selected.data())!=wide(international)||transcript().find(wide(international))==std::wstring::npos)return fail(843,"Native selection or transcript lost Unicode text");
    captureChat(window,path+".unicode.png");
    for(auto size:std::vector<std::pair<int,int>>{{1440,900},{3556,1000},{1180,800},{1100,760}}){
        RECT frame{0,0,size.first,size.second};AdjustWindowRect(&frame,WS_OVERLAPPEDWINDOW,FALSE);SetWindowPos(g_window,nullptr,0,0,frame.right-frame.left,frame.bottom-frame.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);winW=size.first;winH=size.second;layout();sync(true);
        if(pageHeight()<70)return fail(814,"Compact conversation must leave room for readable messages");
        RECT goalBounds{};GetClientRect(goalEdit,&goalBounds);POINT tail{};SendMessage(goalEdit,EM_POSFROMCHAR,(WPARAM)&tail,GetWindowTextLengthW(goalEdit)-1);
        if(tail.y+22>goalBounds.bottom){
            if(!(GetWindowLongPtr(goalEdit,GWL_STYLE)&WS_VSCROLL))return fail(829,"Collapsed goal has no scrollbar");
            SendMessage(goalEdit,WM_VSCROLL,SB_BOTTOM,0);SendMessage(goalEdit,EM_POSFROMCHAR,(WPARAM)&tail,GetWindowTextLengthW(goalEdit)-1);
            if(tail.y<0||tail.y+22>goalBounds.bottom)return fail(837,"Complete goal is not reachable through its own scrollbar");
            SendMessage(goalEdit,WM_VSCROLL,SB_TOP,0);
        }
        scroll=0;place();RECT before{};GetWindowRect(goalEdit,&before);SendMessage(viewport,WM_VSCROLL,SB_BOTTOM,0);RECT after{};GetWindowRect(goalEdit,&after);if(!EqualRect(&before,&after)||scroll<=0)return fail(815,"Goal must remain pinned while scrolling");
        captureChat(window,path+".conversation-"+std::to_string(size.first)+".png");
    }
    scroll=0;place();int reading=scroll;g_chatLog.push_back({"ARK","New progress must not pull you away from the message you are reading."});sync(true);if(scroll!=reading)return fail(816,"Scroll was stolen by new progress");
    SendMessage(window,WM_COMMAND,2,0);if(scroll!=std::max(0,total-pageHeight()))return fail(817,"Latest button");
    g_chatLog.push_back({"ARK",std::string(18000,'W')+"\nEND OF COMPLETE MESSAGE"});sync(true);if(transcript().find(L"END OF COMPLETE MESSAGE")==std::wstring::npos||GetWindowTextLengthW(bubbles.back().edit)<18000)return fail(818,"Long message was truncated");
    // A retained string is not evidence that Latest actually displays its end.
    // Fixed per-line height estimates accumulate into a completely blank tail.
    {HWND reader=bubbles.back().edit;POINT tail{};SendMessage(reader,EM_POSFROMCHAR,(WPARAM)&tail,GetWindowTextLengthW(reader)-1);MapWindowPoints(reader,viewport,&tail,1);
     captureChat(window,path+".latest-long-reply.png");
     if(tail.y<0||tail.y+18>pageHeight()){std::fprintf(stderr,"Latest tail y=%ld page=%d body=%d lines=%lld scroll=%d\n",tail.y,pageHeight(),bubbles.back().bodyHeight,(long long)SendMessage(reader,EM_GETLINECOUNT,0,0),scroll);return fail(836,"Latest scrolled past the text into a blank message tail");}}
    g_chatLog.pop_back();sync(true);
    // Exercise real WM_PAINT after wheel/scrollbar moves. WM_PRINTCLIENT alone
    // always produces fresh pixels and cannot detect stale on-screen child text.
    {auto savedLog=g_chatLog;std::string longReply;for(int i=0;i<90;++i)longReply+="Paragraph "+std::to_string(i)+": readable scrolling text with enough width to wrap naturally.\n\n";
     g_chatLog={{"You","Inspect the scroll without changing this fixture."},{"ARK",longReply}};sync(true);scroll=bubbles.back().box.top+30;place();HWND reader=bubbles.back().edit;if(!reader)return fail(830,"Scrollable text control missing");
     bool wasVisible=IsWindowVisible(g_window)!=FALSE;ShowWindow(g_window,SW_SHOWNOACTIVATE);RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
     int paints=0;SetWindowSubclass(reader,chatScrollPaintProbe,2,(DWORD_PTR)&paints);
     for(int i=0;i<12;++i){paints=0;SendMessage(reader,WM_MOUSEWHEEL,MAKEWPARAM(0,(SHORT)(i%2?WHEEL_DELTA:-WHEEL_DELTA)),0);if(!paints)return fail(831,"Wheel left visible RichEdit pixels unpainted");}
     paints=0;SendMessage(viewport,WM_VSCROLL,SB_LINEDOWN,0);if(!paints)return fail(832,"Scrollbar left visible RichEdit pixels unpainted");
     SendMessage(reader,EM_SETSEL,0,24);CHARRANGE selection{};SendMessage(reader,EM_EXGETSEL,0,(LPARAM)&selection);SendMessage(viewport,WM_VSCROLL,SB_LINEDOWN,0);CHARRANGE after{};SendMessage(reader,EM_EXGETSEL,0,(LPARAM)&after);if(selection.cpMin!=after.cpMin||selection.cpMax!=after.cpMax)return fail(833,"Scroll repaint changed selection");
     captureChat(window,path+".scroll-long-reply.png");RemoveWindowSubclass(reader,chatScrollPaintProbe,2);
     // Updating a later message keeps the reader's selection, HWND and position.
     g_chatLog.push_back({"Action","Progress while reading an earlier response."});sync(true);
     const int readingScroll=scroll;HWND readingControl=reader;SendMessage(reader,EM_SETSEL,10,24);
     g_chatLog.back().second+=" Updated detail.";sync(true);SendMessage(readingControl,EM_EXGETSEL,0,(LPARAM)&after);
     if(bubbles[1].edit!=readingControl||scroll!=readingScroll||after.cpMin!=10||after.cpMax!=24)return fail(838,"Updating later progress disrupted the reader");
     g_chatLog[1].second+="Updated response end.";sync(true);SendMessage(readingControl,EM_EXGETSEL,0,(LPARAM)&after);
     if(bubbles[1].edit!=readingControl||scroll!=readingScroll||after.cpMin!=10||after.cpMax!=24)return fail(839,"Updating a response lost its native selection");
     int offsetBefore=scroll-bubbles[1].box.top;
     for(int i=0;i<30;++i)g_chatLog[0].second+="\nEarlier context expanded without replacing the response being read.";
     sync(true);SendMessage(readingControl,EM_EXGETSEL,0,(LPARAM)&after);
     if(bubbles[1].edit!=readingControl||scroll-bubbles[1].box.top!=offsetBefore||after.cpMin!=10||after.cpMax!=24)return fail(841,"Earlier content updates moved the reading anchor or lost selection");
     // Inspect real window pixels after repeated GL swaps, without asking the
     // controls to paint into a synthetic DC. Only this fixture is captured.
     g_chatLog.pop_back();g_chatLog[1].second+="\nEND OF LIVE RESPONSE";sync(true);SendMessage(window,WM_COMMAND,2,0);
     SetWindowPos(g_window,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
     const bool previousSwap=g_swap;g_swap=true;HDC liveDc=GetDC(g_window);for(int i=0;i<12;++i){drawFrame(liveDc);MSG message{};while(PeekMessage(&message,nullptr,0,0,PM_REMOVE)){if(message.message==WM_QUIT)continue;TranslateMessage(&message);DispatchMessage(&message);}}glFinish();DwmFlush();ReleaseDC(g_window,liveDc);g_swap=previousSwap;
     auto live=captureChat(window,path+".live-after-swaps.png",true);reader=bubbles[1].edit;
     POINT line{};SendMessage(reader,EM_POSFROMCHAR,(WPARAM)&line,SendMessage(reader,EM_LINEINDEX,SendMessage(reader,EM_GETLINECOUNT,0,0)-1,0));MapWindowPoints(reader,window,&line,1);
     int glyphs=0;for(int y=std::max(0L,line.y);y<std::min((LONG)live.h,line.y+25);++y)for(int x=std::max(0L,line.x);x<std::min((LONG)live.w,line.x+240);++x){size_t p=((size_t)y*live.w+x)*3;if(live.px[p]>150&&live.px[p+1]>150&&live.px[p+2]>150)++glyphs;}
     if(line.y<g_chatHeaderHeight||line.y+18>live.h||glyphs<60)return fail(840,"Latest text disappeared after live GL frames");
     for(HWND control:{copyButton,latestButton,detailsButton,expandButton}){RECT button{};GetWindowRect(control,&button);MapWindowPoints(nullptr,window,(POINT*)&button,2);int textPixels=0,darkPixels=0;
         // Expand is disabled only while it cannot widen the dock (the 1100 px
         // layout above); its label is then painted in the faint disabled ink.
         const bool inert=control==expandButton&&!IsWindowEnabled(control);if(inert&&(g_chatExpanded||chatDockCanExpand()))return fail(850,"Expand disabled although the dock can widen");const int lit=inert?100:150;
         for(int y=button.top;y<button.bottom;++y)for(int x=button.left;x<button.right;++x){if(x<0||y<0||x>=live.w||y>=live.h)continue;size_t p=((size_t)y*live.w+x)*3;if(live.px[p]>lit&&live.px[p+1]>lit&&live.px[p+2]>lit)++textPixels;if(live.px[p]<90&&live.px[p+1]<90&&live.px[p+2]<90)++darkPixels;}
         if(textPixels<20||darkPixels<500)return fail(842,"Conversation action disappeared or painted as a blank native button");}
     if(!wasVisible)ShowWindow(g_window,SW_HIDE);g_chatLog=std::move(savedLog);sync(true);}
    for(int i=0;i<220;++i)g_chatLog.push_back({"Action","Progress message "+std::to_string(i)});sync(true);if(bubbles.size()!=g_chatLog.size()||std::count_if(bubbles.begin(),bubbles.end(),[](const auto& b){return b.edit!=nullptr;})>8)return fail(827,"Long history was truncated or native controls were not virtualized");
    g_chatLog.resize(5);sync(true);
    g_teamMode=true;g_teamStarted=true;g_teamGoal="Review the display, its mounts and the cable connections.";g_teamSnapshot={};
    if(activity().title!="Stopped / awaiting continuation")return fail(819,"Idle team falsely completed");
    g_teamSnapshot.running=true;if(activity().title!="Thinking")return fail(820,"Active team");
    g_teamSnapshot.paused=true;if(activity().title!="Paused")return fail(821,"Paused team");g_teamSnapshot.paused=false;g_teamSnapshot.running=false;
    g_teamSnapshot.goalDeclared=true;g_teamSnapshot.goalState=AgentGoalState::NeedsInput;g_teamSnapshot.goalSummary="Confirm the available clearance behind the screen.";if(activity().title!="Waiting for your input")return fail(822,"Team needs input");
    sync(true);captureChat(window,path+".team-needs-input.png");
    g_teamSnapshot.goalState=AgentGoalState::Completed;if(activity().title!="Goal reported complete")return fail(823,"Explicit team completion");
    SendMessage(window,WM_COMMAND,3,0);sync(true);if(!g_chatAgentDetails||(GetWindowLongPtr(viewport,GWL_STYLE)&WS_VISIBLE))return fail(824,"Agent controls toggle");
    // Right dock: Expand widens the conversation column; the viewport stays usable beside it.
    // At the 1100 px layout Expand cannot widen the dock: it must stay inert, and
    // expansion is checked at the first fixture width where the dock can widen.
    SendMessage(window,WM_COMMAND,3,0);
    for(auto size:std::vector<std::pair<int,int>>{{1440,900},{3556,1000}}){if(g_chatExpanded||chatDockCanExpand())break;
        const int before=assistantDockWidth();SendMessage(window,WM_COMMAND,4,0);layout();sync(true);if(g_chatExpanded||assistantDockWidth()!=before)return fail(870,"Inert Expand changed the dock");
        RECT frame{0,0,size.first,size.second};AdjustWindowRect(&frame,WS_OVERLAPPEDWINDOW,FALSE);SetWindowPos(g_window,nullptr,0,0,frame.right-frame.left,frame.bottom-frame.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);winW=size.first;winH=size.second;layout();sync(true);}
    const int normalWidth=chatDockNormalWidth();
    if(!g_chatExpanded)SendMessage(window,WM_COMMAND,4,0);layout();sync(true);
    {RECT bounds{};GetWindowRect(window,&bounds);MapWindowPoints(nullptr,g_window,(POINT*)&bounds,2);const auto dock=chatDockGeometry();
     if(!g_chatExpanded||assistantDockWidth()<=normalWidth||pageHeight()<70||viewW<200||viewX+viewW>dock.x||bounds.left<dock.x||bounds.right>winW||bounds.top<viewY||bounds.bottom>winH-32)return fail(825,"Expanded conversation");}
    scroll=0;place();captureChat(window,path+".expanded.png");
    {HDC dc=GetDC(g_window);drawFrame(dc);ReleaseDC(g_window,dc);const float dockX=(float)(winW-assistantDockWidth());
     if(std::any_of(g_zones.begin(),g_zones.end(),[&](const Zone& z){return (z.id==179||z.id==191||(z.id>=560&&z.id<=562))&&z.x+z.w>dockX;}))return fail(847,"CAD navigation or appearance controls overlap the expanded conversation");}
    g_assistantDockOpen=false;sync(true);if(GetWindowLongPtr(window,GWL_STYLE)&WS_VISIBLE)return fail(826,"Hidden dock still visible");
    g_assistantDockOpen=true;setChatDockMode(0);layout();sync(true);if(GetWindowLongPtr(window,GWL_STYLE)&WS_VISIBLE||assistantDockWidth()!=chatDockRailWidth())return fail(848,"Rail must hide the conversation and keep only the thin dock");
    g_chatExpanded=false;setChatDockMode(1);g_teamStarted=false;g_teamMode=false;layout();sync(true);g_teamSnapshot={};DestroyWindow(window);testing=false;
    std::puts("Conversation UI: status lifecycle, pinned goal, selection, Unicode, paragraphs, long reply, scroll retention, latest, agents and expansion passed.");return 0;
}
