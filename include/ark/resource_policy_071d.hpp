#pragma once
#include "ark/json.hpp"
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace ark {
struct ResourceHardware071D {
    std::uint64_t totalRamBytes=0,availableRamBytes=0;
    unsigned logicalThreads=0,physicalCores=0;
    // 090B: this process only, zero when unknown. Commit is private committed
    // memory (Windows PrivateUsage, Linux VmRSS+VmSwap); peaks are process lifetime.
    std::uint64_t processCommitBytes=0,processWorkingSetBytes=0,processPeakCommitBytes=0,processPeakWorkingSetBytes=0;
    // 090B: bytes optional caches already gave back against the current overage
    // that this commit sample does not reflect yet (see ProcessBudgetLedger090B).
    std::uint64_t processBudgetReleasedBytes=0;
};
struct ResourceOverrides071D {
    std::optional<unsigned> cpuThreads,featureWorkers,nativeThreads;
    std::optional<std::uint64_t> decodedCacheBytes,payloadBytes;
    bool nativeCacheEnabled=true;
    std::vector<std::string> warnings;
    // 090B: ARK_PROCESS_MEMORY_MAX_MB, a soft budget for the process commit.
    // Absent or zero: no budget, and the policy is exactly the hardware policy.
    std::optional<std::uint64_t> processBudgetBytes;
};
struct ResourcePolicy071D {
    ResourceHardware071D hardware;
    std::uint64_t reserveBytes=0,availableHeadroomBytes=0,reclaimableDecodedBytes=0;
    std::uint64_t decodedTargetBytes=0,decodedLimitBytes=0,payloadTargetBytes=0,payloadLimitBytes=0;
    unsigned cpuThreads=1,defaultFeatureWorkers=1,requestedFeatureWorkers=1,featureWorkers=1,nativeThreadsPerWorker=1,ownerNativeThreads=1;
    std::size_t decodedEntryLimit=128;
    std::size_t eligibleTasks=std::numeric_limits<std::size_t>::max();
    std::size_t estimatedParallelWidth=std::numeric_limits<std::size_t>::max();
    bool memoryKnown=false,physicalCoresKnown=false,decodedOverride=false,payloadOverride=false,featureOverride=false;
    bool decodedPressureLimited=false,payloadPressureLimited=false,workersPressureLimited=false;
    std::vector<std::string> reasons,warnings;
    // 090B: over the soft process budget the decoded RAM tier does not grow and
    // releases only the outstanding part of the overage (overage minus what was
    // already released), so a constant overage is released once, not per sample.
    // payloadLimitBytes is a ceiling of the nominal target minus the overage.
    // Optional tiers only: exact evaluation is never rejected for it and nothing
    // here is a hard process limit.
    std::uint64_t processBudgetBytes=0,processOverBudgetBytes=0,processReleasedBytes=0,processOutstandingBytes=0;
    bool processOverride=false,processPressureLimited=false;
};
// 090B: soft-budget hysteresis. Released bytes stay credited until the commit
// sample reflects them (it falls by as much) or the process is under budget.
struct ProcessBudgetLedger090B {std::uint64_t lastCommitBytes=0,releasedBytes=0;};
// Settles the ledger for a new commit sample; returns the credited bytes.
std::uint64_t settleProcessBudget090B(ProcessBudgetLedger090B&,std::uint64_t commitBytes,std::uint64_t budgetBytes);
void creditProcessBudget090B(ProcessBudgetLedger090B&,std::uint64_t releasedBytes);
// The process-wide ledger read by currentResourcePolicy071D. Callers that gave
// memory back because of processOutstandingBytes credit it here. Thread-safe.
void creditProcessBudgetRelease090B(std::uint64_t releasedBytes) noexcept;
ResourceHardware071D probeResourceHardware071D();
// MemAvailable from Linux /proc/meminfo text in bytes; empty when absent or malformed.
std::optional<std::uint64_t> memAvailableBytes071D(const std::string& meminfo);
ResourceOverrides071D resourceOverrides071D();
ResourcePolicy071D selectResourcePolicy071D(const ResourceHardware071D&,const ResourceOverrides071D&,
    std::size_t eligibleTasks=std::numeric_limits<std::size_t>::max(),std::uint64_t retainedDecodedBytes=0,
    std::size_t estimatedParallelWidth=std::numeric_limits<std::size_t>::max());
ResourcePolicy071D currentResourcePolicy071D(std::size_t eligibleTasks=std::numeric_limits<std::size_t>::max(),std::uint64_t retainedDecodedBytes=0,
    std::size_t estimatedParallelWidth=std::numeric_limits<std::size_t>::max());
arkjson::Value resourcePolicyReceipt071D(const ResourcePolicy071D&);
}
