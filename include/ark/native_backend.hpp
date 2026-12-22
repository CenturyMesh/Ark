#pragma once
#include <functional>
#include "ark/json.hpp"
#include "ark/mesh.hpp"
#include "ark/geometry_storage_032d.hpp"
#include "ark/document_container.hpp"
#include <memory>
namespace ark {
class Document;
struct NativeDocumentResultContext;
class NativeDocumentResultScope {
    std::shared_ptr<NativeDocumentResultContext> previous;
public:
    explicit NativeDocumentResultScope(std::shared_ptr<NativeDocumentResultContext> context);
    ~NativeDocumentResultScope();
    NativeDocumentResultScope(const NativeDocumentResultScope&)=delete;
    NativeDocumentResultScope& operator=(const NativeDocumentResultScope&)=delete;
};
// Optional portable native results remain derived data. Matching loaded entries
// pass through the current native worker's snapshot validation before reuse.
// Entries beyond the derived capacity are omitted in document order rather than
// failing the save; omitted bodies are evaluated normally on the next open.
struct NativeDocumentResultsReport {
    size_t entries=0,bytes=0,omittedEntries=0,omittedBytes=0;
    size_t capacityBytes=maxDocumentDerivedBytes,capacityEntries=maxDocumentDerivedEntries;
};
DocumentDerivedPayloads nativeDocumentResults(const Document& document,NativeDocumentResultsReport* report=nullptr,
                                              size_t capacityBytes=maxDocumentDerivedBytes,size_t capacityEntries=maxDocumentDerivedEntries);
arkjson::Value stageNativeDocumentResults(Document& document,DocumentDerivedPayloads records);
arkjson::Value nativeWorkerRequest(const arkjson::Value& request);
// Display-only worker result; retains the validated channels without an expanded JSON number tree.
NativePayload nativeDisplayTessellation(const arkjson::Value& request);
// Aggregate identity for a fully resolved host boolean sequence. On a miss one
// worker request runs every pairwise step; portable hits validate the saved
// final B-rep in the worker, never replaying the intermediate CSG.
arkjson::Value nativeBooleanSequenceRequest(const arkjson::Value& request);
arkjson::Value nativeModelRequest(const arkjson::Value& request);
arkjson::Value nativeKernelInfo();
// 090B: releases least recently used decoded native results until `bytes`
// accounted bytes left the process-wide RAM tier; returns the bytes released.
// The authenticated disk cache is untouched. Thread-safe.
size_t releaseNativeDecodedCache090B(size_t bytes) noexcept;
// Opt the calling process out of Windows EcoQoS execution-speed throttling
// (native workers are opted out when started). No effect elsewhere.
void disableProcessPowerThrottling();
// 084A: measures and pins the native producer files now, exactly as the first
// cacheable native request would, so that work can overlap document reading.
// Never throws; requests still verify the producer identity themselves.
void prepareNativeProducerIdentity084A() noexcept;
// Thread-local request allowance; returns previous value (0 inherits host setting).
int setNativeThreadBudget(int threads);
// 046B: thread-local control of native requests made by this thread. A true
// predicate stops the isolated worker (polled every 50 ms) and throws an error
// containing NATIVE_CANCELLED; limitMs replaces the default 30000 ms per-request
// watchdog only inside the scope. A timeout keeps the "worker limit" wording.
// Evaluation children inherit a copy of this policy. The predicate may run
// concurrently on those threads: captured state must be thread-safe and live
// until all requests using the policy have finished.
class NativeRequestControlScope {
    const std::function<bool()>* previousCancel;unsigned previousLimit;std::function<bool()> cancel;
public:
    NativeRequestControlScope(std::function<bool()> cancelled,unsigned limitMs);
    ~NativeRequestControlScope();
    NativeRequestControlScope(const NativeRequestControlScope&)=delete;
    NativeRequestControlScope& operator=(const NativeRequestControlScope&)=delete;
};
// Own a copy of the calling thread's policy for a child evaluation task. The
// scope on that task restores the pool thread's previous policy on every exit.
struct NativeRequestControl {std::function<bool()> cancelled;unsigned limitMs=30000;bool failureAdvice=false;};
NativeRequestControl captureNativeRequestControl();
// 092A: inside the scope a rejected fillet or chamfer may spend up to about one
// second looking for a size that builds and names it in the error. Authoring
// calls enable it; drags, solvers and samplers that expect failures do not.
class NativeFailureAdviceScope {
    bool previous;
public:
    explicit NativeFailureAdviceScope(bool enabled);
    ~NativeFailureAdviceScope();
    NativeFailureAdviceScope(const NativeFailureAdviceScope&)=delete;
    NativeFailureAdviceScope& operator=(const NativeFailureAdviceScope&)=delete;
};
unsigned nativeRequestLimitMs(); // effective per-request limit on this thread
// Read-only calling-thread phase: an isolated process has been resumed or its
// resident request event signalled. False during cache lookup/shared admission.
bool nativeRequestExecuting();
arkjson::Value exportNativeBrep(const std::string& brep,const std::string& path);
Mesh nativeResultMesh(const arkjson::Value& result);
inline Mesh nativeResultMesh(const NativePayload& result){return result.displayMesh();}
}
