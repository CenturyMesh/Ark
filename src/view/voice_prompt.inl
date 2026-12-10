// #72 voice prompt. The microphone fills the composer; the user reviews and
// sends. Engines, chosen explicitly in Voice settings and never swapped silently:
//  local     - the Windows speech recognizer (SAPI dictation, in process, offline);
//  connector - a recording sent to the user's OpenAI-compatible transcription
//              route (assistantVoiceTranscriptionConfig), only after consent
//              for that exact host.
namespace voice_prompt {
enum class State {Idle,Recording,Transcribing};
static State state=State::Idle;
// Persisted with the UI settings (g_voiceSettings).
static std::string &engine=g_voiceSettings.engine,&model=g_voiceSettings.model,&language=g_voiceSettings.language,&consentHost=g_voiceSettings.consentHost;
static std::string activeEngine,activeHost,heard,hypothesis;
static AssistantConfig activeRoute; // the consented route of the current recording
static ULONGLONG started=0;static unsigned serial=0;
static constexpr int kMic=44450,kDiscard=44451,kSettings=44452;
static constexpr UINT WM_ARK_VOICE_SAPI=WM_APP+60,WM_ARK_VOICE_TEXT=WM_APP+61;
static int localOverride=-1; // self-test: forces the local recognizer count
static std::optional<std::vector<std::int16_t>> testSamples;static AssistantVoiceTransport testTransport;
struct Result {unsigned serial=0;std::string text,error;};
// ---- local recognizer (SAPI 5.4 in-process dictation)
struct Sapi {HRESULT com=E_FAIL;ISpRecognizer* recognizer=nullptr;ISpRecoContext* context=nullptr;ISpRecoGrammar* grammar=nullptr;
    void release(){if(grammar){grammar->SetDictationState(SPRS_INACTIVE);grammar->Release();grammar=nullptr;}if(context){context->SetNotifySink(nullptr);context->Release();context=nullptr;}if(recognizer){recognizer->Release();recognizer=nullptr;}if(SUCCEEDED(com))CoUninitialize();com=E_FAIL;}};
static Sapi sapi;
static std::string utf8(const wchar_t* text){if(!text)return {};const int n=WideCharToMultiByte(CP_UTF8,0,text,-1,nullptr,0,nullptr,nullptr);if(n<=1)return {};std::string out((size_t)n-1,'\0');WideCharToMultiByte(CP_UTF8,0,text,-1,out.data(),n,nullptr,nullptr);return out;}
static ISpObjectToken* defaultToken(const wchar_t* category){
    ISpObjectTokenCategory* list=nullptr;if(FAILED(CoCreateInstance(CLSID_SpObjectTokenCategory,nullptr,CLSCTX_ALL,IID_ISpObjectTokenCategory,(void**)&list)))return nullptr;
    wchar_t* id=nullptr;const bool found=SUCCEEDED(list->SetId(category,FALSE))&&SUCCEEDED(list->GetDefaultTokenId(&id))&&id;list->Release();if(!found)return nullptr;
    ISpObjectToken* token=nullptr;if(FAILED(CoCreateInstance(CLSID_SpObjectToken,nullptr,CLSCTX_ALL,IID_ISpObjectToken,(void**)&token))||FAILED(token->SetId(nullptr,id,FALSE))){if(token)token->Release();token=nullptr;}
    CoTaskMemFree(id);return token;
}
// Installed SAPI dictation recognizers (none on a system without a speech pack).
static size_t localRecognizers(){
    if(localOverride>=0)return (size_t)localOverride;
    const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);size_t count=0;
    ISpObjectTokenCategory* list=nullptr;IEnumSpObjectTokens* tokens=nullptr;
    if(SUCCEEDED(CoCreateInstance(CLSID_SpObjectTokenCategory,nullptr,CLSCTX_ALL,IID_ISpObjectTokenCategory,(void**)&list))&&SUCCEEDED(list->SetId(SPCAT_RECOGNIZERS,FALSE))&&SUCCEEDED(list->EnumTokens(nullptr,nullptr,&tokens))&&tokens){ULONG n=0;if(SUCCEEDED(tokens->GetCount(&n)))count=n;}
    if(tokens)tokens->Release();if(list)list->Release();if(SUCCEEDED(com))CoUninitialize();return count;
}
static void startLocal(){
    sapi.com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    auto need=[](HRESULT result,const char* what){if(FAILED(result)){sapi.release();throw std::runtime_error(what);}};
    need(CoCreateInstance(CLSID_SpInprocRecognizer,nullptr,CLSCTX_INPROC_SERVER,IID_ISpRecognizer,(void**)&sapi.recognizer),"The Windows speech recognizer could not start.");
    if(ISpObjectToken* engineToken=defaultToken(SPCAT_RECOGNIZERS)){const HRESULT set=sapi.recognizer->SetRecognizer(engineToken);engineToken->Release();need(set,"The Windows speech recognizer could not load its language.");}
    else need(E_FAIL,"No Windows speech recognizer is installed.");
    ISpObjectToken* audio=defaultToken(SPCAT_AUDIOIN);if(!audio)need(E_FAIL,"No microphone is available to the Windows speech recognizer.");
    const HRESULT input=sapi.recognizer->SetInput(audio,TRUE);audio->Release();need(input,"The Windows speech recognizer could not open the microphone. Check Settings > Privacy > Microphone.");
    need(sapi.recognizer->CreateRecoContext(&sapi.context),"The Windows speech recognizer could not start.");
    need(sapi.context->SetNotifyWindowMessage(g_window,WM_ARK_VOICE_SAPI,0,0),"The Windows speech recognizer could not start.");
    const ULONGLONG interest=SPFEI(SPEI_RECOGNITION)|SPFEI(SPEI_HYPOTHESIS)|SPFEI(SPEI_FALSE_RECOGNITION);need(sapi.context->SetInterest(interest,interest),"The Windows speech recognizer could not start.");
    need(sapi.context->CreateGrammar(1,&sapi.grammar),"The Windows speech recognizer could not start.");
    need(sapi.grammar->LoadDictation(nullptr,SPLO_STATIC),"This Windows speech recognizer has no dictation grammar.");
    need(sapi.grammar->SetDictationState(SPRS_ACTIVE),"The Windows speech recognizer could not start dictation.");
    need(sapi.recognizer->SetRecoState(SPRST_ACTIVE),"The Windows speech recognizer could not start listening.");
}
// Final phrases collect in `heard`; the composer gets them on Stop.
static void sapiEvents(){
    if(!sapi.context)return;SPEVENT event{};ULONG fetched=0;
    while(sapi.context&&sapi.context->GetEvents(1,&event,&fetched)==S_OK&&fetched){
        if((event.eEventId==SPEI_RECOGNITION||event.eEventId==SPEI_HYPOTHESIS)&&event.elParamType==SPET_LPARAM_IS_OBJECT&&event.lParam){
            ISpRecoResult* result=nullptr;if(SUCCEEDED(((IUnknown*)event.lParam)->QueryInterface(IID_ISpRecoResult,(void**)&result))&&result){
                wchar_t* text=nullptr;if(SUCCEEDED(result->GetText(SP_GETWHOLEPHRASE,SP_GETWHOLEPHRASE,TRUE,&text,nullptr))&&text){const auto phrase=utf8(text);CoTaskMemFree(text);
                    if(event.eEventId==SPEI_RECOGNITION){if(!phrase.empty()){if(!heard.empty())heard+=' ';heard+=phrase;}hypothesis.clear();}else hypothesis=phrase;}
                result->Release();}}
        if(event.elParamType==SPET_LPARAM_IS_OBJECT&&event.lParam)((IUnknown*)event.lParam)->Release();
        else if((event.elParamType==SPET_LPARAM_IS_POINTER||event.elParamType==SPET_LPARAM_IS_STRING)&&event.lParam)CoTaskMemFree((void*)event.lParam);
        event={};fetched=0;
    }
    g_studioFrameRequested=true;
}
// ---- microphone capture for connector transcription (16 kHz mono PCM)
static HWAVEIN wave=nullptr;static std::array<WAVEHDR,4> headers{};static std::array<std::vector<std::int16_t>,4> buffers;static std::vector<std::int16_t> samples;
static void consume(WAVEHDR& header){if(header.dwUser)return;header.dwUser=1;const size_t count=header.dwBytesRecorded/2;const size_t room=(size_t)assistantVoiceSampleRate*assistantVoiceMaxSeconds-std::min(samples.size(),(size_t)assistantVoiceSampleRate*assistantVoiceMaxSeconds);samples.insert(samples.end(),(const std::int16_t*)header.lpData,(const std::int16_t*)header.lpData+std::min(count,room));}
static void startCapture(){
    samples.clear();if(testSamples)return;
    WAVEFORMATEX format{};format.wFormatTag=WAVE_FORMAT_PCM;format.nChannels=1;format.nSamplesPerSec=assistantVoiceSampleRate;format.wBitsPerSample=16;format.nBlockAlign=2;format.nAvgBytesPerSec=assistantVoiceSampleRate*2;
    const MMRESULT opened=waveInOpen(&wave,WAVE_MAPPER,&format,(DWORD_PTR)g_window,0,CALLBACK_WINDOW);
    if(opened!=MMSYSERR_NOERROR){wave=nullptr;throw std::runtime_error("No microphone could be opened (code "+std::to_string(opened)+"). Connect one and allow desktop apps to use it in Settings > Privacy > Microphone.");}
    for(size_t i=0;i<headers.size();++i){buffers[i].assign(assistantVoiceSampleRate/4,0);headers[i]={};headers[i].lpData=(LPSTR)buffers[i].data();headers[i].dwBufferLength=(DWORD)(buffers[i].size()*2);waveInPrepareHeader(wave,&headers[i],sizeof(WAVEHDR));waveInAddBuffer(wave,&headers[i],sizeof(WAVEHDR));}
    if(waveInStart(wave)!=MMSYSERR_NOERROR){for(auto& header:headers)waveInUnprepareHeader(wave,&header,sizeof(WAVEHDR));waveInClose(wave);wave=nullptr;throw std::runtime_error("The microphone could not start recording.");}
}
static void stopCapture(){
    if(!wave)return;waveInStop(wave);waveInReset(wave);
    for(auto& header:headers){if(header.dwFlags&WHDR_DONE)consume(header);waveInUnprepareHeader(wave,&header,sizeof(WAVEHDR));}
    waveInClose(wave);wave=nullptr; // later MM_WIM_DATA for the old handle are ignored
}
static std::thread worker;static std::shared_ptr<std::atomic_bool> cancel=std::make_shared<std::atomic_bool>(false);
static void joinWorker(){if(worker.joinable())worker.join();}
// ---- composer
// Inserted at the caret (replacing a selection); undoable with Ctrl+Z.
static void insertIntoComposer(const std::string& text){
    if(text.empty()||!g_chatInput)return;const int n=MultiByteToWideChar(CP_UTF8,0,text.data(),(int)text.size(),nullptr,0);if(n<=0)return;
    std::wstring insert((size_t)n,L'\0');MultiByteToWideChar(CP_UTF8,0,text.data(),(int)text.size(),insert.data(),n);
    DWORD from=0,to=0;SendMessageW(g_chatInput,EM_GETSEL,(WPARAM)&from,(LPARAM)&to);
    if(from>0){const int length=GetWindowTextLengthW(g_chatInput);std::wstring current((size_t)length+1,L'\0');GetWindowTextW(g_chatInput,current.data(),length+1);if(from<=(DWORD)length&&!iswspace(current[from-1]))insert=L" "+insert;}
    SendMessageW(g_chatInput,EM_REPLACESEL,TRUE,(LPARAM)insert.c_str());SetFocus(g_chatInput);
}
static AssistantConfig route(){return assistantVoiceTranscriptionConfig(g_assistantConfig);}
static std::string engineLabel(const std::string& value){return value=="connector"?"Connector transcription (sends audio)":"Windows recognizer (offline)";}
static std::string localStatus(){const auto count=localRecognizers();return count?std::to_string(count)+(count==1?" recognizer installed.":" recognizers installed."):"none installed (Settings > Time and language > Speech).";}
// Explicit choice and consent. Returns false when cancelled. Static text: no '&' (mnemonics).
static bool settingsDialog(){
    const auto target=route();const auto host=assistantVoiceTranscriptionHost(target);const bool ready=assistantVoiceTranscriptionReady(target);
    std::vector<EditorField> fields{{"Voice engine",engineLabel(engine.empty()?"local":engine),false,{engineLabel("local"),engineLabel("connector")}},{"Transcription model",model},{"Language (blank: auto)",language},{"Allow sending audio there",consentHost==host?"1":"0",true}};
    // Two short lines: the dialog shows two lines of hint.
    const std::string hint="Local: "+localStatus()+" Connector: sends audio to "+host+" on stop"+(ready?".":"; needs a key.");
    if(!editFields("Voice input",hint.c_str(),fields))return false;
    const bool connector=fields[0].value==engineLabel("connector");const auto typedModel=trimField(fields[1].value);auto chosenLanguage=trimField(fields[2].value);for(auto& c:chosenLanguage)c=(char)std::tolower((unsigned char)c);const auto chosenModel=typedModel.empty()?std::string("gpt-4o-mini-transcribe"):typedModel;
    if(connector){
        if(fields[3].value!="1")throw std::runtime_error("Tick \"Allow sending audio there\" to send recordings to "+host+" for transcription. No audio was sent.");
        (void)assistantVoiceMultipart(std::vector<unsigned char>(4,0),chosenModel,chosenLanguage,"ark-voice-settings-check"); // validates model and language
        consentHost=host;
    }else if(fields[3].value!="1"&&consentHost==host)consentHost.clear();
    engine=connector?"connector":"local";model=chosenModel;language=chosenLanguage;
    if(!g_dialogSmoke&&!g_headless)saveUiSettings();
    g_error=false;g_status="Voice input: "+engineLabel(engine)+(connector?" / "+host:"")+". Click the microphone to dictate.";return true;
}
static void start(){
    if(state!=State::Idle)return;joinWorker();
    if(engine.empty()&&!settingsDialog())return;
    heard.clear();hypothesis.clear();
    if(engine=="local"){
        if(!localRecognizers())throw std::runtime_error("No Windows speech recognizer is installed, so nothing was recorded. Add a speech language in Settings > Time & language > Speech, or choose connector transcription in Voice settings (Account menu).");
        startLocal();activeHost.clear();
    }else{
        const auto target=route();const auto host=assistantVoiceTranscriptionHost(target);
        if(consentHost!=host){if(!settingsDialog()||consentHost!=host)return;}
        if(!assistantVoiceTranscriptionReady(target))throw std::runtime_error("No API key for "+host+". Save your OpenAI API key (Account > Image generation key or the API connector), then dictate again.");
        startCapture();activeHost=host;activeRoute=target;
    }
    activeEngine=engine;state=State::Recording;started=GetTickCount64();++serial;g_error=false;
    g_status=engine=="local"?"Listening with the Windows recognizer. Click the microphone to stop; Discard drops it.":"Recording. When you stop, the audio goes to "+activeHost+" for transcription.";
}
static void stop(bool keep){
    if(state==State::Transcribing&&!keep){*cancel=true;state=State::Idle;g_status="Transcription discarded; nothing was added.";return;}
    if(state!=State::Recording)return;
    if(activeEngine=="local"){sapiEvents();const auto text=heard;sapi.release();state=State::Idle;hypothesis.clear();heard.clear();
        if(!keep){g_status="Dictation discarded.";return;}
        if(text.empty()){g_status="Nothing was recognized. Speak closer to the microphone and try again.";return;}
        insertIntoComposer(text.substr(0,assistantVoiceTextLimit));g_status="Dictation added to the message. Review it, then Send.";return;}
    stopCapture();if(testSamples)samples=*testSamples;
    if(!keep){samples.clear();state=State::Idle;g_status="Recording discarded; nothing was sent.";return;}
    std::vector<unsigned char> wav;try{wav=assistantVoiceWav(samples);}catch(...){samples.clear();state=State::Idle;throw;}samples.clear();
    state=State::Transcribing;cancel=std::make_shared<std::atomic_bool>(false);joinWorker();
    // The route consented to when recording started, even if the connector changed since.
    if(assistantVoiceTranscriptionHost(activeRoute)!=consentHost){state=State::Idle;throw std::runtime_error("Consent for "+assistantVoiceTranscriptionHost(activeRoute)+" was withdrawn; the recording was discarded.");}
    worker=std::thread([target=activeRoute,chosen=model,lang=language,wav=std::move(wav),flag=cancel,id=serial,transport=testTransport]{
        auto* result=new Result;result->serial=id;
        try{result->text=assistantTranscribeVoice(target,chosen,lang,wav,flag.get(),transport);}catch(const std::exception& error){result->error=error.what();}
        if(g_closing||!PostMessage(g_window,WM_ARK_VOICE_TEXT,0,(LPARAM)result))delete result;});
    g_status="Transcribing on "+activeHost+"...";
}
static void received(Result* raw){
    std::unique_ptr<Result> result(raw);joinWorker();
    if(result->serial!=serial||state!=State::Transcribing||*cancel)return;
    state=State::Idle;
    if(!result->error.empty()){g_error=true;g_status="Transcription failed: "+result->error;return;}
    if(result->text.empty()){g_status="The transcription was empty; nothing was added.";return;}
    insertIntoComposer(result->text);g_error=false;g_status="Transcript added to the message. Review it, then Send.";
}
static void waveData(HWAVEIN device,WAVEHDR* header){
    if(!device||device!=wave||!header||state!=State::Recording)return;consume(*header);
    if(samples.size()>=(size_t)assistantVoiceSampleRate*assistantVoiceMaxSeconds){try{stop(true);}catch(const std::exception& error){g_error=true;g_status=error.what();}return;}
    header->dwUser=0;header->dwBytesRecorded=0;waveInAddBuffer(wave,header,sizeof(WAVEHDR));g_studioFrameRequested=true;
}
static bool active(){return state!=State::Idle;}
static std::string elapsed(){const auto seconds=(GetTickCount64()-started)/1000;char text[16];std::snprintf(text,sizeof text,"%u:%02u",(unsigned)(seconds/60),(unsigned)(seconds%60));return text;}
static void shutdown(){if(cancel)*cancel=true;if(state==State::Recording){if(activeEngine=="local")sapi.release();else stopCapture();}state=State::Idle;joinWorker();}
static bool action(int id){
    if(id==kMic){if(state==State::Idle)start();else if(state==State::Recording)stop(true);else g_status="Still transcribing; Discard cancels it.";return true;}
    if(id==kDiscard){stop(false);return true;}
    if(id==kSettings){if(state!=State::Idle){g_status="Stop or discard the recording before changing voice settings.";return true;}settingsDialog();return true;}
    return false;
}
// Label-row status while recording or transcribing (replaces the hint).
template<class Tone,class Ink,class Chip>static bool drawStatus(Tone&& tone,Ink&& ink,Chip&& chip,float x,float y,float width){
    if(state==State::Idle)return false;namespace th=ui_theme;
    const float pulse=.55f+.45f*(float)std::sin((double)GetTickCount64()*.008);
    const float chipsW=state==State::Recording?136.f:70.f;
    if(state==State::Recording){tone(x+2,y+6,10,10,5,th::danger,pulse);
        std::string text="REC "+elapsed()+"  "+(activeEngine=="local"?(hypothesis.empty()?(heard.empty()?std::string("Listening (offline)"):"Heard: "+heard):"Hearing: "+hypothesis):"to "+activeHost+" on stop");
        ink(fitText(text,.56f,std::max(1.f,width-chipsW-22)),x+18,y+(22-fa.lineH*.56f)*.5f,.56f,th::text);
        chip("Stop",x+width-134,y,62,22,kMic,true);chip("Discard",x+width-66,y,66,22,kDiscard);}
    else{ink(fitText("Transcribing on "+activeHost+"...",.56f,std::max(1.f,width-chipsW-8)),x+2,y+(22-fa.lineH*.56f)*.5f,.56f,th::accent);chip("Discard",x+width-66,y,66,22,kDiscard);}
    return true;
}
}
static bool voicePromptActive(){return voice_prompt::active();}
