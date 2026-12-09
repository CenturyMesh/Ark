// #72 voice prompt: WAV encoding and the opt-in transcription route through the
// user's own OpenAI-compatible API credential. Studio owns recording, the local
// Windows recognizer and the explicit setting; the transcript only fills the
// composer for review.
#include "ark/assistant_voice.hpp"
#include "ark/assistant_credentials.hpp"
#include "ark/json.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace ark {
namespace {
void need(bool condition,const std::string& message){if(!condition)throw std::runtime_error(message);}
bool loopback(const std::string& endpoint){
    if(endpoint.rfind("http://",0)!=0)return false;const auto stop=endpoint.find('/',7);const auto authority=endpoint.substr(7,stop==std::string::npos?stop:stop-7);
    if(authority=="localhost"||authority=="127.0.0.1"||authority=="[::1]")return true;
    for(const std::string host:{"localhost:","127.0.0.1:","[::1]:"})if(authority.rfind(host,0)==0){const auto port=authority.substr(host.size());return !port.empty()&&port.size()<=5&&std::all_of(port.begin(),port.end(),[](char c){return c>='0'&&c<='9';})&&std::stoi(port)>0&&std::stoi(port)<=65535;}
    return false;
}
void put16(std::vector<unsigned char>& out,unsigned value){out.push_back((unsigned char)value);out.push_back((unsigned char)(value>>8));}
void put32(std::vector<unsigned char>& out,std::uint32_t value){for(int i=0;i<4;++i)out.push_back((unsigned char)(value>>(8*i)));}
bool modelName(const std::string& model){return !model.empty()&&model.size()<=128&&std::all_of(model.begin(),model.end(),[](unsigned char c){return c>=33&&c<127&&c!='"';});}
bool languageCode(const std::string& language){return language.empty()||(language.size()>=2&&language.size()<=8&&std::all_of(language.begin(),language.end(),[](unsigned char c){return (c>='a'&&c<='z')||c=='-';}));}
// Keeps whole UTF-8 code points and drops surrounding whitespace.
std::string boundedText(std::string text){
    const auto first=text.find_first_not_of(" \t\r\n");if(first==std::string::npos)return {};text=text.substr(first,text.find_last_not_of(" \t\r\n")-first+1);
    if(text.size()>assistantVoiceTextLimit){std::size_t end=assistantVoiceTextLimit;while(end&&((unsigned char)text[end]&0xC0)==0x80)--end;text.resize(end);}
    return text;
}
std::string transcriptFrom(const std::string& response){
    arkjson::Value parsed;need(arkjson::parse(response,parsed)&&parsed.t==arkjson::Value::Obj,"The transcription endpoint returned no JSON transcript.");
    const auto* text=parsed.find("text");need(text&&text->t==arkjson::Value::Str,"The transcription endpoint returned no text field.");
    return boundedText(text->str);
}
#ifdef _WIN32
std::wstring wideText(const std::string& s){const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),nullptr,0);need(n>0,"Invalid transcription endpoint.");std::wstring out((size_t)n,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),out.data(),n);return out;}
struct Handle {HINTERNET value=nullptr;explicit Handle(HINTERNET h):value(h){need(h!=nullptr,"Could not open the transcription connection.");}~Handle(){if(value)WinHttpCloseHandle(value);}Handle(const Handle&)=delete;};
struct WipedKey {std::string value;~WipedKey(){if(!value.empty())SecureZeroMemory(value.data(),value.size());}};
std::string nativePost(const AssistantConfig& route,const std::string& contentType,const std::string& body,const std::atomic_bool* cancel){
    const auto endpoint=wideText(route.endpoint);URL_COMPONENTS url{};url.dwStructSize=sizeof url;url.dwHostNameLength=url.dwUrlPathLength=url.dwExtraInfoLength=url.dwUserNameLength=url.dwPasswordLength=(DWORD)-1;
    need(WinHttpCrackUrl(endpoint.c_str(),(DWORD)endpoint.size(),0,&url)!=FALSE&&url.dwUserNameLength==0&&url.dwPasswordLength==0&&url.dwExtraInfoLength==0,"Invalid transcription endpoint URL.");
    const std::wstring host(url.lpszHostName,url.dwHostNameLength),path(url.lpszUrlPath,url.dwUrlPathLength);const bool https=url.nScheme==INTERNET_SCHEME_HTTPS;
    WipedKey key;key.value=loadAssistantApiKey(route);
    if(key.value.empty()&&!route.apiKeyEnv.empty())if(const char* value=std::getenv(route.apiKeyEnv.c_str());value&&*value)key.value=value;
    need(!key.value.empty()||loopback(route.endpoint),"No API key for "+assistantVoiceTranscriptionHost(route)+": save the OpenAI key in the API connector or image generation settings, or set "+(route.apiKeyEnv.empty()?std::string("the key variable"):route.apiKeyEnv)+".");
    need(key.value.empty()||https,"API credentials require HTTPS.");
    need(key.value.size()<=8192&&std::all_of(key.value.begin(),key.value.end(),[](unsigned char c){return c>=33&&c<=126;}),"Invalid API credential format.");
    Handle session(WinHttpOpen(L"ARK-Studio/voice",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    constexpr int timeout=120000;need(WinHttpSetTimeouts(session.value,10000,10000,timeout,timeout)!=FALSE,"Could not configure transcription timeouts.");
    Handle connection(WinHttpConnect(session.value,host.c_str(),url.nPort,0));
    HINTERNET request=WinHttpOpenRequest(connection.value,L"POST",path.empty()?L"/":path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,https?WINHTTP_FLAG_SECURE:0);
    need(request!=nullptr,"Could not create the transcription request.");
    // The watcher closes only this request to abort a blocking call (cancel or deadline).
    std::atomic<HINTERNET> active{request};struct Guard{std::atomic<HINTERNET>& h;~Guard(){if(auto v=h.exchange(nullptr))WinHttpCloseHandle(v);}} guard{active};std::atomic_bool expired=false;
    std::jthread watcher([&](std::stop_token stop){const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout);while(!stop.stop_requested()){if((cancel&&cancel->load())||std::chrono::steady_clock::now()>=deadline){expired=true;if(auto v=active.exchange(nullptr))WinHttpCloseHandle(v);return;}std::this_thread::sleep_for(std::chrono::milliseconds(50));}});
    auto check=[&](BOOL ok){if(cancel&&cancel->load())throw std::runtime_error("Transcription cancelled; nothing was added to the message.");need(!expired.load(),"The transcription request timed out.");need(ok!=FALSE,"The transcription request failed. Check the endpoint, the connection and the API key.");};
    DWORD redirect=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;check(WinHttpSetOption(request,WINHTTP_OPTION_REDIRECT_POLICY,&redirect,sizeof redirect));
    DWORD disable=WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;check(WinHttpSetOption(request,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof disable));
    const auto type=L"Content-Type: "+wideText(contentType)+L"\r\n";check(WinHttpAddRequestHeaders(request,type.c_str(),(DWORD)-1,WINHTTP_ADDREQ_FLAG_ADD));
    if(!key.value.empty()){std::wstring auth=L"Authorization: Bearer "+wideText(key.value)+L"\r\n";const BOOL ok=WinHttpAddRequestHeaders(request,auth.c_str(),(DWORD)auth.size(),WINHTTP_ADDREQ_FLAG_ADD);SecureZeroMemory(auth.data(),auth.size()*sizeof(wchar_t));check(ok);}
    check(WinHttpSendRequest(request,WINHTTP_NO_ADDITIONAL_HEADERS,0,(LPVOID)body.data(),(DWORD)body.size(),(DWORD)body.size(),0));
    check(WinHttpReceiveResponse(request,nullptr));DWORD status=0,size=sizeof status;
    check(WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&size,WINHTTP_NO_HEADER_INDEX));
    std::string response;char buffer[16384];
    for(;;){DWORD read=0;check(WinHttpReadData(request,buffer,sizeof buffer,&read));if(!read)break;if(response.size()+read>1024*1024)break;response.append(buffer,read);}
    // An arbitrary endpoint's error body may echo headers: report the status only.
    need(status>=200&&status<300,"The transcription endpoint rejected the recording (HTTP "+std::to_string(status)+"). Check the model, the key and the account's audio access.");
    return response;
}
#endif
}
std::vector<unsigned char> assistantVoiceWav(std::span<const std::int16_t> samples,unsigned sampleRate){
    need(sampleRate>=8000&&sampleRate<=48000,"Unsupported recording sample rate.");
    need(!samples.empty(),"The recording is empty; nothing was transcribed.");
    need(samples.size()<=(std::size_t)sampleRate*assistantVoiceMaxSeconds,"Recordings are limited to "+std::to_string(assistantVoiceMaxSeconds)+" seconds; record a shorter prompt.");
    const std::uint32_t data=(std::uint32_t)(samples.size()*2);std::vector<unsigned char> out;out.reserve(44+data);
    for(char c:std::string("RIFF"))out.push_back((unsigned char)c);put32(out,36+data);for(char c:std::string("WAVEfmt "))out.push_back((unsigned char)c);
    put32(out,16);put16(out,1);put16(out,1);put32(out,sampleRate);put32(out,sampleRate*2);put16(out,2);put16(out,16);
    for(char c:std::string("data"))out.push_back((unsigned char)c);put32(out,data);
    for(const auto sample:samples)put16(out,(unsigned)(std::uint16_t)sample);
    return out;
}
AssistantConfig assistantVoiceTranscriptionConfig(const AssistantConfig& connector){
    AssistantConfig route;route.authMode=AssistantAuthMode::ApiKey;route.protocol=AssistantProtocol::Responses;route.model.clear();route.reasoningEffort.clear();route.imageInputSupported=false;
    const bool compatible=connector.authMode==AssistantAuthMode::ApiKey&&(connector.provider=="openai"||connector.provider=="custom")&&(connector.protocol==AssistantProtocol::Responses||connector.protocol==AssistantProtocol::ChatCompletions);
    if(compatible){
        const std::string suffix=connector.protocol==AssistantProtocol::Responses?"/responses":"/chat/completions";
        if(connector.endpoint.size()>suffix.size()&&connector.endpoint.compare(connector.endpoint.size()-suffix.size(),suffix.size(),suffix)==0){
            route.provider=connector.provider;route.apiKeyEnv=connector.apiKeyEnv;route.endpoint=connector.endpoint.substr(0,connector.endpoint.size()-suffix.size())+"/audio/transcriptions";
            need(route.endpoint.rfind("https://",0)==0||loopback(route.endpoint),"The transcription endpoint must use HTTPS or loopback HTTP.");return route;}
    }
    route.provider="openai";route.apiKeyEnv="OPENAI_API_KEY";route.endpoint="https://api.openai.com/v1/audio/transcriptions";return route;
}
std::string assistantVoiceTranscriptionHost(const AssistantConfig& route){
    const auto start=route.endpoint.find("://");if(start==std::string::npos)return route.endpoint;const auto stop=route.endpoint.find('/',start+3);return route.endpoint.substr(start+3,stop==std::string::npos?std::string::npos:stop-start-3);
}
bool assistantVoiceTranscriptionReady(const AssistantConfig& route){
    if(loopback(route.endpoint))return true;
    try{if(assistantApiKeyStored(route))return true;}catch(...){}
    const char* value=route.apiKeyEnv.empty()?nullptr:std::getenv(route.apiKeyEnv.c_str());return value&&*value;
}
std::string assistantVoiceMultipart(const std::vector<unsigned char>& wav,const std::string& model,const std::string& language,const std::string& boundary){
    need(!wav.empty()&&wav.size()<=24u*1024u*1024u,"The recording must be between 1 byte and 24 MiB.");
    need(modelName(model),"Choose a transcription model, for example gpt-4o-mini-transcribe.");
    need(languageCode(language),"The transcription language must be blank or an ISO-639-1 code such as pt or en.");
    need(boundary.size()>=16&&boundary.size()<=70&&std::all_of(boundary.begin(),boundary.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-';}),"Invalid multipart boundary.");
    const std::string payload(wav.begin(),wav.end());need(payload.find("--"+boundary)==std::string::npos,"The multipart boundary occurs in the recording.");
    std::string body;auto part=[&](const std::string& name,const std::string& value){body+="--"+boundary+"\r\nContent-Disposition: form-data; name=\""+name+"\"\r\n\r\n"+value+"\r\n";};
    part("model",model);part("response_format","json");if(!language.empty())part("language",language);
    body+="--"+boundary+"\r\nContent-Disposition: form-data; name=\"file\"; filename=\"prompt.wav\"\r\nContent-Type: audio/wav\r\n\r\n";body+=payload;body+="\r\n--"+boundary+"--\r\n";
    return body;
}
std::string assistantTranscribeVoice(const AssistantConfig& route,const std::string& model,const std::string& language,const std::vector<unsigned char>& wav,const std::atomic_bool* cancel,const AssistantVoiceTransport& transport){
    need(route.endpoint.rfind("https://",0)==0||loopback(route.endpoint),"The transcription endpoint must use HTTPS or loopback HTTP.");
    need(route.endpoint.size()>21&&route.endpoint.compare(route.endpoint.size()-21,21,"/audio/transcriptions")==0,"The transcription endpoint must end in /audio/transcriptions.");
    if(cancel&&cancel->load())throw std::runtime_error("Transcription cancelled; nothing was added to the message.");
    // A boundary that never occurs in the recording (checked by assistantVoiceMultipart).
    std::string boundary;const auto seed=(unsigned long long)std::chrono::steady_clock::now().time_since_epoch().count();
    for(unsigned attempt=0;attempt<8&&boundary.empty();++attempt){auto candidate="ark-voice-"+std::to_string(seed+attempt*7919ull);if(std::string(wav.begin(),wav.end()).find("--"+candidate)==std::string::npos)boundary=candidate;}
    need(!boundary.empty(),"Could not choose a multipart boundary for this recording.");
    const auto body=assistantVoiceMultipart(wav,model,language,boundary);const auto type="multipart/form-data; boundary="+boundary;
    std::string response;
    if(transport)response=transport(route,type,body);
    else{
#ifdef _WIN32
        response=nativePost(route,type,body,cancel);
#else
        throw std::runtime_error("Connector transcription is available on Windows only.");
#endif
    }
    if(cancel&&cancel->load())throw std::runtime_error("Transcription cancelled; nothing was added to the message.");
    return transcriptFrom(response);
}
}
