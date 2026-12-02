# Paired CAD read benchmark on 085A and 086D

D.01 and D.02 remain **Parcial**. This experiment runs the stock `ark-benchmark` executable from each revision with the same versioned suite, provider configuration, strategy and acceptance checks. Each attempt starts with a fresh document and a separate native disk cache. The existing native oracle saves the result, reopens the authoring into a fresh session and checks it again.

## Two synthetic briefs

- **R01** places a 5 × 4 × 3 mm tile in 32 rows of 32 occurrences. The first query requests the assembly inventory with a 256-byte estimate. The model must recover the node owning occurrence 1,024 and move that row up 2 mm. The oracle checks the final and preceding row heights, the node identity, a valid 60 mm³ solid and its editable width expression.
- **R02** starts with two placements of the same tile, overlapping by 24 mm³. The first exact collision query projects a valid status and the obsolete field `overlap_volume_mm3`. The model must recover the actual volume, record it as a parameter and leave a 2 mm gap. The oracle checks the parameter, exact clearance, solid and width expression.

The host records three outcomes. The stock benchmark checks completion, the geometry shown in its acceptance criteria, editable authoring and persistence. The placement verifier opens the hashed file through the same revision's native MCP and checks every occurrence's node, copy, feature, visibility and all 16 matrix elements. Each brief uses integer translations, so these checks compare exact values. Task acceptance requires both verifiers to pass. The read scorer looks for the prescribed probe followed by the expected typed value at the same revision, before the first successful write. It recognizes the requested path, its one-element slice, a retained selection on the matching handle, or the full typed inspection. The provider can see the stock benchmark's acceptance values. Reference commands and the full placement oracle stay on the host.

## Repeat the comparison

Use two native Windows build directories containing `ark-benchmark.exe`, `ark-mcp.exe`, `ark-occt-worker.exe`, their DLLs and `app-version.json`. Both release identities and executable fingerprints are checked. The runner compares the case and prompt fingerprints for each pair. The first arm alternates across cases and repetitions.

The runner sets `ARK_MEMORY_DIRECTORY` to a fresh directory for each preflight and each trial. The native placement verifier also gets a fresh memory directory every time it opens a saved document. These directories isolate both project and shared ARK memory. The runner restores the caller's environment on exit, including a failed preflight.

```powershell
$arms = @{
    BaselineExecutable = '.\out\085A\ark-benchmark.exe'
    CandidateExecutable = '.\out\086D\ark-benchmark.exe'
}
.\benchmarks\compare_agent_outcomes.ps1 @arms -OutDirectory out/read-offline -Repetitions 1
.\benchmarks\compare_agent_outcomes.ps1 @arms -OutDirectory out/read-live -Configuration benchmarks/ollama-read-recovery.json -Live
.\benchmarks\summarize_agent_outcomes.ps1 -Directory out/read-live
```

The live preset selects an existing local Ollama model named `ark-bench-052d-qwen4b-64k:latest`. A different provider or model can be supplied through `-Configuration`. For the 30-case suite pass `-Suite benchmarks/agent_briefs_v1.json`. Run each required strategy through `-Strategy Single`, `Focused` or `Parallel` with a separate output directory. Three repetitions are the default. The preset uses the existing 90-second HTTP timeout and 120-second benchmark host window.

The output directory must be new. It holds a trial journal written before each launch, the raw receipts, both preflights, saved placement checks and a summary that can be reconstructed after an interruption. Pass `-VerifySavedPlacements` to the summary command to repeat the native inspection while the saved files are available. Each placement check records the hash of its own trial receipt and saved document. Every started trial stays in the denominator. A missing receipt is marked explicitly. Reported token totals cover only responses providing usage. A trial with zero usage reports has an unknown total. Wall times include the stock native checks and persistence after the model call. Baseline setup and the separate placement verification have their own scope. Raw receipts contain local artifact paths.

## Local verification

The native reference preflights passed for R01 and R02 on both versions. In a separate Single-mode offline run all four reference edits passed their live-session, reopened-document and full-placement checks. The existing 30-case corpus also passed 30/30 on each arm for one offline repetition. Native MCP controls on both binaries delivered about 130.2 KB of source JSON for the R01 inventory and recovered node 32 and 24 mm³ before a write. The scoring regression covers a write placed between the probe and recovery, a lateral shift in each fixture, a missing receipt and absent usage. CTest runs the two offline designs as `agent-read-recovery-outcomes` and the Windows native controls as `agent-read-comparison-controls`.

The Windows `agent-read-comparison-memory` regression launches two preflights and four trial processes against a caller-owned sentinel and checks environment restoration on success and on a rejected preflight. The native controls also write the same shared-scope key independently in both fixtures, each starting at memory revision zero.

The live experiment used 085A `5e09d527` and 086D `ae690088`, LLVM-MinGW Release builds with the patched OCCT SDK. The 31 OCCT DLLs in the two executable directories matched by name and SHA-256. The machine was a Windows 11 system with an i7-10700KF and an RTX 4070 Ti. Ollama 0.40.19 served the same Q4_K_M model, 65,536-token context, temperature 0 and effort `none`. Initial provider-cache state and background system load were uncontrolled.

The original live series used one experiment-local `LOCALAPPDATA` profile for both arms and predates per-trial `ARK_MEMORY_DIRECTORY` isolation. The 12 original receipts contain 434 executor calls and 561 named entries inside batch requests, including nested or rejected requests. They contain zero direct or nested project-memory tools and zero automatic `memory_capture` annotations. Both stock benchmarks suppress iteration history and omit the memory tools from the provider's catalog. The effective memory directories of the original runs are unknown.

| Three live repetitions per brief | 085A | 086D |
|---|---:|---:|
| Started / recorded attempts | 6 / 6 | 6 / 6 |
| Stock harness accepted | 0 | 2 |
| Accepted after checking every saved placement | 0 | 1 |
| Prescribed initial probe observed | 5 | 6 |
| Typed target value recovered before writing | 3 | 1 |
| Accepted task with that recovery | 0 | 0 |
| Reported tokens, including failures | 5,168,480 | 6,120,877 |
| Attempts with usage for every provider request | 2 | 3 |

Trial 5 on 086D set the requested row height to 2 mm. It also changed Y from 310 to 312 mm for all 32 copies of that row. This passed the stock Z and neighbour checks. Finding the displacement prompted the independent placement check, which was then run on all twelve original files. The briefs, prompts and recorded model attempts stayed fixed. The accepted 086D task was the collision case in trial 3, with the correct 24 mm³ and 2 mm gap. That attempt repeatedly placed the continuation inside another batch, and its tool receipts contain no typed recovery before the successful write.

The first 085A request hit its HTTP timeout with unknown token usage. Six other attempts reached the host deadline. The [per-attempt evidence](verification-agent-read-comparison.json) records timing, failures, usage coverage, acceptance, artifact hashes and model identity. These observations cover two synthetic briefs on one local model in Single mode. Live coverage of the 30-case corpus, team comparisons, blind human review and any pricing or broad performance conclusion remain open.
