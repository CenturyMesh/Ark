#pragma once
#include "ark/json.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <stdexcept>
#include <optional>
#include <span>
#include <vector>
#include <array>
#include <memory>

namespace ark {
enum class AssistantAuthMode { ApiKey, ChatGptPlan, CliAccount };
enum class AssistantProtocol { Responses, ChatCompletions, Messages, Acp, ClaudeCode };
class AssistantAcpChannel;
// 083D: epoch and task-ledger state of ONE conversation, carried across runs by
// the host that owns that conversation (see AssistantConfig::projectionState).
struct AssistantProjectionState;
// Discuss (#72): images pasted or dropped into the chat as conversation
// context. Their pixels are bounded like viewport snapshots (the latest two
// image items keep pixels at a context boundary); the authoring intents keep
// theirs. Every user image is a reference, never geometry authority.
enum class AssistantImageMode { InspireDesign, ImageToCAD, Discuss };
enum class AssistantImageDecoder { Platform, Portable };
const char* assistantImageModeName(AssistantImageMode mode) noexcept;
// User-owned bytes only: no path or remotely fetched image enters provider history.
struct AssistantImageAttachment {
    std::string name,mimeType,base64;
    unsigned width=0,height=0,thumbnailWidth=0,thumbnailHeight=0;
    std::vector<unsigned char> thumbnailRGBA;
    std::optional<std::uint64_t> viewportRevision;
};
struct AssistantImageDimensions {std::optional<double> width,height,depth;};
AssistantImageDimensions parseAssistantImageDimensions(const std::array<std::string,3>& fields);
AssistantImageAttachment assistantImageAttachment(const std::vector<unsigned char>& bytes,const std::string& name,
    AssistantImageDecoder decoder=AssistantImageDecoder::Platform);
AssistantImageAttachment loadAssistantImageAttachment(const std::string& path);
inline constexpr std::size_t assistantReferenceLimit=32;
// #72: an image pasted from the clipboard is scaled to this long side and
// re-encoded within this many bytes before it becomes an attachment; the image
// payload of one message stays within assistantMessageImageBytes (base64).
inline constexpr unsigned assistantPastedImageSide=1568;
inline constexpr std::size_t assistantPastedImageBytes=1024*1024,assistantMessageImageBytes=6*1024*1024;
arkjson::Value assistantUserMessageWithImages(const std::string& text,std::span<const AssistantImageAttachment> images,
    AssistantImageMode mode=AssistantImageMode::InspireDesign,const AssistantImageDimensions& dimensions={});
arkjson::Value assistantUserMessage(const std::string& text,
    const std::optional<AssistantImageAttachment>& image={},AssistantImageMode mode=AssistantImageMode::InspireDesign,
    const AssistantImageDimensions& dimensions={});
void validateAssistantUserMessage(const arkjson::Value& message);
// #72: objects the user added to the chat (bodies, occurrences, faces, edges,
// curves, mesh patches), sent with the message as structured references the
// agent reads with its own tools. Identity only: no geometry is copied here.
struct AssistantChatReference {
    std::string kind,name,owner,label,topology;
    std::uint64_t feature=0,node=0,revision=0;int copy=0;
    std::vector<std::uint32_t> meshTriangles,meshVertices;
};
inline constexpr std::size_t assistantChatReferenceLimit=24;
// The text appended to the user's message: a short instruction and one JSON
// object (schema ark.chat-references.v1). Throws when empty or over the limit.
std::string assistantChatReferencesBlock(std::span<const AssistantChatReference> references,std::uint64_t currentRevision);
// Configuration contains an environment-variable NAME, never an API key.
struct AssistantConfig {
    AssistantAuthMode authMode=AssistantAuthMode::ApiKey;
    AssistantProtocol protocol=AssistantProtocol::Responses;
    std::string provider="openai"; // Preset identity; not credentials or a model choice.
    std::string endpoint="https://api.openai.com/v1/responses";
    std::string model; // Explicit user choice; no implicit paid model.
    std::string reasoningEffort; // Empty: provider default; explicit values are model-dependent.
    std::string apiKeyEnv="OPENAI_API_KEY"; // Empty only for unauthenticated local servers.
    unsigned maxOutputTokens=8192; // Required per-response max_tokens for Messages; not a run budget.
    unsigned maxRounds=0; // Zero: continue until completion/cancel; optional bounded test/host mode.
    std::string onboardingPack; // Static source-owned guide, refreshed when its build/content changes.
    std::string traceRole; // ARK_ASSISTANT_TRACE label, such as a team role id; never sent to providers.
    // Advertise specialist tools only after their onboarding topic is loaded
    // (agent_onboard or the preloaded guide); core tools are always offered.
    bool deferSpecialistTools=false;
    // Lets a response batch independent calls (the API default). The runtime
    // still executes at most one document write per response.
    bool parallelToolCalls=true;
    // A/B options, off by default; neither is a turn or token budget.
    // resultHandleBytes: a successful read result larger than this enters history
    // as its shape plus a handle; result_get returns selected paths from the
    // full result held for this turn. Zero keeps whole results in history.
    std::size_t resultHandleBytes=0;
    // projectionStepBytes: once history is projected, keep that projected prefix
    // byte-identical and append new items verbatim until the request grows by
    // this many bytes, then project again (an epoch boundary). Below the
    // projection threshold the history is then sent verbatim, without graph
    // deduplication. Zero re-projects every round. Studio defaults it (083D).
    std::size_t projectionStepBytes=0;
    // 083D: every Nth epoch boundary of a run replaces the per-call excerpts
    // older than the recency window with one host-built task ledger, and the
    // next write needs a fresh doc_info. Zero never rolls up; it needs a
    // nonzero projectionStepBytes. Context hygiene only: never a turn/token budget.
    unsigned projectionResetEpochs=0;
    // 083D: host-owned epoch/ledger state of this conversation, carried across
    // runs (makeAssistantProjectionState; one run at a time per state). A run
    // starts it clean when the conversation was replaced, cleared or edited (the
    // frozen prefix no longer hashes to the same bytes) or the route changed.
    // Null keeps per-run state. It never changes host history.
    std::shared_ptr<AssistantProjectionState> projectionState;
    // 083D CLI routes (Claude Code, ACP). With projectionStepBytes and
    // projectionResetEpochs both nonzero, a CLI session that starts from history
    // above the proactive threshold carries the task ledger for exchanges older
    // than the recency window (half the threshold). cliSessionProjectionBytes is
    // an opt-in lower session-start threshold for A/B runs (zero: unchanged).
    std::size_t cliSessionProjectionBytes=0;
    // 083D Claude Code: after an automatic compact_boundary, restart the CLI
    // session seeded from ARK's own projection (task ledger plus recency window)
    // of the complete host history. Needs the ledger options above. Studio
    // defaults it on; never a turn/token budget.
    bool cliCompactionReseed=false;
    // 090B context cycle: what one conversation's requests carry between USER
    // prompts. kContextCycleWarmPrompts prompts append only, each of the next
    // kContextCycleCompactions prompts starts with one compaction, and the prompt
    // after that starts a new context from a host-built handoff (an internal
    // "/clear"; host history is never truncated). It needs projectionState and
    // the host's assistantNoteUserPrompt calls. The byte limits and the proactive
    // size bound stay overrides and count as compactions. Studio defaults it on;
    // it never stops, shortens or caps a run and is not a turn/token budget.
    bool contextCycle=false;
    // API-key OpenAI only: key prompt caching by model, instructions, traceRole
    // and the leading guide, not by tools or the projection header, so loading
    // a topic or projecting history keeps the same cache routing.
    bool stablePromptCacheKey=false;
    // ChatGPT plan only: send that same role key as prompt_cache_key. Unkeyed
    // plan requests are routed by prefix alone. Off in the core; Studio turns
    // it on through applyAssistantProjectionDefaults (085A).
    bool planPromptCacheKey=false;
    // First-party Claude Messages with deferSpecialistTools: send the whole tool
    // list from the start with specialist tools deferred, and surface a loaded
    // topic with tool_addition blocks, so the tool list never changes.
    bool anthropicToolAdditions=false;
    bool memoryPrefetch=false; // Studio opts in; separate untrusted startup data, not a static guide.
    bool imageInputSupported=true; // Host capability override; false rejects pixels explicitly.
    unsigned timeoutSeconds=90;
    std::size_t maxResponseBytes=4*1024*1024;
    std::size_t maxConversationBytes=8*1024*1024; // Outgoing request bound; original host evidence is retained separately.
    // Offline CLI protocol seam (ACP and Claude Code stream-json); never persisted.
    // Native CLI routes use the CLI's own login.
    std::function<std::unique_ptr<AssistantAcpChannel>()> acpChannelFactory;
};
// Provider-reported usage only. Missing/invalid usage never becomes zero-cost
// evidence. Cached/reasoning counts are subsets, not extra tokens to add.
struct AssistantUsage {
    std::uint64_t inputTokens=0, outputTokens=0, totalTokens=0;
    std::uint64_t cachedInputTokens=0, reasoningTokens=0;
    unsigned reportedResponses=0, missingResponses=0;
};
void accumulateAssistantUsage(AssistantUsage& total,const AssistantUsage& delta);
std::string assistantUsageLabel(const AssistantUsage& usage);
// Measured local wall time and serialized request bytes, separate from provider
// token receipts. Tool time includes the host's queue/serialization wait.
struct AssistantPerformance {
    std::uint64_t providerRequests=0,providerMilliseconds=0,toolCalls=0,toolMilliseconds=0;
    std::uint64_t requestBytes=0,inputBytes=0,toolSchemaBytes=0,maxRequestBytes=0;
    std::uint64_t lastProviderMilliseconds=0,lastToolMilliseconds=0;
    std::uint64_t lastRequestBytes=0,lastInputBytes=0,lastToolSchemaBytes=0;
    std::uint64_t originalHistoryBytes=0,instructionBytes=0,messageBytes=0,toolResultBytes=0,projectedRequests=0;
    std::uint64_t lastOriginalHistoryBytes=0,lastInstructionBytes=0,lastMessageBytes=0,lastToolResultBytes=0;
    // Provider prompt caches reuse only a byte-identical prefix: bytes this request
    // shares with the previous request of the same turn, and where it diverged.
    std::uint64_t prefixComparedRequests=0,prefixComparedBytes=0,prefixReuseBytes=0,lastPrefixReuseBytes=0;
    std::string lastPrefixBreak;
    // 083D: stable-projection epoch boundaries and task-ledger roll-ups built in
    // this run (CLI routes: projected session starts and ledger seeds).
    std::uint64_t projectionEpochs=0,ledgerResets=0;
    // 083D Claude Code: compact_boundary packets observed during active turns,
    // and CLI sessions restarted from ARK's projection after one.
    std::uint64_t cliCompactions=0,cliSessionRestarts=0;
    // 090B context cycle: compactions (scheduled or forced) and clears this run
    // opened (CLI routes: at session starts).
    std::uint64_t contextCompactions=0,contextClears=0;
};
void accumulateAssistantPerformance(AssistantPerformance& total,const AssistantPerformance& delta);
arkjson::Value assistantContextMetrics(const AssistantPerformance&);
struct AssistantEvent {
    // Reasoning: human-readable reasoning text the provider actually returned
    // for one response (summaries, chat reasoning_content, visible thinking).
    // Never emitted for encrypted/redacted reasoning; never paraphrased.
    enum Kind { Status, Text, ToolStart, ToolEnd, Usage, Reasoning } kind=Status;
    std::string text; // Tool events contain only tool name; never credentials.
    AssistantUsage usage; // Usage events: cumulative snapshot for this run.
    AssistantPerformance performance; // Usage/ToolEnd: cumulative measured snapshot for this run.
    bool providerRetry=false; // Status: transient transport recovery, suitable for the visible log.
    // Usage: bounded categorical transport/envelope evidence; no provider body,
    // model-generated arguments, text, request IDs or credentials.
    arkjson::Value providerOutcome;
};
struct AssistantResult {
    arkjson::Value conversation=arkjson::Value::makeArr();
    std::string text;
    unsigned rounds=0;
    AssistantUsage usage;
    AssistantPerformance performance;
    // Host-observed tool_feedback outcome for actions this run created (076A):
    // state complete/pending/no_actions, run counts, pending IDs and backlog.
    arkjson::Value feedback;
};
// A bounded turn yielded after real tool receipts. Hosts may continue the
// retained, protocol-complete history; this is not a request to replay writes.
struct AssistantRoundLimit : std::runtime_error {
    unsigned rounds;
    explicit AssistantRoundLimit(unsigned value):std::runtime_error("Assistant reached its round limit; previously applied changes remain in the document. Continue from retained receipts after inspecting the current revision."),rounds(value){}
};
struct AssistantTransportError : std::runtime_error {
    explicit AssistantTransportError(const std::string& detail):std::runtime_error(detail){}
};
// Typed HTTP rejection before any usable response output. Never use this for
// incomplete streams, timeouts or failures after output has begun.
struct AssistantHttpError : std::runtime_error {
    unsigned statusCode;
    bool safeToRetry;
    std::optional<std::uint64_t> retryAfterMilliseconds;
    std::string errorCode,requestId,label,errorParam,failureCategory;
    AssistantHttpError(unsigned status,bool retryable,std::optional<std::uint64_t> retryAfter={},
        std::string code={},std::string id={},std::string source="Assistant provider",std::string param={},std::string category="http_failure");
};
std::optional<std::uint64_t> assistantRetryAfterMilliseconds(const std::string& header,std::int64_t nowUnix=-1);
using AssistantTool=std::function<arkjson::Value(const std::string&,const arkjson::Value&)>;
using AssistantEvents=std::function<void(const AssistantEvent&)>;
// Optional host messages consumed before each provider request. Return an array
// of Responses input messages, or null/empty when there is no new input. The
// messages become part of the retained conversation, including on continuation.
using AssistantInbox=std::function<arkjson::Value()>;
// Successful input/output/tool-history checkpoints, also retained by a host if
// a later round fails. A checkpoint is conversation evidence, not run success.
using AssistantHistory=std::function<void(const arkjson::Value&)>;
// One synchronous run's user mailbox. Owns real user image bytes; enqueue is
// atomic and validates the connector/request bound before accepting input.
// UI hosts copy requestVersion onto queued tools, then call current again at
// execution time. Geometry already executing is allowed to finish.
class AssistantSteering {
public:
    AssistantSteering(const AssistantConfig& config,const arkjson::Value& tools,const arkjson::Value& history);
    ~AssistantSteering();
    AssistantSteering(const AssistantSteering&)=delete;
    AssistantSteering& operator=(const AssistantSteering&)=delete;
    bool enqueue(const arkjson::Value& userMessage);
    arkjson::Value inbox(); // FIFO; called immediately before each provider request.
    void checkpoint(const arkjson::Value& history);
    std::uint64_t requestVersion() const;
    bool current(std::uint64_t requestVersion) const;
    bool finish(); // Closes only when all accepted steering was consumed.
    void cancel() noexcept; // Rejects new input; retained pending evidence remains available.
    arkjson::Value pending() const;
    arkjson::Value history() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
// Explicit readOnlyHint is required. Unknown tools are conservatively writes;
// tool_feedback is an audit receipt and can still resolve earlier activity.
bool assistantToolReadOnly(const arkjson::Value& tools,const std::string& name,const arkjson::Value& args={});
// Local transport preflight while an in-flight history can still have an
// unanswered call batch. Discards only those incomplete calls in the temporary
// validation copy; retained evidence is never rewritten or completed by inference.
void validateAssistantSteeringInput(const AssistantConfig& config,const arkjson::Value& history,const arkjson::Value& tools);
// Injectable offline transport. Native transport reads credentials internally,
// only after validation. Neither requests nor callbacks contain the API key.
using AssistantTransport=std::function<arkjson::Value(const AssistantConfig&,const arkjson::Value&,const std::atomic_bool*)>;
// Host pause gate plus deterministic offline wait/jitter seams. Runtime policy
// remains three retries for pre-output HTTP 500/502/503/504; no turn/token budget.
struct AssistantRetryHooks {
    std::function<void()> checkpoint;
    std::function<void(std::uint64_t,const std::atomic_bool*)> wait;
    std::function<unsigned()> jitterMilliseconds;
    std::function<arkjson::Value()> completionCheck; // Host finalization gate.
    std::function<bool()> requestCurrent; // Steering invalidates old writes/final replies.
    std::function<bool()> acceptCompletion; // Atomic host close; false continues pending input.
    std::function<bool()> inputPending; // Final-only gate; passive teammate context need not wake a finished turn.
};

// Readable reasoning carried by one normalized output item: Responses
// summary_text/reasoning_text parts, chat reasoning_content (ark_chat_reasoning)
// and Messages thinking text. Encrypted or redacted reasoning yields
// present=true with empty text; the opaque payload is never decoded.
struct AssistantReasoningText {bool present=false;std::string text;};
AssistantReasoningText assistantReasoningText(const arkjson::Value& outputItem);
// Whether requests on this connector ask for readable reasoning summaries
// (official OpenAI Responses: ChatGPT plan, or an explicit API-key effort).
bool assistantRequestsReasoningSummary(const AssistantConfig& config);

void validateAssistantConfig(const AssistantConfig& config);
// History size above which completed tool exchanges are proactively projected:
// 96 KiB for Ollama, 512 KiB for other HTTP connectors.
std::size_t assistantProactiveProjectionBytes(const AssistantConfig& config);
std::size_t assistantProjectionStepOption(const AssistantConfig& config,const char* value);
bool assistantPlanCacheKeyOption(const char* value);
// Studio defaults (the core defaults stay off). env returns a variable's
// value or null. ARK_PROJECTION_STEP_BYTES defaults to half of the
// proactive threshold (bounds 16 KiB..4 MiB); ARK_PROJECTION_RESET_EPOCHS
// defaults to 3 (bounds 1..1024). An explicit 0 disables either; an unset or
// unparsable value keeps the default. ARK_CLI_COMPACTION_RESEED=0 turns the
// Claude Code compaction restart off (default on). ARK_CLI_SESSION_PROJECTION_BYTES
// opts into a lower CLI session-start threshold (bounds 16 KiB..the proactive
// threshold); unset, 0 or unparsable leaves the thresholds unchanged.
// ARK_PROMPT_CACHE_KEY=none turns the ChatGPT plan role key off.
// ARK_CONTEXT_CYCLE=0 turns the 090B context cycle off (default on).
void applyAssistantProjectionDefaults(AssistantConfig& config,const std::function<const char*(const char*)>& env);
std::shared_ptr<AssistantProjectionState> makeAssistantProjectionState();
// 090B context cycle constants: prompts per context = warm + compactions.
// A scheduled compaction keeps the latest tool exchanges verbatim within the
// proactive threshold divided by kContextCycleRecencyDivisor. More than
// kContextCycleSnapshotImages snapshot images on the wire force a compaction.
inline constexpr unsigned kContextCycleWarmPrompts=3,kContextCycleCompactions=2;
inline constexpr std::size_t kContextCycleRecencyDivisor=8,kContextCycleSnapshotImages=8;
// 090B: the host that owns a conversation counts its real user prompts; the
// core cannot tell them from other user-role items (teammate mail, snapshot
// evidence). Note once per prompt before its message can reach the
// conversation (a new run's input or the steering inbox); retract the note
// when the message was not accepted. Thread-safe. A noted prompt takes effect
// at the first request that sees new user-role input.
void assistantNoteUserPrompt(AssistantProjectionState& state);
void assistantRetractUserPrompt(AssistantProjectionState& state);
// Diagnostics only: epochs, ledger_resets, frozen_prefix_items, ledger_calls,
// active and clean_starts of a carried state; 090B adds context_prompts,
// context_compactions, context_serial, context_floor, context_handoff and
// pending_user_prompts.
arkjson::Value assistantProjectionStateSummary(const AssistantProjectionState& state);
bool assistantKeyAvailable(const AssistantConfig& config);
arkjson::Value assistantFunctionTools(const arkjson::Value& mcpTools);
// Deduplicate annotations only when both visible tools expose identical command
// items. schemaField is inputSchema for compact MCP and parameters for providers.
void compactSharedCommandHelp(arkjson::Value& catalogue,const char* schemaField);
// 090B lean wire schemas (ARK_LEAN_COMMAND_SCHEMA=0 turns them off). doc_apply
// lists its specialised command fields (drawing, native, part, part_patch,
// pattern, entity, sheet, hud) by name and type; agent_onboard{topic:"commands",
// command:"field:<name>"} returns each one's full canonical schema. doc_preview
// lists every field by name and type plus the op list and points to doc_apply.
// The canonical AgentSession::tools() schema is unchanged; the host still
// validates every command with its own strict rules.
bool leanCommandSchemaEnabled090B();
const std::vector<std::string>& leanCommandFields090B();
void leanCommandSchemas090B(arkjson::Value& catalogue,const char* schemaField);
arkjson::Value assistantRequest(const AssistantConfig& config,const arkjson::Value& conversation,const arkjson::Value& mcpTools,bool* historyProjected=nullptr);
// 083D CLI routes: the canonical request whose input is the retained context
// that starts a Claude Code or ACP session. Without both ledger options, or at
// or below the session threshold, this is assistantRequest unchanged. Above it
// the exchanges older than the recency window are rolled into one task ledger.
// compactionRestart forces that roll-up regardless of the threshold; preview
// leaves config.projectionState and the trace untouched.
// With the 090B context cycle (contextCycle and projectionState) the session
// start carries the cycle's wire instead; compacted/cleared report the boundary
// this start opened and contextPrompts/contextSerial the cycle position.
struct AssistantSessionStart {
    arkjson::Value request;
    bool projected=false,ledger=false,carried=false,compacted=false,cleared=false;
    std::size_t ledgerCalls=0,historyBytes=0,retainedBytes=0,thresholdBytes=0;
    std::uint64_t projectionEpoch=0;
    unsigned contextPrompts=0,contextSerial=0;
};
AssistantSessionStart assistantSessionStartRequest(const AssistantConfig& config,const arkjson::Value& conversation,
    const arkjson::Value& mcpTools,bool compactionRestart=false,bool preview=false);
// input: user prompt string, or complete Responses input array including history.
// Synchronous: call on a worker. Host serializes tool callback on its UI/session thread.
// Throws on cancellation, invalid configuration/response, transport or round limit.
// Prior successful document mutations are NOT rolled back when a later round fails.
// Specialist tools by onboarding topic; a tool absent from this map is core.
const std::vector<std::pair<std::string,std::vector<std::string>>>& assistantSpecialistToolTopics();
// The tools advertised for the next request: core tools in catalogue order,
// then each loaded topic's tools in load order, so a load appends.
arkjson::Value assistantActiveTools(const arkjson::Value& tools,const arkjson::Value& conversation,const std::string& onboardingPack);
// The full catalogue in its own order for AssistantConfig::anthropicToolAdditions:
// specialist tools not preloaded carry ark_deferred, and ark_loaded_by names the
// call that loaded their topic. The Messages adapter consumes and strips both.
arkjson::Value assistantDeferredCatalogue(const arkjson::Value& tools,const arkjson::Value& conversation,const std::string& onboardingPack);
AssistantResult runAssistant(const AssistantConfig& config,const arkjson::Value& input,
    const arkjson::Value& mcpTools,const AssistantTool& callTool,
    const AssistantEvents& events={},const std::atomic_bool* cancel=nullptr,
    const AssistantTransport& transport={},const AssistantInbox& inbox={},
    const AssistantHistory& history={},const AssistantRetryHooks& retryHooks={});
}
