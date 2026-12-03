#pragma once
#include <cstddef>
#include "ark/resource_policy_071d.hpp"

namespace ark {
// Derived diagnostics for the most recent recompute on the calling thread.
// They have no document/revision authority and are never persisted.
struct EvaluationSchedulerDiagnostics070A {
    std::size_t dirtyCandidates=0;
    std::size_t readinessChecks=0;
    std::size_t dependencyWakeups=0;
    std::size_t inputLookups=0;
    std::size_t harvestChecks=0;
    std::size_t peakRunningJobs=0;
    ResourcePolicy071D resourcePolicy;
    std::uint64_t minimumPayloadLimitBytes=0;
    unsigned peakOwnerNativeThreads=0;
    std::uint64_t peakAdmittedPayloadBytes=0,largestJobSnapshotBytes=0,sharedInputBytesReferenced=0;
    // 084A: saved-sketch extrusions whose closure was proven static, and how
    // many of them were actually evaluated as pool jobs in this recompute.
    std::size_t staticSketchExtrusions084A=0,staticSketchExtrusionJobs084A=0;
    // 084A: most completed results held before their ordered publication.
    std::size_t peakUnpublishedResults084A=0;
    std::size_t cablePoseSolves=0,boundCableJobs=0;
};
EvaluationSchedulerDiagnostics070A evaluationSchedulerDiagnostics070A();
}
