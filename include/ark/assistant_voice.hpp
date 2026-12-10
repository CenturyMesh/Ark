#pragma once
#include "ark/assistant.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace ark {
// #72 voice prompt. The text always goes to the composer for review; nothing
// here sends a message. The local Windows recognizer lives in Studio. This
// module is the opt-in route that sends a recording to a transcription
// endpoint with the user's own OpenAI-compatible API credential.
inline constexpr unsigned assistantVoiceSampleRate=16000;
inline constexpr unsigned assistantVoiceMaxSeconds=120;
inline constexpr std::size_t assistantVoiceTextLimit=12000; // the composer's own limit
// 16-bit mono PCM RIFF/WAVE. Throws on an empty or over-long recording.
std::vector<unsigned char> assistantVoiceWav(std::span<const std::int16_t> samples,unsigned sampleRate=assistantVoiceSampleRate);
// The transcription route of a connector: the connector's own OpenAI-compatible
// API base (provider openai or custom, API key, Responses or Chat Completions)
// plus /audio/transcriptions; any other connector uses the OpenAI API with the
// OpenAI key saved in ARK or OPENAI_API_KEY. Credentials stay with their host.
AssistantConfig assistantVoiceTranscriptionConfig(const AssistantConfig& connector);
// True when that route has a credential (or is unauthenticated loopback).
bool assistantVoiceTranscriptionReady(const AssistantConfig& route);
std::string assistantVoiceTranscriptionHost(const AssistantConfig& route);
// multipart/form-data body: file (audio/wav), model, response_format json and
// the optional ISO-639-1 language.
std::string assistantVoiceMultipart(const std::vector<unsigned char>& wav,const std::string& model,const std::string& language,const std::string& boundary);
// Offline seam: returns the response body for (route, content type, body).
using AssistantVoiceTransport=std::function<std::string(const AssistantConfig&,const std::string&,const std::string&)>;
// Posts the recording and returns the transcript (trimmed, at most
// assistantVoiceTextLimit bytes on a UTF-8 boundary). Error bodies are never echoed.
std::string assistantTranscribeVoice(const AssistantConfig& route,const std::string& model,const std::string& language,
    const std::vector<unsigned char>& wav,const std::atomic_bool* cancel=nullptr,const AssistantVoiceTransport& transport={});
}
