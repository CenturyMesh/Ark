# Rebuild performance — 084A

**A.04 — Verificado no escopo local** for the synthetic fixtures, edits and
machine below. This note covers the recompute engine between an accepted edit
and the published result: native request overhead, feature scheduling and the
native result cache. Geometry acceptance, `expected_revision`, atomic
publication, explicit rejections, cache keys, document format and tolerances are
unchanged. Broader A.04 (three-size p95 interaction, user documents, other
machines) remains **Parcial**.

The measurements on this page were taken during development, against 082D.
The integrated 084A tree (this work plus the open-path changes) was measured
against 083D; those results are in [084A](iterations/084A.md).

## What was measured first

A temporary host-side phase tracer (removed before delivery) and the existing
worker profiler (`ARK_NATIVE_PROFILE_DIRECTORY`) split each edit. On the
unmodified tree, per native request:

| Cost per native request (unmodified, local) | Where | Observed |
|---|---|---:|
| Producer identity: directory listing plus stat, open and file-ID query of every worker DLL (34 here), under one process-wide mutex | host, `native_result_cache.inl` `producer()` | 13.7 ms average over 377 requests of a medium session with 8 workers, including the one-time DLL hashing; the `last_write_time` stats alone took 1.6 ms per call in isolation |
| Module audit: Toolhelp module snapshot plus `fs::canonical` of every loaded module | worker, `occt_worker.cpp` | 8.7 ms (small fixture, 90 requests) |
| Cache capacity scan after every store | host, `store()` | 0.4–1.2 ms with an almost empty cache; 18.3 ms at the 8192-entry bound (synthetic directory) |
| Modelling, tessellation, validation, serialization | worker | about 20–33 ms, load dependent |

The scheduler had two structural limits. Every saved-sketch extrusion was an
owner-only barrier, so each part's `Body → Drilled → Final` chain could start
only after the owner had published every earlier part. And a completed but
unpublished pool result kept its worker slot until ordered publication, so the
look-ahead window was only `feature_workers` rows. Medium early edits used about
1.8 busy cores out of 16 logical threads. The independent 084A audit
([PERFORMANCE_AUDIT_084A](PERFORMANCE_AUDIT_084A.md)) reports the same four
causes on its own fixtures.

## Changes

### 1. Producer identity: not changed here

The host-side `producer()` cost is addressed by the verified producer census of
[open performance 084A](OPEN_PERFORMANCE_084A.md) in the same file. An earlier
draft of this work had its own pinned-file fast path for the same cost; it was
removed so the two changes do not solve one problem twice. `producer()` is
unchanged by this note. Column B below therefore excludes that saving; column M
is a scratch merged preview of this work plus the census.

### 2. Worker module-audit memo (`src/app/occt_worker.cpp`)

The audit that sets `native_cache_producer_local` depends only on the loaded
module list and its paths. A resident worker serves many requests with one
module list. The worker now builds a signature of that list through the loader
(`K32EnumProcessModules` + `GetModuleFileNameW`, no file access). A request with
the same signature as the last *passed* audit reuses it; any load or unload
reruns the full audit. A failed or unverifiable audit is never remembered.

### 3. Native cache capacity scan (`src/native_result_cache.inl`, `store()`)

The capacity scan visited every cache entry after every store. In a long-used
cache at the 8192-entry bound, every store evicted one entry after a full scan.
The process now keeps the last scan's totals plus its own later stores. While
that estimate stays within both bounds, a scan would evict nothing and is
skipped. When a bound is exceeded, the same scan evicts the same
least-recently-used entries (current file times, never the entry just written)
down to a low-water mark 1/32 below each bound. Every 256th store rescans, which
accounts for other processes sharing the directory. **Behavior difference:** a
full cache is trimmed in batches to 97% of its bounds instead of one entry per
store, and writes by another process are counted at the next scan rather than
the next store. This affects only which cached results are retained, never
geometry.

### 4. Static saved-sketch extrusions on the pool (`src/evaluate.cpp`)

A native `extrude` of one saved sketch, with no input body, reads only that
solved sketch, its plane's datum chain and the parameter values. These are fixed
before the history loop when the closure contains no feature, occurrence,
projection or geometry-supported datum: unprojected sketches are solved once
before the first feature, and datums without `support` are pure parameter
frames. Such an extrusion is now pool-eligible. Its worker snapshot carries
exact copies of that sketch and datum chain (taken on the owner thread). Every
other named consumer keeps the ordered owner barrier, including sketches on a
datum with any `support` (even a pure `offset_plane`), projected sketches,
`source_face`/`up_to_face` extrusions, inline profiles, combined-Boolean modes,
occurrence/instance consumers, sketches with an error, history rollback and
partial assembly load. Cache keys, dependency diagnostics (`dependency_scope`
`semantic`) and publication order are unchanged.

### 5. Look-ahead bounded by RAM admission, not worker slots (`src/evaluate.cpp`)

The worker limit now counts running jobs only. A completed but unpublished
result keeps its measured charge against the existing snapshot admission
allowance (`ARK_FEATURE_PAYLOAD_MAX_MB` / hardware policy) until it is published
in history order. That allowance, not a slot count, bounds the queue of
completed geometry. Running jobs never exceed `feature_workers`. When admission
is full, the scan of later ready rows stops, so earlier rows keep priority and
are not rechecked on every 2 ms poll.

### 6. One in-flight request per resolved cache key (`src/native_result_cache.inl`)

After reopening a document, features with the same resolved native request
share one staged saved result. When two of them ran concurrently they raced:
one took and restored the staged result, the other found it gone and evaluated
fresh. Restored and fresh reports differ in the last bits (area/volume about
1e-15 relative) and in provenance, so which body got which depended on timing.
This exists on unmodified 082D: across 8 reopenings of the medium fixture with
the default 8 workers, 22–23 of 112 bodies had a varying report digest on A
(B-rep bytes never varied), and 0 with one feature worker. The candidate
without change 6 showed 8 of 112; change 4 lets identical saved-sketch
extrusions run concurrently, which adds candidates for this race.

`NativeResultCache` now holds the request's resolved key as in flight for the
lifetime of the request. An identical cacheable request that arrives meanwhile
waits, then runs the unchanged path (local lookup, staged result, evaluation,
store) and so observes exactly what a serial order would: normally the entry
the first one stored, which equals that first result. Requests with different
keys are unaffected. Waiting happens before native admission, polls the
caller's cancellation every 50 ms and throws the usual `NATIVE_CANCELLED`
error. A request never waits on its own key because native requests do not
nest, and the holder never waits on the waiter, so no cycle is possible.
Concurrent identical requests in a recompute also no longer both run OCCT.
A residual case remains: if the first result cannot be stored (larger than the
64 MiB entry limit, or a worker that loaded foreign modules), the second is
still evaluated fresh, as in a serial order.

Evidence: with this change, 0 of 112 (two runs of 8 reopenings, medium) and 0
of 336 (6 reopenings, large) bodies varied, and the parallel reopen digest
equals the one-worker reopen digest of both A and B. The new regression test
fails 3 of 3 times with the claim disabled and passes with it.

New thread-local diagnostics in `EvaluationSchedulerDiagnostics070A`:
`staticSketchExtrusions084A`, `staticSketchExtrusionJobs084A` and
`peakUnpublishedResults084A`. They are never persisted.

## Method

**Fixtures.** `benchmarks/rebuild_084a.cpp` (`ark-rebuild-084a-benchmark`,
excluded from the default build) creates synthetic documents through the normal
revision-checked `doc_apply` path, in batches of at most 120 commands. No user
drawing, session or recovery file is opened. Each part has a parametric sketch
that feeds two native extrusions (a plate and a raised rib), a cylinder boss
placed and fused onto the plate, a three-pin linear pattern cut through it, six
spokes in a circular pattern fused on top, and a filleted copy of the boss.
That is 14 features per part. Every part is an assembly occurrence, chained to
the next by a distance mate. Part widths repeat every five parts, so larger
fixtures contain identical native requests.

| Fixture | Parts | Features | Assembly |
|---|---:|---:|---|
| small | 2 | 28 | 2 occurrences, 1 mate |
| medium | 8 | 112 | 8 occurrences, 7 mates |
| large | 24 | 336 | 24 occurrences, 23 mates |

**Edits.** Each uses a new value per repetition, so changed features miss the
native result cache exactly as a new user value would:

- `leaf`: the rib depth of one part, which nothing consumes;
- `early_part`: the width of part 0's sketch, which changes nine features of
  that one part, mostly a dependent chain;
- `early_global`: plate thickness `t`, used by every part (11 of 14 features
  per part change);
- `appearance`: the opacity of one final body;
- `assembly`: the value of mate 1;
- `full`: a fresh copy of the same authoring, recomputed with
  `ARK_NATIVE_RESULT_CACHE=0`, so every feature is constructed by OCCT;
- `--reopen N` (determinism only): save with derived geometry, then reopen
  into a fresh empty cache N times and compare every body's report and B-rep.

Times are wall-clock milliseconds in the benchmark process: edits are the
complete `doc_apply`; `full` is `Document::recompute`. Busy cores are
(host CPU + native worker child CPU) / wall time over the same interval, from
`GetProcessTimes`; CPU of other processes (for example on-access antivirus
scanning of cache and IPC files) is not included, and values below about
100 ms are not meaningful because process CPU times advance in 15.6 ms ticks.

**Binaries.** A is an export of `HEAD` `ee3490b` (082D) plus only the benchmark
harness (`out/perf-base`). B is this worktree (`out/perf`). M is a scratch tree
(`out/merged-src`, `out/perf-merged`, not delivered): this worktree plus the
open-path sibling's `src/native_result_cache.inl` (merged by `git merge-file`
without conflict), `src/step_export.cpp`, `include/ark/open_profile_084a.hpp`
and `include/ark/native_backend.hpp`. All three use the same llvm-mingw
toolchain, Release, `ARK_WITH_OCCT=ON`, the same patched OCCT SDK and an
identical set of 34 DLLs, copied to `out/bench/{A,B,M}`. No `ARK_*` overrides
were set: the default policy selected 16 CPU threads, 8 feature workers with
2 native threads each, 8 owner native threads and a 510 MiB snapshot allowance.

**Protocol.** Each process starts with a fresh private native cache directory.
Runs interleave A, B, M per fixture for two rounds. Each run makes 2 warm-up
edits and 5 measured edits per type (full recompute: 1 warm-up, 5 measured),
giving 10 samples per cell. Every process run held the shared
`...\ARK\builds\perf-bench.lock` directory and released it on exit. The final
round below ran after the other agents had finished (30 runs, no lock waits,
no failed run). An earlier A/B round under heavier load gave the same ordering
and is kept in `out/bench/runs-final`.

Machine: Intel Core i7-10700KF (8 cores, 16 threads), 31.9 GiB RAM, Windows 11
Pro 10.0.26100, Microsoft Defender real-time protection on. **All numbers below
are local measurements on this machine only.** They are not a claim about other
machines or about the user's own documents.

## Results (local, this machine)

Median and [min–max] ms, 10 samples each. Workers × threads were identical for
B and M.

| Fixture | Edit | Evaluated / reused | A (082D) | B (this work) | M (preview with census) | Workers × threads A → B | Busy cores A → B |
|---|---|---:|---:|---:|---:|---|---|
| small | leaf | 1 / 27 | 17.6 [16.6–25.9] | 12.0 [11.3–13.3] | 8.2 [7.6–8.7] | 1×8 → 1×8 | n/a |
| small | early_part | 9 / 19 | 216.3 [197.9–254.1] | 183.9 [168.6–201.5] | 153.4 [148.6–180.2] | 4×4 → 5×3 | 1.6 → 1.6 |
| small | early_global | 22 / 6 | 490.9 [448.3–543.9] | 267.4 [239.1–317.6] | 225.7 [196.4–248.7] | 7×2 → 8×2 | 1.9 → 3.1 |
| small | appearance | 0 / 28 | 0.4 [0.3–0.4] | 0.4 [0.3–0.7] | 0.3 [0.3–0.4] | — | n/a |
| small | assembly | 0 / 28 | 0.5 [0.5–0.6] | 0.5 [0.5–0.8] | 0.5 [0.5–0.5] | — | n/a |
| small | full | 28 / 0 | 348.9 [327.8–361.6] | 229.1 [198.8–284.4] | 209.8 [196.4–229.5] | 8×2 → 8×2 | 2.4 → 4.4 |
| medium | leaf | 1 / 111 | 19.6 [19.3–20.3] | 14.3 [14.2–17.2] | 10.5 [10.4–11.0] | 1×8 → 1×8 | n/a |
| medium | early_part | 9 / 103 | 205.2 [195.3–219.0] | 178.5 [174.5–187.0] | 151.1 [146.6–160.2] | 4×4 → 5×3 | 1.6 → 1.9 |
| medium | early_global | 88 / 24 | 1635.9 [1619.3–1692.0] | 654.6 [614.7–813.8] | 515.2 [500.2–555.1] | 8×2 → 8×2 | 1.8 → 4.7 |
| medium | appearance | 0 / 112 | 0.9 [0.8–1.0] | 0.9 [0.9–0.9] | 0.9 [0.9–1.7] | — | n/a |
| medium | assembly | 0 / 112 | 15.8 [15.6–18.0] | 15.5 [15.4–16.2] | 15.4 [15.2–16.9] | — | n/a |
| medium | full | 112 / 0 | 1270.4 [1236.2–1450.5] | 640.7 [617.3–658.0] | 660.5 [619.2–858.5] | 8×2 → 8×2 | 2.9 → 7.1 |
| large | leaf | 1 / 335 | 27.7 [26.9–36.0] | 22.6 [21.5–34.8] | 19.2 [18.4–27.1] | 1×8 → 1×8 | n/a |
| large | early_part | 9 / 327 | 217.9 [202.7–248.2] | 184.3 [178.2–200.7] | 158.9 [152.2–168.6] | 4×4 → 5×3 | 1.7 → 1.7 |
| large | early_global | 264 / 72 | 4752.2 [4637.1–4956.7] | 1723.2 [1612.8–1836.7] | 1282.5 [1207.2–1378.6] | 8×2 → 8×2 | 1.5 → 4.4 |
| large | appearance | 0 / 336 | 2.6 [2.5–3.0] | 2.5 [2.4–2.7] | 2.3 [2.1–2.5] | — | n/a |
| large | assembly | 0 / 336 | 167.1 [163.1–176.3] | 168.4 [161.1–179.3] | 162.2 [153.3–172.5] | — | 1.0 → 1.0 |
| large | full | 336 / 0 | 3607.3 [3549.4–3946.1] | 1821.3 [1730.0–2053.7] | 1795.1 [1709.8–1914.9] | 8×2 → 8×2 | 3.0 → 7.1 |

Evaluated/reused counts are identical in A, B and M for every edit: no feature
is evaluated more or less often. The gains come from less work per native
request and from running independent parts concurrently. The full recompute
runs with native result reuse disabled, where `producer()` is not called, so B
and M are equal there within spread. Appearance edits do no geometric work in
any build. The assembly-only edit is unchanged within its spread; its cost is
the mate solve (see opportunities).

**Long-used cache.** The same edits with 8150 synthetic, oldest, one-byte
entries already in the private cache directory, which keeps it at its
8192-entry bound:

| Fixture | Edit | A (082D) | B (this work) | M (preview with census) |
|---|---|---:|---:|---:|
| medium | leaf | 35.7 [34.9–39.4] | 14.5 [14.1–15.6] | 10.9 [10.6–11.9] |
| medium | early_part | 291.6 [273.4–312.0] | 178.5 [170.3–196.7] | 154.5 [150.4–161.3] |
| medium | early_global | 2207.1 [2151.9–2333.1] | 645.2 [614.4–714.3] | 558.1 [519.9–657.6] |
| large | leaf | 48.0 [42.9–59.6] | 22.3 [22.0–30.7] | 21.2 [18.6–30.1] |
| large | early_part | 313.1 [298.1–374.2] | 191.1 [179.5–204.6] | 169.5 [157.2–183.8] |
| large | early_global | 6145.6 [6020.8–6248.4] | 1890.5 [1768.4–2180.6] | 1411.5 [1332.7–1546.9] |

The contribution of each change was observed during development with an
instrumented build, not with separate ABAB runs: the worker memo removed the
8.7 ms `worker.producer_local` phase per request; static extrusions plus
running-only slots took the medium early-global edit from about 1.4 s to
0.56 s with 5.6 busy cores (single runs, with a producer fast path then
present); the amortized trim took the prefilled medium early-global edit from
about 1.0 s to 0.6 s.

## Observed failure during an earlier timed round

One candidate run (large, the earlier round, under heavy machine load) stopped
during its full recomputes with `Resident OCCT worker exited`. Windows Error
Reporting recorded `ark-occt-worker.exe` from `out/bench/B` terminating through
`abort()` (`BEX64`, `ucrtbase.dll`+0xa527e, `0xc0000409`, fast-fail code 7). The
failed feature was published as an explicit failure and the benchmark stopped;
no geometry was accepted. The same abort signature is recorded on this machine
for a worker built from another tree on 2026-10-21, before these changes.

It was not reproduced afterwards: 24 large full recomputes with B and 24 with
A, then 48 with B and 48 with the final host driving the baseline A worker,
then the final round, two full test-suite runs and the reopen checks all
completed with no further worker crash event. In total about 100 large full
recomputes used candidate workers, with this one abort. The root cause is
unknown; no crash dump was available. The candidate keeps about 7 cores busy
instead of 3 during full recomputes, so a load- or timing-dependent worker
failure may appear more often. This is an open risk, not a characterization.

## Identical results

Every measured sample records an identity digest of the result: revision;
authoring JSON (`documentToJson`); for every published body in order its id,
SHA-256 of `brep_base64`, topology, report, native metadata (without the
producer identity fields) and display mesh buffers; every result's id, status
and error text; `evaluationDiagnostics` (without the RAM admission estimate);
the `doc_apply` reply without timing and scheduling counters; and every cache
key, generation and fingerprint. In the final round all 4,600 comparisons
(A vs B and A vs M, every sample, fixture and edit, including the long-used
cache runs) matched, as did the 2,300 comparisons of the earlier round, and
every full-recompute geometry digest matched across repeats and binaries.
With the baseline worker executable, the final B and M hosts produced saved
`.ark` bytes identical to A (small and medium). With the rebuilt worker they
differ only through the producer identity, as for any rebuild of the worker
executable (two builds of the unchanged source from different paths also
differed).

Counters that describe how work was scheduled change by design and are excluded
from the identity: `feature_workers`, `native_threads_per_worker`,
`parallel_features`, `peak_parallel_features`, `dependency_edges` (a static
extrusion has no scheduling edges), per-feature `ms` and the RAM admission
estimate. Before change 6, disk-cache hit counts varied by a few requests when
identical requests ran concurrently (local example: 151 vs 148 of 841); with
it, concurrent identical requests see the same hits as a serial order.

`tests/rebuild_scheduling_084a_tests.cpp` (`rebuild-scheduling-084a`, 8,523
checks, about 14–21 s) checks:

- a six-part document built and edited identically with one feature worker and
  with eight: every body's B-rep, topology, report, native metadata and mesh,
  result order and errors, evaluation diagnostics, saved authoring, cache keys,
  generations, fingerprints and revisions, after the initial build and six
  edits (global, part-local, datum chain, sketch, sketch patch, leaf);
- exactly the twelve static extrusions qualify; extrusions of a sketch on a
  face-supported datum and of a projected sketch stay on the owner;
- a batch whose static extrusions fail natively is rejected with the same error
  text in both modes and rolls back source and revision completely;
- five fresh parallel full recomputes with the native result cache disabled are
  byte-identical to the serial reference, with running jobs within the worker
  ceiling, and so are runs with a 1 MiB and a zero snapshot allowance;
- pool cancellation of static extrusions: every dispatched native request fails
  with `NATIVE_CANCELLED`, the source is unchanged and the retry succeeds;
- a document with six identical plate/pin/cut parts, saved with derived
  geometry and reopened into fresh caches: four reopenings with eight workers
  equal a one-worker reopening body by body (fails 3 of 3 times when the
  in-flight claim of change 6 is disabled);
- equal native requests keep the same cache key and producer identity and the
  second is an authenticated disk hit; resident-worker results stay
  `native_cache_producer_local`;
- with 8189 synthetic oldest entries, stores within the 8192-entry bound evict
  nothing; the first store over the bound trims exactly the 257 least recently
  used entries to 7936; recent real entries remain hits.

On Windows the reopen test requires a saved result to be restored on every
reopen and exercises eviction in the persistent cache. On Linux the worker
recomputes the bodies because its ELF dependencies do not yet have a verified
producer identity. The test checks the body count, serial and parallel results,
zero restores and an empty cache directory on that path.

The existing `evaluation_schedule-032d` cancellation fixture used a sketch on
`XY` as its owner-only named consumer. That extrusion is now pool-eligible, so
the test reported zero owner cancellations although all five requests were
cancelled on pool threads. Its sketch now lies on an `offset_plane` datum (a
supported datum keeps the owner barrier), restoring one owner and four pool
cancellations. No assertion was changed.

The complete native/script suite passed 209/209 (about 2 minutes, `-j 8`).

## Verified scope and limits

- Three synthetic fixture sizes, five edit types, a cold full recompute and
  reopening on one machine with the default resource policy. The operations
  covered are native box, cylinder, transform, saved-sketch extrusion, union,
  cut, linear and circular patterns and fillet. Other producer families keep
  their existing scheduling and were exercised only by the existing suites.
- The benchmark calls `doc_apply` on a headless `AgentSession` with iteration
  history and failure capture suppressed. Studio rendering, the UI thread, the
  iteration journal, document open and save timing (persistence) and display
  upload were not measured. Studio UI suites were not configured in this build
  (`ARK_TEST_STUDIO_LIVE` off). Studio and MCP use the same
  `Document::recompute`.
- M was a development preview only. The delivered 084A tree integrates both
  sets of changes and was built, tested and measured on its own; see
  [084A](iterations/084A.md).
- Completed but unpublished results are now bounded by the snapshot admission
  allowance (510 MiB here) instead of the worker count. The largest queue
  observed in the regression fixture was 25 results. Process RAM was not
  measured in the timing runs.
- The cache-trim change makes a full cache shrink in batches of 1/32 and
  notices other processes' writes at the next scan (at most 256 stores later).
- No cold-process, first-request or worker-start timing is claimed. Each run's
  first edits are warm-ups; native result caches start empty per process.
- Equal results under a different native thread allowance per job were checked
  only for the operations above. The design already assumed this for audited
  explicit-input jobs, and existing serial/parallel parity suites still pass.

Attempts that did not ship or were repeated:

- A pinned-file fast path in `producer()` measured 13.7 → 0.3–0.5 ms per request
  in an instrumented build; it was withdrawn in favour of the sibling's census.
- Bounding look-ahead at 2× and 4× the worker count (medium early-global edit,
  instrumented build, one run each) gave 932 and 669 ms against 560 ms without a
  slot cap; the byte allowance alone was kept.
- Three driver launches produced no timed sample: two rejected the fixture
  argument at once (`powershell -File` passed `small,medium,large` as one
  string), and one was stopped while still waiting for the shared lock so that
  the final admission-retry change would be the timed code.
- One baseline build attempt exited with 255 because the command pipeline
  closed CMake's output early; the unchanged rebuild succeeded.
- The first fixture as a single `doc_apply` was rejected (more than 128
  commands) and is now applied in batches.
- In the earlier round, large candidate run 2 failed (the abort above); its
  partial samples were not saved and a third pair was run. The final round had
  no failed run.

## Larger opportunities not implemented

| Opportunity | Measured share here | Risk and what it needs |
|---|---|---|
| Assembly solve for a chain of coupled mates | Large `assembly` edit: about 160–170 ms in `resolveAssembly`; the central-difference Jacobian re-evaluates every mate for each of 138 mover coordinates | A sparse evaluation that recomputes only mates touching the perturbed mover's subtree yields the same values (unaffected rows are exactly zero). Needs an exact subtree map and bitwise placement comparison against the monolithic path. |
| Other owner-only named families (loft, sweep, extrude/revolve surface, sheet metal, sketch hole cutters) | Not in these fixtures; the extrusion case shows the potential when such features dominate | Each producer's Document reads need the same closure audit and parity, veto and cancellation tests. |
| Binary result transport | About 6 ms per request of JSON work: worker serialize ~1.5, mesh pack ~1, write ~0.75; host read+parse ~2–2.5, cache dump ~1.2 | Changes the worker protocol and the disk/saved cache format; needs versioning, which belongs with the persistence owner. |
| File-based worker IPC | About 1 ms request write plus ~2 ms wake/read gap per request | Pipes or shared memory; must keep handle whitelisting, watchdog, cancellation and the bounded protocol. |
| Display tessellation of every intermediate body | Largest worker phase, ~5 ms per request (`mesh.tessellate`) | Lazy meshing changes stored native payloads and consumers that read meshes; needs a contract change, not a scheduling change. |
| Interactive cancellation of a full Studio recompute | Not measured | 051A background authoring covers editor/HUD/MCP `doc_apply`; other write paths would need the same private-candidate path. |

## Reproduction

```powershell
# Build (Release, llvm-mingw, OCCT on), then the harness and test targets
cmake --build out/perf -j 8
cmake --build out/perf --target ark-rebuild-084a-benchmark
ctest --test-dir out/perf -R '^(rebuild-scheduling-084a|evaluation_schedule-032d)$' --output-on-failure

# One run: fresh private cache, 2 warm-ups + 5 measured edits per type
ark-rebuild-084a-benchmark --fixture medium --repeats 5 --warmups 2 `
  --out run.json --cache-dir <private empty directory> [--prefill-cache 8150] [--reopen 8]
```

`out/bench/run-abab.ps1 -Variants A,B,M` interleaves the binaries in
`out/bench/<variant>` under the shared lock, `out/bench/summarize.ps1`
aggregates the samples, `out/bench/compare-identity.ps1` compares every
identity digest of two runs and `out/bench/reopen-check.ps1` counts varying
bodies across reopenings. Receipts are in `out/bench/runs-final2/` (final
round), `out/bench/runs-final/` (earlier round), `out/bench/crash-repro*/` and
`out/bench/reopen*/` (local, not committed).
