// #72 chat input contracts, offline: discussion images in every provider
// request shape, their context-cycle bound, chat object references and the
// opt-in voice transcription route. No network, no provider, no microphone.
#include "ark/assistant.hpp"
#include "ark/assistant_connectors.hpp"
#include "ark/assistant_voice.hpp"
#include "ark/io.hpp"
#include "../src/assistant_vision.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
using V=arkjson::Value;
static int checks=0;
static void check(bool ok,const std::string& why){++checks;if(!ok)throw std::runtime_error(why);}
template<class F>static void fails(F action,const std::string& why){bool caught=false;try{action();}catch(const std::runtime_error&){caught=true;}check(caught,why);}
static V json(const std::string& s){V v;if(!arkjson::parse(s,v))throw std::runtime_error("bad test JSON");return v;}
static std::string field(const V& v,const char* key){const auto* p=v.find(key);return p&&p->t==V::Str?p->str:std::string();}
static ark::AssistantImageAttachment pastedImage(unsigned seed,int w=24,int h=16){
    ark::Image pixels;pixels.w=w;pixels.h=h;pixels.px.resize((size_t)w*h*3);for(size_t i=0;i<pixels.px.size();++i)pixels.px[i]=(unsigned char)(i*seed+seed);
    return ark::assistantImageAttachment(ark::encodePNG(pixels),"Pasted image "+std::to_string(seed)+".png");
}
static V finalFor(ark::AssistantProtocol protocol,const std::string& text="Discussed."){
    if(protocol==ark::AssistantProtocol::Responses){V out=json(R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":""}]}]})");V output=*out.find("output");V message=output.arr[0];V content=*message.find("content");content.arr[0].set("text",V::makeStr(text));message.set("content",content);output.arr[0]=message;out.set("output",output);return out;}
    if(protocol==ark::AssistantProtocol::ChatCompletions){V out=json(R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":""}}]})");V choices=*out.find("choices");V choice=choices.arr[0];V message=*choice.find("message");message.set("content",V::makeStr(text));choice.set("message",message);choices.arr[0]=choice;out.set("choices",choices);return out;}
    V out=json(R"({"type":"message","role":"assistant","stop_reason":"end_turn","content":[{"type":"text","text":""}]})");V content=*out.find("content");content.arr[0].set("text",V::makeStr(text));out.set("content",content);return out;
}
static std::size_t pixelItems(const V& items){std::size_t n=0;for(const auto& item:items.arr)if(ark::assistant_vision::containsImage(item))++n;return n;}
static const V& wireOf(const V& request){const auto* wire=request.find("input");if(!wire)wire=request.find("messages");if(!wire||wire->t!=V::Arr)throw std::runtime_error("request without a history array");return *wire;}
static std::size_t wireImages(const V& request){std::size_t n=0;std::function<void(const V&)> walk=[&](const V& v){if(v.t==V::Obj){const auto type=field(v,"type");if(type=="input_image"||type=="image_url"||type=="image")++n;for(const auto& e:v.obj)walk(e.second);}else if(v.t==V::Arr)for(const auto& e:v.arr)walk(e);};walk(wireOf(request));return n;}

// 1. The Discuss message: label, instructions, validation and its bound.
static void discussMessageChecks(){
    const auto a=pastedImage(3),b=pastedImage(5);const std::array images{a,b};
    const auto message=ark::assistantUserMessageWithImages("What do you think of this bracket shape?",images,ark::AssistantImageMode::Discuss);
    ark::validateAssistantUserMessage(message);
    const auto& content=message.find("content")->arr;const auto& label=field(content[0],"text");
    check(content.size()==3&&field(content[1],"type")=="input_image"&&field(content[2],"type")=="input_image","Discuss message carries both pasted images after one brief");
    check(label.rfind(ark::assistant_vision::discussionLabelPrefix,0)==0,"Discuss message opens with the discussion label");
    check(label.find("never geometry authority")!=std::string::npos&&label.find("unless the user asks")!=std::string::npos&&label.find("What do you think of this bracket shape?")!=std::string::npos,"Discuss instructions keep the image a reference and the user's brief");
    check(label.find("Image to CAD")==std::string::npos&&label.find("Recreate the visible form")==std::string::npos,"Discuss mode does not carry authoring instructions");
    check(ark::assistant_vision::discussionImage(message)&&!ark::assistant_vision::userReference(message)&&ark::assistant_vision::containsImage(message),"Discuss images are user input bounded like snapshots, not kept references");
    const auto inspire=ark::assistantUserMessageWithImages("Inspire a lamp",images,ark::AssistantImageMode::InspireDesign);
    check(ark::assistant_vision::userReference(inspire)&&!ark::assistant_vision::discussionImage(inspire),"authoring references keep their pixels");
    check(std::string(ark::assistantImageModeName(ark::AssistantImageMode::Discuss))=="Discuss","Discuss mode has a stable name");
    // A viewport snapshot in a discussion message shares the discussion label.
    auto snapshot=a;snapshot.viewportRevision=7;const std::array mixed{snapshot,b};
    const auto withSnapshot=ark::assistantUserMessageWithImages("Compare",mixed,ark::AssistantImageMode::Discuss);
    check(ark::assistant_vision::discussionImage(withSnapshot)&&field(withSnapshot.find("content")->arr[0],"text").find("Studio viewport at revision 7")!=std::string::npos,"a snapshot in a discussion message keeps its revision and the discussion bound");
    const std::array snapshotOnly{snapshot};const auto onlySnapshot=ark::assistantUserMessageWithImages("Look at this view",snapshotOnly,ark::AssistantImageMode::Discuss);
    check(!ark::assistant_vision::discussionImage(onlySnapshot)&&ark::assistant_vision::userReference(onlySnapshot),"a message of composer snapshots only keeps the snapshot label and its pixels");
    // The image payload of one message is bounded explicitly.
    std::vector<ark::AssistantImageAttachment> many;auto big=a;big.base64.assign(ark::assistantMessageImageBytes/2+4,'A');many.push_back(big);many.push_back(big);
    fails([&]{ark::assistantUserMessageWithImages("too much",many,ark::AssistantImageMode::Discuss);},"one message's image payload above the bound rejects before any send");
}
// 2. Request building per provider: the same discussion message reaches every
// HTTP protocol as that protocol's image block, with the label and the bytes.
static void providerRequestChecks(){
    const auto image=pastedImage(7);const std::array images{image};
    const auto message=ark::assistantUserMessageWithImages("Is this hinge too thin?",images,ark::AssistantImageMode::Discuss);
    for(const char* provider:{"openai","grok","claude","claude-chat","deepseek","ollama","opencode","custom"}){
        auto config=ark::assistantProviderPreset(provider);config.model="offline-discuss";V history=V::makeArr();history.arr.push_back(message);int requests=0;
        auto run=ark::runAssistant(config,history,V::makeArr(),{},{},nullptr,[&](const ark::AssistantConfig&,const V& request,const std::atomic_bool*){
            ++requests;const auto body=request.dump();
            check(body.find(image.base64)!=std::string::npos,std::string(provider)+": request carries the pasted image bytes");
            check(body.find("mode: Discuss")!=std::string::npos&&body.find("Is this hinge too thin?")!=std::string::npos,std::string(provider)+": request carries the discussion label and the brief");
            const auto& wire=wireOf(request);bool shaped=false;
            for(const auto& item:wire.arr)if(const auto* content=item.find("content");content&&content->t==V::Arr)for(const auto& part:content->arr){
                const auto type=field(part,"type");
                if(config.protocol==ark::AssistantProtocol::Responses&&type=="input_image")shaped=field(part,"image_url")=="data:image/png;base64,"+image.base64;
                if(config.protocol==ark::AssistantProtocol::ChatCompletions&&type=="image_url"){const auto* url=part.find("image_url");shaped=url&&field(*url,"url")=="data:image/png;base64,"+image.base64;}
                if(config.protocol==ark::AssistantProtocol::Messages&&type=="image"){const auto* source=part.find("source");shaped=source&&field(*source,"type")=="base64"&&field(*source,"media_type")=="image/png"&&field(*source,"data")==image.base64;}
            }
            check(shaped,std::string(provider)+": the image uses this protocol's own image block");
            return finalFor(config.protocol);
        });
        check(requests==1&&run.conversation.dump().find(image.base64)!=std::string::npos,std::string(provider)+": the discussion image stays in the retained conversation");
    }
    // ChatGPT plan envelope (Responses over the plan route).
    ark::AssistantConfig plan;plan.model="offline-plan";plan.authMode=ark::AssistantAuthMode::ChatGptPlan;V history=V::makeArr();history.arr.push_back(message);
    const auto request=ark::assistantRequest(plan,history,V::makeArr());check(request.dump().find(image.base64)!=std::string::npos&&request.find("stream")&&request.find("stream")->b,"ChatGPT plan request carries the discussion image");
    // A connector without image input says so; nothing is reduced to text.
    auto grok=ark::assistantProviderPreset("grok-build");check(!grok.imageInputSupported,"Grok Build declares no image input");
    plan.imageInputSupported=false;bool explicitError=false;
    try{ark::assistantRequest(plan,history,V::makeArr());}catch(const std::exception& error){explicitError=std::string(error.what()).find("does not support image input")!=std::string::npos;}
    check(explicitError,"an image-less connector rejects the discussion image with an explicit message");
    check(ark::assistantProviderPreset("claude-code").imageInputSupported,"Claude Code takes images (stream-json image blocks, 047D)");
}
// 3. Context cycle: discussion images are bounded like snapshots; the warm
// phase stays append-only byte for byte; authoring references keep pixels.
struct CycleRun {std::vector<V> requests;std::vector<std::size_t> hostPixels;};
static CycleRun runDiscussionCycle(ark::AssistantImageMode mode,unsigned prompts){
    CycleRun out;auto config=ark::assistantProviderPreset("openai");config.model="offline-cycle-72";
    ark::applyAssistantProjectionDefaults(config,[](const char*)->const char*{return nullptr;});check(config.contextCycle,"Studio defaults turn the context cycle on");
    auto state=ark::makeAssistantProjectionState();config.projectionState=state;V conversation=V::makeArr();
    for(unsigned p=1;p<=prompts;++p){
        const std::array images{pastedImage(10+p)};V input=conversation;input.arr.push_back(ark::assistantUserMessageWithImages("Prompt "+std::to_string(p)+": what about this variant?",images,mode));
        ark::assistantNoteUserPrompt(*state);
        auto run=ark::runAssistant(config,input,V::makeArr(),{},{},nullptr,[&](const ark::AssistantConfig&,const V& request,const std::atomic_bool*){out.requests.push_back(request);return finalFor(ark::AssistantProtocol::Responses,"Variant "+std::to_string(p)+" discussed.");});
        conversation=run.conversation;out.hostPixels.push_back(pixelItems(conversation));
    }
    return out;
}
static bool extends(const V& earlier,const V& later){const auto& a=wireOf(earlier);const auto& b=wireOf(later);if(b.arr.size()<a.arr.size())return false;for(std::size_t i=0;i<a.arr.size();++i)if(a.arr[i].dump()!=b.arr[i].dump())return false;return true;}
static void cycleChecks(){
    const auto discuss=runDiscussionCycle(ark::AssistantImageMode::Discuss,5);
    check(discuss.requests.size()==5,"one request per prompt");
    check(extends(discuss.requests[0],discuss.requests[1])&&extends(discuss.requests[1],discuss.requests[2]),"warm prompts 1-3 with discussion images are append-only, byte for byte");
    check(wireImages(discuss.requests[2])==3,"the warm phase carries every discussion image");
    check(wireImages(discuss.requests[3])==2,"the compaction at prompt 4 keeps the pixels of the latest two discussion images");
    check(wireImages(discuss.requests[4])==2,"the second compaction at prompt 5 again keeps the latest two");
    // Host history is pruned when the next run starts (cycleHostPixels): the
    // frozen wire holds its own copy, so warm requests never change.
    check(discuss.hostPixels==std::vector<std::size_t>({1,2,3,4,2}),"host history keeps discussion pixels while the wire copies them, then only the latest two");
    const auto request=discuss.requests[3].dump();check(request.find(ark::assistant_vision::omittedDiscussionNote)!=std::string::npos&&request.find("Prompt 1: what about this variant?")!=std::string::npos,"an omitted discussion image keeps its text and says how to recover it");
    const auto inspire=runDiscussionCycle(ark::AssistantImageMode::InspireDesign,5);
    check(inspire.hostPixels==std::vector<std::size_t>({1,2,3,4,5})&&wireImages(inspire.requests[3])==4&&wireImages(inspire.requests[4])==5,"authoring references keep their pixels through the compactions");
    // prune(): the same bound outside the cycle; the omission note is anchored like the snapshot note.
    V history=V::makeArr();for(unsigned i=0;i<3;++i){const std::array images{pastedImage(40+i)};history.arr.push_back(ark::assistantUserMessageWithImages("Look "+std::to_string(i),images,ark::AssistantImageMode::Discuss));}
    ark::assistant_vision::prune(history,1u<<30);
    check(!ark::assistant_vision::containsImage(history.arr[0])&&ark::assistant_vision::containsImage(history.arr[1])&&ark::assistant_vision::containsImage(history.arr[2]),"prune keeps the latest two discussion images");
    check(history.arr[0].dump().find(ark::assistant_vision::omittedDiscussionNote)!=std::string::npos&&ark::assistant_vision::discussionImage(history.arr[0])&&ark::assistant_vision::omissionNote(ark::assistant_vision::omittedDiscussionNote),"an omitted discussion image keeps its label and gets the discussion note");
}
// 4. Chat object references: structured, bounded and identity-only.
static void referenceChecks(){
    std::vector<ark::AssistantChatReference> refs(3);
    refs[0].kind="body";refs[0].feature=12;refs[0].node=4;refs[0].copy=1;refs[0].name="Bracket";refs[0].label="Bracket / node #4 / copy 1";refs[0].revision=9;
    refs[1].kind="face";refs[1].feature=12;refs[1].name="@ark.face.top";refs[1].revision=9;
    refs[2].kind="curve";refs[2].owner="Profile";refs[2].name="line 2";refs[2].revision=8;
    const auto text=ark::assistantChatReferencesBlock(refs,9);
    const auto at=text.find("{\"");check(at!=std::string::npos,"the block carries one JSON object");const auto block=json(text.substr(at));
    check(field(block,"schema")=="ark.chat-references.v1"&&block.find("current_revision")->num==9&&block.find("references")->arr.size()==3,"the block names its schema, the current revision and every reference");
    const auto& rows=block.find("references")->arr;
    check(rows[0].find("feature_id")->num==12&&rows[0].find("node_id")->num==4&&rows[0].find("copy")->num==1&&field(rows[0],"name")=="Bracket"&&field(rows[0],"kind")=="body","an occurrence keeps feature, node and copy");
    check(field(rows[1],"reference")=="@ark.face.top"&&!rows[1].find("node_id"),"a face keeps its persistent reference name");
    check(field(rows[2],"sketch")=="Profile"&&rows[2].find("added_at_revision")->num==8,"a curve keeps its sketch and the revision it was added at");
    check(text.find("object_context")!=std::string::npos&&text.find("expected_revision")!=std::string::npos&&text.find("earlier revision")!=std::string::npos,"the agent is told to read them with its tools and to check older ones");
    std::vector<ark::AssistantChatReference> none;fails([&]{ark::assistantChatReferencesBlock(none,1);},"an empty reference list rejects");
    std::vector<ark::AssistantChatReference> many(ark::assistantChatReferenceLimit+1,refs[0]);fails([&]{ark::assistantChatReferencesBlock(many,9);},"too many references reject");
    auto later=refs;later[0].revision=10;fails([&]{ark::assistantChatReferencesBlock(later,9);},"a reference from a later revision rejects");
    auto unknown=refs;unknown[1].kind="vertex";fails([&]{ark::assistantChatReferencesBlock(unknown,9);},"an unknown kind rejects");
    auto utf=refs;utf[0].label=std::string(159,'a')+"\xC3\xA7\xC3\xA3";const auto bounded=json(ark::assistantChatReferencesBlock(utf,9).substr(ark::assistantChatReferencesBlock(utf,9).find("{\"")));check(field(bounded.find("references")->arr[0],"label")==std::string(159,'a'),"a long label is cut on a UTF-8 boundary");
}
// 5. Voice: WAV, the opt-in route, the multipart body and the transcript.
static void voiceChecks(){
    std::vector<std::int16_t> samples(1600);for(size_t i=0;i<samples.size();++i)samples[i]=(std::int16_t)((int)(i%200)*100-10000);
    const auto wav=ark::assistantVoiceWav(samples);
    check(wav.size()==44+samples.size()*2&&std::string(wav.begin(),wav.begin()+4)=="RIFF"&&std::string(wav.begin()+8,wav.begin()+16)=="WAVEfmt "&&std::string(wav.begin()+36,wav.begin()+40)=="data","WAV has a RIFF/WAVE header and a data chunk");
    check(wav[22]==1&&wav[24]==0x80&&wav[25]==0x3E&&wav[34]==16,"WAV is 16 kHz mono 16-bit PCM");
    check(wav[44]==(unsigned char)(samples[0]&0xff)&&wav[45]==(unsigned char)((std::uint16_t)samples[0]>>8),"samples are little-endian");
    fails([&]{ark::assistantVoiceWav(std::vector<std::int16_t>{});},"an empty recording rejects");
    fails([&]{ark::assistantVoiceWav(std::vector<std::int16_t>((size_t)ark::assistantVoiceSampleRate*ark::assistantVoiceMaxSeconds+1));},"an over-long recording rejects");
    // Route: the connector's own OpenAI-compatible base, else the OpenAI API.
    auto openai=ark::assistantProviderPreset("openai");auto route=ark::assistantVoiceTranscriptionConfig(openai);
    check(route.endpoint=="https://api.openai.com/v1/audio/transcriptions"&&route.provider=="openai"&&route.apiKeyEnv=="OPENAI_API_KEY","the OpenAI API connector transcribes on its own host and key");
    auto local=ark::assistantProviderPreset("custom");local.endpoint="http://127.0.0.1:8080/v1/chat/completions";local.protocol=ark::AssistantProtocol::ChatCompletions;local.apiKeyEnv.clear();
    route=ark::assistantVoiceTranscriptionConfig(local);check(route.endpoint=="http://127.0.0.1:8080/v1/audio/transcriptions"&&ark::assistantVoiceTranscriptionReady(route),"a loopback compatible endpoint transcribes locally without a key");
    for(const char* other:{"claude","claude-code","grok-build","ollama","deepseek"}){const auto fallback=ark::assistantVoiceTranscriptionConfig(ark::assistantProviderPreset(other));check(fallback.endpoint=="https://api.openai.com/v1/audio/transcriptions"&&fallback.provider=="openai",std::string(other)+": a connector without transcription names the OpenAI API route explicitly");}
    ark::AssistantConfig plan;plan.authMode=ark::AssistantAuthMode::ChatGptPlan;check(ark::assistantVoiceTranscriptionConfig(plan).endpoint=="https://api.openai.com/v1/audio/transcriptions","the ChatGPT plan login is never used for audio");
    check(ark::assistantVoiceTranscriptionHost(route)=="127.0.0.1:8080","the host shown to the user is the endpoint host");
    // Multipart body.
    const auto body=ark::assistantVoiceMultipart(wav,"gpt-4o-mini-transcribe","pt","ark-voice-boundary-0001");
    check(body.find("name=\"model\"\r\n\r\ngpt-4o-mini-transcribe\r\n")!=std::string::npos&&body.find("name=\"language\"\r\n\r\npt\r\n")!=std::string::npos&&body.find("name=\"response_format\"\r\n\r\njson\r\n")!=std::string::npos,"multipart carries model, language and JSON format");
    check(body.find("filename=\"prompt.wav\"\r\nContent-Type: audio/wav\r\n\r\n"+std::string(wav.begin(),wav.end())+"\r\n--ark-voice-boundary-0001--\r\n")!=std::string::npos,"multipart carries the exact WAV bytes and closes the boundary");
    fails([&]{ark::assistantVoiceMultipart(wav,"","","ark-voice-boundary-0001");},"a missing model rejects");
    fails([&]{ark::assistantVoiceMultipart(wav,"whisper-1","Portuguese","ark-voice-boundary-0001");},"a language must be an ISO code");
    // Transcription through the offline seam.
    const auto openaiRoute=ark::assistantVoiceTranscriptionConfig(openai);int posts=0;std::string seenType,seenBody;
    const auto text=ark::assistantTranscribeVoice(openaiRoute,"gpt-4o-mini-transcribe","pt",wav,nullptr,[&](const ark::AssistantConfig& r,const std::string& type,const std::string& b){++posts;seenType=type;seenBody=b;check(r.endpoint==openaiRoute.endpoint,"the post goes to the chosen route");return std::string(R"({"text":"  Faz um suporte com dois furos M6.  "})");});
    check(posts==1&&text=="Faz um suporte com dois furos M6."&&seenType.rfind("multipart/form-data; boundary=ark-voice-",0)==0&&seenBody.find(std::string(wav.begin(),wav.end()))!=std::string::npos,"the transcript is trimmed and the recording was posted once");
    std::string longText(ark::assistantVoiceTextLimit+10,'a');longText.replace(ark::assistantVoiceTextLimit-1,2,"\xC3\xA7");
    const auto bounded=ark::assistantTranscribeVoice(openaiRoute,"whisper-1","",wav,nullptr,[&](const ark::AssistantConfig&,const std::string&,const std::string&){V reply=V::makeObj();reply.set("text",V::makeStr(longText));return reply.dump();});
    check(bounded.size()==ark::assistantVoiceTextLimit-1,"a long transcript is cut to the composer limit on a code-point boundary");
    fails([&]{ark::assistantTranscribeVoice(openaiRoute,"whisper-1","",wav,nullptr,[](const ark::AssistantConfig&,const std::string&,const std::string&){return std::string("not json");});},"a non-JSON reply rejects");
    std::atomic_bool cancelled=true;int sent=0;fails([&]{ark::assistantTranscribeVoice(openaiRoute,"whisper-1","",wav,&cancelled,[&](const ark::AssistantConfig&,const std::string&,const std::string&){++sent;return std::string(R"({"text":"x"})");});},"a cancelled transcription stops before upload");check(sent==0,"a cancelled transcription sends nothing");
    auto plain=openaiRoute;plain.endpoint="http://example.com/v1/audio/transcriptions";fails([&]{ark::assistantTranscribeVoice(plain,"whisper-1","",wav,nullptr,[](const ark::AssistantConfig&,const std::string&,const std::string&){return std::string(R"({"text":"x"})");});},"remote plain HTTP is refused");
}
int main(){
    try{discussMessageChecks();providerRequestChecks();cycleChecks();referenceChecks();voiceChecks();}
    catch(const std::exception& error){std::cerr<<"FAIL after "<<checks<<" checks: "<<error.what()<<"\n";return 1;}
    std::cout<<"assistant chat input: "<<checks<<" checks passed\n";return 0;
}
