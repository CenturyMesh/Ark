// #72: first-run connector choice. While no connector is ready and the
// conversation is empty, the assistant dock shows three labelled routes
// (OpenAI / ChatGPT, Claude, API key) with one line each and the next step,
// instead of an empty conversation. Choosing one starts no inference.
namespace connector_onboarding {
static constexpr int kOpenAI=44470,kClaude=44471,kApiKey=44472,kLocal=44473;
static std::optional<bool> claudeCliOverride; // self-test: CLI presence
static std::string g_lastClaudeProbe;
}
// A route the next Send can use without another setup step.
static bool assistantConnectorConfigured(){
    const auto& config=g_assistantConfig;
    if(config.authMode==AssistantAuthMode::CliAccount)return true;
    if(config.authMode==AssistantAuthMode::ChatGptPlan)return g_authStatus.connected&&!config.model.empty();
    return !config.model.empty();
}
// Before the user's first message: host notes such as "Document changed" do
// not count as a conversation the choice would hide.
static bool chatHasUserMessages(){return std::any_of(g_chatLog.begin(),g_chatLog.end(),[](const std::pair<std::string,std::string>& row){return row.first.rfind("You",0)==0;});}
static bool connectorOnboardingVisible(){
    return g_assistantDockOpen&&!g_chatDockRail&&!g_toolsOpen&&!assistantConnectorConfigured()&&!chatHasUserMessages()&&!g_chatBusy&&!g_teamStarted&&!(g_teamMode&&g_chatAgentDetails);
}
static bool claudeCodeInstalledForOnboarding(const AssistantConfig& config){
    if(connector_onboarding::claudeCliOverride)return *connector_onboarding::claudeCliOverride;
    try{return assistantClaudeCodeAvailable(config);}catch(...){return false;}
}
static void chooseClaudeConnector(){
    if(g_teamStarted&&g_agentTeam.snapshot().running){g_status="Finish or cancel the active team before changing connectors";return;}
    auto config=assistantProviderPreset("claude-code");config.imageInputSupported=true;validateAssistantConfig(config);
    if(!claudeCodeInstalledForOnboarding(config)){g_error=true;g_status="Claude Code was not found. Install it (claude.com/claude-code), run claude once and sign in with /login, then choose Claude again. The connector was not changed.";connector_onboarding::g_lastClaudeProbe="missing";return;}
    for(size_t i=0;i<teamCapacity;++i)if(!g_teamConnectors[i]){g_teamModels[i].clear();g_teamEfforts[i].clear();}
    g_assistantConfig=config;*g_assistantCancel=true;++g_documentEpoch;g_conversation=arkjson::Value::makeArr();if(!g_dialogSmoke&&!g_headless)saveUiSettings();clearPendingRoleSettings();
    connector_onboarding::g_lastClaudeProbe="selected";g_error=false;
    g_status="Claude Code selected; ARK checks its sign-in without inference. Describe what you want to build.";
    if(!g_headless)claudeReconnect071::startWith(config,false);
}
static bool connectorOnboardingAction(int id){
    using namespace connector_onboarding;
    if(id==kOpenAI){
        if(g_authBusy){g_status="ChatGPT sign-in is in progress in your browser.";return true;}
        if(!g_authStatus.connected){startAuthJob(AuthJob::SignIn);return true;}
        if(!g_authStatus.planAuthorized){if(g_authStatus.activeClientId.empty())startAuthJob(AuthJob::SignIn);else startAuthJob(AuthJob::SignIn,g_authStatus.activeClientId,true);return true;}
        chooseChatGptModel();return true;
    }
    if(id==kClaude){chooseClaudeConnector();return true;}
    if(id==kApiKey){connectorDialog();return true;}
    if(id==kLocal){connectorDialog(true);return true;}
    return false;
}
// Greedy word wrap with the GL atlas metrics; the last line is fitted.
static std::vector<std::string> onboardingWrap(const std::string& text,float scale,float width,size_t lines){
    std::vector<std::string> out;std::string line;size_t at=0;
    while(at<text.size()){size_t next=text.find(' ',at);if(next==std::string::npos)next=text.size();const std::string word=text.substr(at,next-at);const std::string candidate=line.empty()?word:line+" "+word;
        if(!line.empty()&&textWidth(candidate,scale)>width){out.push_back(line);line=word;if(out.size()+1==lines){line=text.substr(at);break;}}else line=candidate;at=next+1;}
    if(!line.empty())out.push_back(fitText(line,scale,width));return out;
}
// Drawn in the conversation area of the dock while connectorOnboardingVisible().
template<class Tone,class Ink,class Button,class Chip,class Hovered>
static void drawConnectorOnboarding(Tone&& tone,Ink&& ink,Button&& button,Chip&& chip,Hovered&& hovered,std::string& hint){
    using namespace connector_onboarding;namespace th=ui_theme;
    const auto dock=chatDockGeometry();const float x=(float)(dock.x+dock.pad),width=(float)dock.inner;float y=(float)dock.chatTop+6;const float bottom=(float)dock.chatBottom-4;
    tone(x,y,width,std::max(40.f,bottom-y),th::rowRadius,th::mix(th::chrome,th::raised,.55f),1,th::border);
    const float pad=14,inner=width-2*pad;y+=12;
    ink(fitText("Connect an AI to start",.80f,inner),x+pad,y,.80f,th::text);y+=28;
    for(const auto& line:onboardingWrap("The assistant designs and edits through ARK's own tools. Pick how it connects; you can change it later in Account.",.56f,inner,2)){ink(line,x+pad,y,.56f,th::text2);y+=19;}
    y+=8;
    struct Option {int id;std::string title,line,next;bool accent;};
    std::string openaiTitle="OpenAI / ChatGPT",openaiNext="Next: sign in in your browser, then pick a model.";
    if(g_authBusy){openaiTitle="Signing in...";openaiNext="Finish the sign-in in your browser; ARK waits here.";}
    else if(g_authStatus.connected&&!g_authStatus.planAuthorized){openaiTitle="Enable ChatGPT plan";openaiNext="Next: allow ARK to use your plan, then pick a model.";}
    else if(g_authStatus.connected){openaiTitle="Choose ChatGPT model";openaiNext="Signed in. Next: pick the model the assistant uses.";}
    const bool claudeMissing=g_lastClaudeProbe=="missing";
    const Option options[]={
        {kOpenAI,openaiTitle,"Use your ChatGPT plan. No API key needed.",openaiNext,true},
        {kClaude,"Claude","Use Claude Code with your Claude account (Pro, Max or Console).",claudeMissing?"Claude Code not found: install it, run claude, /login, then click again.":"Next: ARK checks the claude CLI sign-in; no inference.",false},
        {kApiKey,"API key","OpenAI, Anthropic, xAI, DeepSeek or a compatible endpoint, paid per use.","Next: pick provider and model, paste the key (saved encrypted).",false}};
    // Side by side in a wide dock, stacked in a normal one; a short dock keeps
    // all three buttons and drops the explanation line before any button.
    const bool stacked=width<380;const float buttonW=stacked?inner:std::min(150.f,inner*.36f),textX=stacked?x+pad:x+pad+buttonW+12,textW=stacked?inner:inner-buttonW-12;
    const bool brief=bottom-y<3*(stacked?78.f:48.f)+30;
    for(const auto& option:options){
        const float rowH=stacked?(brief?32+18+8:32+2*18+10):(brief?40.f:48.f);
        button(fitText(option.title,.76f,buttonW-12).c_str(),x+pad,y,buttonW,option.id,option.accent&&!g_authBusy);
        float ty=stacked?y+38:y-1;const bool red=option.id==kClaude&&claudeMissing;
        if(!brief&&ty+16<bottom){ink(fitText(option.line,.55f,textW),textX,ty,.55f,th::text);ty+=18;}
        if(ty+16<bottom){ink(fitText(option.next,.53f,textW),textX,stacked||brief?ty:ty,.53f,red?th::danger:th::muted);}
        if(hovered(x+pad,y,buttonW,32))hint=option.line+" "+option.next;
        y+=rowH;
    }
    if(y+26<bottom){const std::string local="Local model (Ollama)";const float w=std::min(textWidth(local,.60f)+22,inner);chip(local,x+pad,y,w,24,kLocal);
        if(textX+0<x+width)ink(fitText("Free and offline when your PC can run it.",.53f,std::max(1.f,inner-w-10)),x+pad+w+10,y+(24-fa.lineH*.53f)*.5f,.53f,th::muted);}
}
