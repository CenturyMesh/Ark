# ARK roadmap A–G

094D (**A.03/D.02 — Parcial**): a `p` or `native` key that a feature operation never reads, or a command field that the command never reads, is refused when authored, naming the keys it reads and how to place a body, instead of being ignored under a success receipt. Saved documents and programs that hold one still open and evaluate. [Iteration and verification](iterations/094D.md)

093D (**C.04/D.02/D.03/D.04/D.05 — Parcial**): agents see a readable four-view sheet, sections, named part colours and a recorded motion as one image with its cables following; an in-app run that changed the shape is checked once for unseen geometry, loose and overlapping parts before its reply ends; `image_asset` shows the picture it made; part specialists can look at their part; five finished examples and a short guide to form come with the program. Contains 092A, which was not published on its own. No measurement of design quality yet. [Iteration and verification](iterations/093D.md)

Source follow-up to 093D (**A.04 — Parcial**): a binary save writes recorded
motions before saved geometry, so a large assembly no longer loses them when the
optional section is full. See [save order](DERIVED_BAKES_049A.md#where-frames-come-from).

092A (**A.02/A.03/A.04/B.03/D.02 — Parcial**): `shell` and `offset` work on bodies whose edges are all rounded, a `shell` without openings returns the hollow wall instead of its core, four published examples open again, a rejected fillet no longer ends the worker, undo reuses evaluated bodies, and errors, feature names and the command search guide agents to what exists. [Iteration and verification](iterations/092A.md)

091D (**D.02/D.04/F.03 — Parcial**, issue #72): the assistant composer takes pasted and dropped images for discussion (bounded like snapshots in the context cycle), several selected objects as structured references, a voice prompt (local Windows recognizer, or connector transcription only with consent for the host) and a first-run choice of OpenAI, Claude or API key. Offline local evidence only; first published binary that also contains 090B. [Contract and evidence](ASSISTANT_CHAT_INPUT.md) and [iteration](iterations/091D.md)

090B (**A.04/B.03/D.02 — Parcial**) adds mesh sculpting and deformation (brushes with symmetry, subdivision, twist/taper/bend/stretch, mirror, relax, noise, solidify) and new solid, surface and curve operations, as operations of existing features in document format 62. Studio gains an interactive sculpt mode on the same engine, and sculpt edits take meshes of up to 262144 triangles. It also brings the agent context cycle: a warm cache for three prompts, two compactions, then an internal clear. The MCP and provider tool catalogues are 18–31 % smaller, and the context graph no longer re-hashes large scans. Studio and the session gain memory control and use the CPU and GPU better. [Mesh sculpting](MESH_SCULPT_090B.md) and [iteration and verification](iterations/090B.md)

089E (**B.01/D.02/E.01/E.02 — Parcial**) opens measured scans natively: the versioned `ark-scan-mesh` package becomes an immutable, coloured `scan_mesh` reference, and Studio offers *Polish model with ARK* or *Open as scanned* when a raw scan opens. [Contract](SCAN_REFERENCE_089E.md) and [verification](iterations/089E.md)

088A (**A.02/A.04/B.01/B.02/B.03/B.04 — Parcial**) improves joint dragging, cable playback, native mesh transfer, dependent rebuilds, large-assembly picking and zoom detail. [Iteration and verification](iterations/088A.md)

087A (**A.02/A.04/B.01/B.02 — Parcial**) manages document texture lifetimes, prepares display meshes and rebuild inputs on the C++ thread pool, and batches repeated geometry in the viewport. [Scope and measurements](iterations/087A.md)

086D (**A.04/D.02 — Parcial**) retains large inspection results for bounded
reads at the observed revision. Studio distinguishes outlines from rejected
queries and shows the reason for a rejection. [Verification](iterations/086D.md)

085A (**A.04/D.02 — Parcial**) increases the default projection step, adds
role-specific cache routing for ChatGPT plan requests and preserves usable
results from partially successful batch projections. [085A evidence](iterations/085A.md)

084A (**A.02/A.04 — Verificado no escopo local**) opens documents and rebuilds
after edits with less fixed work per native request and more parallel feature
evaluation, with identical geometry, journal checks and rejections. Measured
against 083D on public and synthetic fixtures on one machine only; no user
drawing was measured. [Document opening and rebuild performance](iterations/084A.md)

083D (**A.03/A.04/D.02 — Verificado no escopo local**) states shared onboarding
sections once, keeps agent requests an exact extension between projection
epochs and rolls old tool excerpts into a host-built task ledger on every
connector route. No provider was called; no cost or quality claim is made.
[Smaller agent harness and bounded request context](iterations/083D.md)

082D (**B.01/D.02 — Verificado no escopo local**) lets users attach the current
Studio view to a question or steer an active CAD turn with several views.
[Viewport snapshots in chat](iterations/082D.md)

081D (**A.03/D.02 — Verificado no escopo local**) keeps recent tool results
available during visual edits and shows the outcome of edits and batched reads
in the Single Assistant chat. [Context regression and verification](iterations/081D.md)

080D (**B.01/D.02 — Verificado no escopo local**) lets Inspire design and Image
to CAD use several selected or dropped references in one brief. The Studio
composer previews and removes individual references. [Verification](iterations/080D.md)

079C (**B.04/C.04 — Verificado no escopo local**) updates occurrence-bound
cable sweeps during manual joint dragging. Escape restores the initial pose.
Releasing the drag refreshes current bakes that drive the same joint.
[Manual drag and playback verification](iterations/079C.md)

078B (**A.02/A.03/A.04/B.01/B.02/B.03/D.02/D.05/F.05 — Verificado no escopo local**): visual geometry
nodes, shared native-worker/RAM admission, bounded display-memory staging and
actionable graph/Obsidian context. Native/script 210/210 and focused Studio 6/6
passed, including real reviewed candidate Apply/Cancel and shared-camera
Before/After comparison. See [078B implementation and verification](iterations/078B.md).
The local unsigned installer passed isolated distribution smoke and packaged
Studio acceptance. Cold-cache opening remains a separate performance limitation.

077A (**A.02/A.03/A.04/B.02/F.05 — Verificado no escopo local**): document opening, exact area
integration, scheduling-independent native reuse and bounded compact memory
retention. Native/script 208/208 and final focused 11/11 passed, with private
Studio opening verified. Cold-cache replay remains slower than warm opening;
see [077A verification and limits](iterations/077A.md). The local unsigned
installer passed isolated distribution smoke; no remote publication is claimed.

076A (**A.02/A.03/B.02/D.02/F.05 — Verificado no escopo local**): parametric programs
reject deep or non-finite expressions and unbound names, bind only their exact
compiled output, gain typed parameters, `.arkprog` exchange and a Studio HUD view.
The assistant feedback gate covers only the current run and ends without a false
interruption. Chat dock widths hold at 96-192 dpi in self-tests, Review blockers
shows with collapsed cards, curved edges and agent snapshots are smoother, and ARK
Setup tolerates signing, locks uninstall and refuses unsafe folders. No live
provider or trusted signing certificate was exercised; the new ARK Setup CI job passed on a hosted runner. See [076A evidence and limits](iterations/076A.md).

Source follow-up (**A.03/D.02 — Em curso**): shared guidance for developing
concepts to the requested result and preserving design intent after rejected
operations. Historical quality regression and matched live comparisons remain
unresolved; see [design quality investigation](DESIGN_QUALITY_INVESTIGATION.md).

075D (**A.03/D.02/F.03 — Verificado no escopo local**): current structured agent
guides, qualified legacy defaults, refreshed static guides in existing chats
across HTTP/Claude Code/ACP, and valid Single-agent preload JSON. Eleven focused
suites and isolated074B-to-075D upgrade/rollback passed. The preexisting Team
review-button UI failure is recorded separately in [075D evidence](iterations/075D.md).

074B (**A.02/A.03/A.04/B.01/B.02/B.03/B.04/D.02/F.03 — Verificado no escopo local**):
incremental feature families, independent mate groups, typed transactions,
coalesced previews, validated body reuse and batched Booleans; exact intersecting
regions, broader rational surfaces/lofts, thin offsets, contour fillets and
explicit reference/body selection with human controls. Native/script206/206 and
affected Studio29/29 and isolated073B-to-074B upgrade/rollback passed; see
[074B evidence, measurements and supported domains](iterations/074B.md).

073B (**A.04/B.01/B.02/B.03/B.04/D.02/F.03 — Verificado no escopo local**): granular
mate/sketch invalidation and an exact extrusion workflow with region selection,
start offset, thin walls and explicit union targets. Matched pose/sketch edits
evaluate 1 instead of 13 features and take about 11 ms instead of 123–124 ms.
All 200 native/script suites, ten affected Studio flows and the isolated
072A-to-073B upgrade/rollback checks passed. See [073B evidence and limits](iterations/073B.md).

072A (**A.02/A.03/A.04/B.01/B.02/D.02/F.03 — Verificado no escopo local**): removes fixed per-edit,
logical-document and history-growth quotas while retaining revisions, atomic
publication, complete authored history and exact validation. Prepared-candidate
retention uses an adaptive soft target; external reads account for actual-memory
headroom and expansion before allocation. Conditional physical container v3
supports larger source/history without changing the semantic model format. All 198 native/script contracts, four affected Studio suites and isolated
071D-to-072A installer upgrade/rollback checks passed; see
[growing-edit contracts](GROWABLE_EDITING_072A.md).

071D (**A.02/A.04/B.01/D.02/F.03 — Verificado no escopo local**): actionable Claude Code terminal
diagnostics, official CLI reconnection controls and fresh-inspection guards after
context compaction. RAM and worker ceilings adapt to hardware, available memory
and independent work. See [071D evidence](iterations/071D.md),
[Claude recovery](CLAUDE_RECOVERY_071D.md) and [resource policy](RESOURCE_POLICY_071D.md).

070A (**A.02/A.04/B.01/B.02/D.02/F.05 — Verificado no escopo local**): dirty dependency scheduling,
AVX2 packed-position transforms, authenticated parsed-result RAM reuse, adaptive
idle display residency and closed-Studio MCP lifecycle handling. Geometry,
revision and active-process protections remain authoritative. See
[compute contracts](COMPUTE_PERFORMANCE_070A.md) and [evidence](iterations/070A.md).

069D (**A.02/A.03/A.04/B.02/D.02/D.05 — Verificado no escopo local**): pass-local exact projection
reuse, explicit surface dependencies, reversible read/context sharing, staged
persistent-memory recall and verified Obsidian memory/code canvas. Targeted
development builds retain their configured compiler cache and select relevant
test executables. See [contracts](PERFORMANCE_MEMORY_069D.md) and
[verification](iterations/069D.md); provider cost and task-quality gains remain
unmeasured.

068B (**A.02/B.01/B.03/D.02 — Verificado no escopo local**): exact surface boundary
matching, loft correspondence, native curvature/seam analysis, grouped poles,
multi-face trim, trim-preserving extension/sewing diagnosis, curve networks and
checked offset/thickness workflows. Native 187/187 and affected Studio 14/14 passed;
32 boundary-orientation cases and a 32-check composed native/STEP workflow passed.
Broader milestones remain **Parcial**; see [068B evidence and limits](iterations/068B.md).

067G (**B.02/B.03/B.04/B.05/D.02/D.05/F.03/G.02/G.03 — Verificado no escopo local**):
persistent program variants and measured grid exploration, retained-revision
comparison, reviewed repair of rejected edits, multipage vector PDF with declared
geometric tolerances and a visual parametric component library. Native CTest
182/182 and ten affected Studio suites passed. Broader milestones remain
**Parcial**; see [067G evidence and limits](iterations/067G.md).

066D (**B.02/D.02/G.01 — Verificado no escopo local**): parametric programs write
a design as bounded code that compiles to namespaced native features, with atomic
re-runs. Agents load the `programs` skill, and Studio offers an optional Parametric
designer role. Native CTest 180/180; Studio UI 80/83, with the failures recorded
in 065F. Team evidence is scripted and offline. See
[066D evidence and limits](iterations/066D.md). Broader milestones remain **Parcial**.

065F (**B.01/D.02/F.05 — Verificado no escopo local**): ARK Setup replaces Inno with
the MeshSphere art and installs through ARK's own update layout. One feature-tree
palette, one line-icon family for all 196 commands and a regrouped ribbon cover
Studio. The assistant is a right dock that shows readable reasoning per reply
and per team role. Native CTest 179/179; Studio UI 78/82, with the failures
that also occur on `main`. See [065F evidence and limits](iterations/065F.md).
Broader milestones remain **Parcial**.

064A (**A.02/A.04/B.01/B.04 — Verificado no escopo local**): immutable drag paths
reuse validated continuation checkpoints, key-light shadows use GPU depth maps,
and local horizon occlusion replaces noisy screen-space shadow rays. Sixteen
focused suites passed. Before merge, clean Windows trees passed native CTest
179/179 and portable core 121/121. Team catalogs now stay within the 128-function
provider limit. See [064A evidence and limits](iterations/064A.md).
Broader milestones remain **Parcial**.

063A (**A.02/A.04/B.01/B.04 — Verificado no escopo local**): retained rigid-movement geometry,
interactive raster during ray-traced component dragging, improved shadow depth
and plane context sections. See [063A scope and evidence](iterations/063A.md).
Broader milestones remain **Parcial**.

062B (**A.02/A.04/B.01/B.04/C.03/D.02/E.01 — Verificado no escopo local**): exact smart
measurement with D/Ctrl, non-destructive plane/screen-line section views,
multi-occurrence Spotlight and retained additive build plates shared with agents.
Broader milestones remain **Parcial**; see [062B scope and evidence](iterations/062B.md).

061C follow-up (**A.02/A.04/D.02 — Verificado no escopo local**): Single retains
its task after manual edits, requires fresh inspection and rejects stale writes;
native window commands remain available during slow operations. Eight focused
local suites passed. A separate existing full-assistant tool-count abort remains
open. Broader milestones remain **Parcial**; see [evidence and limits](iterations/061C.md#manual-edits-and-native-window-commands-2026-10-26).

061C (**A.02/B.04/C.04/D.02/E.01 ? Verificado no escopo local**): shared mate engineering for gears, chains, belts and shafts; RPM/Nm/power, reference dimensions, double-helical load sharing, torsion and bounded single/compound optimization with parameter-bound preview/apply. Broader B.04/C.04 remain **Parcial**. See [061C evidence](iterations/061C.md) and [transmission contracts](TRANSMISSIONS_061C.md).

060C (**A.02/A.04/C.03/C.04/D.02/E.01 ? Verificado no escopo local**): native additive/CNC manufacturing DAG, revision-bound agent authoring, shared context/Obsidian export, three-axis stock/tool/fixture/carriage screening, external Bambu CLI and declared-rate estimates. Broader manufacturing remains **Parcial**; see [060C](iterations/060C.md) and [contracts](MANUFACTURING_060C.md).

059C is **Verificado no escopo** locally for **A.02/A.04/B.01/B.03/B.04/C.04/D.02**:
editable rubber bodies, indexed patterns, derived CPU/GPU dynamics, exact face
cycling, background GPU snapshots and exact surface mirror/trim/ruled/fill with
guides and pole/glue controls. Native contracts, persistence and integrated UI
tests passed. Broader B.03/C.04 remain **Parcial**; see [059C evidence and measured
limits](iterations/059C.md).

058A is **Verificado no escopo** locally for **A.02/A.04/D.02**: conversation
reflow after messages arrive while Studio is minimized, and clear navigation in
expanded chat. Twelve selected checks passed, including the previously failing
minimize/update/restore lifecycle; captures were inspected. See
[058A](iterations/058A.md). Broader milestones remain **Parcial**.

057B is **Verificado no escopo** locally for **A.02/A.04/B.01/D.02**: native
conversation layout, orientation cube and grouped viewport display controls.
Fourteen final checks and inspected synthetic-fixture captures are recorded in
[057B](iterations/057B.md). Broader milestones remain **Parcial**.

056C is **Verificado no escopo** locally for **A.02/A.04/A.05/B.01/B.04/C.04/D.02/E.01**:
integrated derived GPU rigid-body dynamics, viewport quality and
mesh reuse, lossless derived storage/compaction, parameterized agent commands
and supplier-evidence/BOM recovery. See [056C evidence](iterations/056C.md).
Broader milestones remain **Parcial**; this does not qualify structural FEA,
manufacture, arbitrary project sizes or every supplier integration.

055D is **Verificado no escopo** locally for **A.02/B.04/C.04/D.02**: host-observed limited
task BOM review permits qualified Single/Team completion without requiring
unrelated legacy part identities. Global review, current revisions, inspection,
and detailed metadata requirements remain enforced. Native rounded cable sweeps
also handle shallow corners with explicit tighter tolerances and measured surface
error. See [055D evidence](iterations/055D.md).
Broader milestones remain **Parcial**.

The additional 055D **A.02 / D.02** BOM recovery work is **Verificado no escopo** locally (13 selected suites): incremental
metadata patches, concrete completion diagnostics, explicit input/review-pending
states, and retained task scope on Resume. Detailed/global completion requirements
remain enforced; see [BOM recovery](BOM.md) and [055D evidence](iterations/055D.md).

The 055D local **A.02 / D.02** UI follow-up is **Verificado no escopo** for a
readable, selectable agent conversation, pinned goal and explicit execution
states. Ten selected native suites and conversation captures passed local
verification; see [055D evidence](iterations/055D.md) and the
[conversation contract](ASSISTANT_CONVERSATION.md). Broader agent milestones
remain **Parcial**.

The same development iteration adds scoped **A.02 / B.04 / D.02 / E.01** media
authoring: local PNG/GIF/MP4 composition, a credential-explicit Images API entry,
and session-local GIF/LED display binding to baked motion. Local composition and
playback tests are **Verificado no escopo**; live provider access depends on the
configured API key, and persistent/hardware synchronization is not claimed.
See [media authoring](MEDIA_AUTHORING.md) and [055D evidence](iterations/055D.md).

054B is **Verificado no escopo** locally for **A.02/B.04/B.05/C.04/D.02**: editable electrical
schematics, sheet BOM/DXF, part and assembly families with Eye visibility filters,
and native cable display at baked poses. See the [054B contract](DISCIPLINES_SCHEMATICS_054B.md)
and [verification](iterations/054B.md). Broader milestones remain **Parcial**.

053B is **Verificado no escopo** locally for **A.02/A.03/B.01/B.04/E.01**: portable parametric
parts/assemblies, explicit revision replacement and a native local graph.
See the [component contract](PARAMETRIC_COMPONENTS_053B.md) and
[053B verification](iterations/053B.md). Broader milestones remain **Parcial**.

052D is **Verificado no escopo** locally for **A.03/B.04/D.01/D.02/D.03** through
[isolated part delegation](PART_AGENTS_052D.md): private Focused designer
workspaces, lead-owned checked integration and matched delegation measurements.
The broader milestones remain **Parcial**. The small live edit showed overhead,
not savings; larger tasks and general parallel merges remain unproven;
see [052D evidence](iterations/052D.md).

ARK aims to make an intention into an editable, inspectable design through a
workspace shared by people and agents. The next features must improve dependable
CAD authoring before claims of general industrial qualification.

The public iteration and numeric runtime are defined in
[release.json](../release.json). An iteration such as `016F` identifies the globally
increasing sequence and its principal phase. The letter is a roadmap phase, not a
month; it does not declare the phase complete. The `.ark` format evolves separately.

051A is **Verificado no escopo** locally for **A.02/A.03/A.04/B.02/B.03/B.04/D.01/D.02**:
explicit archived history compaction, part-scoped sketches, background edit
preparation, native geometry regression verification and measured agent task
outcomes. Acceptance and evidence are tracked in [051A](iterations/051A.md).
The broader milestones remain **Parcial**. Local core/native/UI verification
does not establish hosted CI, distribution, live-model savings or manufacturing
qualification.

050B addresses **B.04/C.04/B.02/A.02**, **Parcial**, with native driven drag
chains, carriage playback and a 256-sketch document limit. Integration
verification and limits are recorded in [050B](iterations/050B.md).

Sketch capacity follow-up for **B.02/A.02**, **Verificado no escopo** (local
development build): mutation and loading accept 256 sketches per document,
shared across all parts and assemblies. Local llvm-mingw core `agent` and
`kernel` tests pass, including 64/65/256 boundaries, replacement at capacity,
256-sketch save/reopen, atomic overflow rejection in preview/apply and rejection
of serialized input with 257 sketches. Each command batch still accepts at most
128 operations. This does not change the document format or establish a
distributed runtime; the broader milestones remain **Parcial**.

049A addresses **A.02/C.04**, **Parcial**. Baked motion frames become derived
data: authoring and the iteration journal keep the graph and a receipt with
frame digests, and frames come from a bounded cache, the optional derived
section or a verified deterministic re-bake. `history_migrate_derived` rewrites
an existing journal only on explicit confirmation, after writing a verified
backup beside the document. The scopes are **Verificado no escopo local**,
without GitHub Actions; see [049A](iterations/049A.md).

048B addresses **B.01/B.02/B.04/B.05/D.02/D.04**, **Parcial**. A Studio
parametric HUD exposes ranged named parameters that the human or an agent
changes and ARK rebuilds atomically, with a sampled `hud_flex_check`. Exploded
views are display-only, revision-neutral translation steps that baked motions can
drive, and Visualize renders exploded assembly images with balloons and a BOM
table. The scopes are **Verificado no escopo local**, without GitHub Actions;
see [048B](iterations/048B.md).

047D addresses **D.02/D.04**, **Parcial**. The Claude Code and Grok Build CLI
channels drain stdout on a dedicated thread, so a CLI that streams while a tool
runs no longer deadlocks the stdio pipes until the timeout. The Claude Code
route sends user images as stream-json image blocks. A committed
`feature.remove` supersedes rejected team reads of that feature as
`subject_removed`. The scopes are **Verificado no escopo local**, without
GitHub Actions; see [047D](iterations/047D.md).

046B addresses **A.04/B.02/B.03/C.04/D.04**, **Parcial**. Sketches with
several closed loops extrude, revolve and sweep as faces with holes in one
feature, with an optional region selection at format 48. `motion_info` checks
exact clearance over a fresh bake and certifies frame intervals with a
conservative displacement bound. Allow-listed exact reads in Studio run on a
private session copy off the UI thread, labelled with the revision they observed.
The scopes are **Verificado no escopo local**; see [046B](iterations/046B.md).
No dynamics, manufacturing, speed-up or design-quality claim is made.

045A addresses **A.02/D.02**, **Parcial**. An over-capacity saved-geometry
cache no longer fails the save: entries are omitted and recompute on open, and
the save receipt reports them. Commit receipts expose iteration-journal capacity
and `assembly.drive` round trips with the read-only alternative, and Studio's
live MCP bridge records committed and failed client calls for feedback. The
journal still rejects edits at 512 nodes or 4 MiB; see [045A](iterations/045A.md).

044B addresses **B.01/B.03/B.04/C.04/D.02/D.04**, **Parcial**, through Skeleton
Motion vector graphs baked through the joint solver and played in a Baked Motions
panel, `curve_pattern` along chained edges, whole wires and splines with pitch,
closed loops and surface orientation up to 2048 copies, procedural appearance
patterns, animated GIF/MP4 stamps, textured software snapshots, and a Claude Code
connector that runs the user's own CLI with host-owned ARK tools. The scopes are
**Verificado no escopo local**; see [044B](iterations/044B.md). No dynamics,
design-quality or cost claim is made.

043A addresses **A.04**, **Parcial**, through size-relative display
tessellation, owner-dispatched parallel feature scheduling, EcoQoS opt-out,
a least-recently-used 2 GiB native cache and one-request boolean sequences.
On one private 74-feature freeform document, cold opening fell from 105 s to
19 s and a full rebuild from 133 s to 48 s with identical per-feature bounds;
see [043A](iterations/043A.md). Three-size p95 qualification remains open.

042D addresses **A.04/D.01/D.02/D.04/E.01**, **Parcial**, through later
history projection, ratings inside team reports, `query_batch` dataflow, a
fingerprinted revision digest, attributed provider-round traces and longer live
MCP result waits. The contracts are **Verificado no escopo local** by offline
tests; see [042D](iterations/042D.md). No real-model A/B, cost reduction or
design-quality change is claimed.

041D addresses **A.03/A.04/D.02/D.04/D.05**, **Parcial**, through actionable
read recovery, strictly attributed semantic-reference supersession and external
read-only team diagnostics. Native recovery followed by a valid atomic edit and
the diagnostic contracts are **Verificado no escopo local**; see
[041D](iterations/041D.md). General autonomous task progress and matched cost
improvements require separate evidence.

040D addresses **A.03/A.05/B.01/B.02/D.02/D.05/F.05**, **Parcial**, through
valid memory-call identities and exact legacy request recovery, bounded unrated
feedback evidence, explicit preview recovery and tested editor picking.
Focused local checks and one synthetic real-provider admission are
**Verificado no escopo**; see [040D](iterations/040D.md). General autonomous design
quality and matched token savings remain separate gates.

039D addresses **A.03/A.04/A.05/D.02/D.05/F.02/F.03/F.05**, **Parcial**, through
persistent episodic/hybrid memory, derived knowledge views, packed UI resources
and a branded Windows installer. See [039D](iterations/039D.md) for the current
evidence: native memory/resource contracts are **Verificado no escopo local**;
distribution and general retrieval/design quality have separate gates.
No matched end-to-end token-savings claim is made.

038B addresses **A.03/A.04/A.05/B.01/B.02/B.03/D.02/D.04** through corrected native
loft/shell construction, per-query recovery and verified Obsidian exports.
Recovery is **Verificado no escopo local**: 135 native, 90 portable and six Studio
registrations pass; the relocated test package and launcher also pass. Autonomous design delivery and
matched token savings remain **Parcial**. See [038B](iterations/038B.md).

037D addresses **A.03/A.04/D.02/D.04** through retained authoring contracts,
basic writer onboarding, initial lead geometry before Parallel writers and
coherent atomic construction batches. Host contracts are **Verificado no escopo
local** in [037D](iterations/037D.md): 135 native, 90 portable and five Studio
registrations passed. The one real-provider pilot failed its concept checkpoint;
final scheduling/batch changes have local regression evidence, with no second
paid trial. Real-model delivery and matched token savings remain **Parcial**.

036A addresses **A.01/A.02/A.03/A.04/B.01/B.04/D.02/D.04** through
context-stamp correctness, preserved datum identity, navigation and team
coordination. Local integration is **Verificado no escopo** in the
[036A scope](iterations/036A.md), with 135 native, 90 portable and five Studio
registrations passing. Hosted CI and real-model behavior remain separate gates.
The broader milestones remain **Parcial**; a local coordinator regression is
distinct from real-model design delivery and measured token savings.

035B addresses **B.01/B.02/B.03/B.04/C.03/D.02/D.04/E.01**, with
**A.01/A.02/A.03/A.04** custody, through
[editable 3D/ribbon cables](ELECTRONICS_035B.md),
[Plastics workflows](PLASTICS_035B.md) and
[approved component sources](APPROVED_VENDORS_035B.md).
Local verification is **Verificado no escopo** in the focused
[035B receipt](iterations/035B.md). Broader milestones remain **Parcial**; documented commercial APIs,
CAD validity and readable menus do not establish account integration, supplier
qualification or physical manufacturing acceptance.

034D addresses **A.01/A.03/A.04/D.02/D.04** with
[shared project context and local code graphs](CONTEXT_GRAPHS_034D.md).
The local implementation is **Verificado no escopo** through the focused checks
recorded in [034D](iterations/034D.md). A.02/B.04/E.01 preserve the existing document,
revision, assembly and publication contracts. Broader milestones remain
**Parcial**; response-byte measurements do not establish live model token,
cost or design-quality savings.

032D addresses **A.01/A.02/A.03/A.04/B.04/D.02/D.04/E.01** through
[compact agent contracts](AGENT_CONTRACTS_032D.md), [bounded preview custody](PREVIEWS_032D.md),
[lossless shared geometry storage](GEOMETRY_STORAGE_032D.md),
[portable native result identity](PERSISTENCE_032D.md),
[patterned joint followers](ASSEMBLY_MOTION_032D.md) and
[authored software snapshot appearance](SNAPSHOTS_032D.md).
Its local scope is **Verificado no escopo** with 130/130 native and 85/85 portable
checks, followed by targeted native/portable checks for bounded scheduling.
[032D evidence](iterations/032D.md) distinguishes those runs and records failed attempts and limitations;
universal five-second cold opening, three-size p95 performance and measured
provider savings remain **Parcial** or unproven within the broader milestones.
Subsequent hosted checks passed Windows native 131/131 and portable 86/86, plus
Linux native 125/125 and portable 80/80, including the relocated Linux package.

031B develops **A.01/A.03/A.04/B.02/B.03/B.04/D.02/D.04/E.01** through retained
solid recipes, advanced surface/sweep controls, triangle diagnostics/editing,
rigid mate condensation and sampled occurrence-bound cable inspection. Its
[performance work](PERFORMANCE_031B.md) adds explicit dependency reuse, measured
native phases, a bounded local result cache and optional native B-rep persistence
alongside editable history; first-open validation and full rebuild remain
separate workloads requiring their own timing evidence.
The [candidate refresh contract](CANDIDATE_REFRESH_031B.md) addresses independent
parallel proposals through retained recipes and explicit current-revision
refresh. Genuine dependency conflicts, role ownership and atomic commits remain
enforced; provider token savings have not been measured.
The bounded local implementation is **Verificado no escopo** with 123/123 native
and 80/80 portable checks; broader milestone statuses remain **Parcial** outside
their recorded scope. See [031B](iterations/031B.md) and its linked contracts.

This matrix keeps the 35 stable milestone IDs from the
[12 October 2026 audit](history/ROADMAP-2026-10-12.md). The public archive retains
technical evidence and failed benchmark attempts. The English matrix summarizes
the technical acceptance boundaries with current public distribution guidance
reflected in A.05/F.02/F.03/F.05.

## Read status and evidence correctly

The mandatory status vocabulary remains consistent with [AGENTS.md](../AGENTS.md):

| Status | Meaning |
|---|---|
| **Planeado** | Planned; acceptance has not been demonstrated |
| **Em curso** | In progress; implementation or qualification is underway |
| **Parcial** | Partial; useful implementation exists, with acceptance gates still open |
| **Verificado no escopo** | Verified for a stated domain, configuration and evidence |
| **Bloqueado** | Blocked by a named dependency or unresolved condition |

A local test, a mock provider, an API call, a deployment and a physically measured
manufacturing pilot establish different things. Every completion claim needs its
scope, inputs, commands, result and limitations. A screenshot or an idle agent is
not a delivery gate. No date or feature below is a contractual delivery promise.

## Available foundation

ARK currently provides a C++/OCCT exact-geometry path, parametric sketches and
features, semantic references, assembly instances and mates, supported motion,
authored sheet/frame domains, materials and analytical physics, persistent document
history, a local component library, BOM metadata/JSON export, Windows Studio and
local agent tools. [The handbook](HANDBOOK.md) and [contracts index](README.md)
explain how to use them.

Useful functionality does not imply complete parity with established CAD systems.
General FEA, arbitrary multi-bend imported-sheet unfolding, supplier catalog
coverage, full drafting standards and drawing exchange, remote collaboration and the industrial
adapters remain unfinished. Windows is the native desktop product. Linux CLI,
MCP and native OCCT worker are locally verified in 016F; Linux desktop support
remains unimplemented. Portable-core checks are a separate scope.

## A — Trust and foundation

**A.04/B.01 — Parcial.** Studio waits for input when the viewport is idle and
continues display-independent work while minimized. The [idle redraw measurements
and control checks](STUDIO_IDLE_REDRAW.md) cover three synthetic assembly sizes,
occurrence selection, orbit and restore.

030D adds bounded B.01/B.02/B.03/C.01/C.03/D.02/D.04 scopes for Wood, networks,
vents, LED appearance and spatial agent activity, plus A.01/A.03/A.04/E.01/F.03
identity and development-binary work. The [contract](PRODUCT_TOOLS_030D.md),
[iteration scope](iterations/030D.md) and [verification](VERIFICATION_030D.md)
record the frozen source, inspected captures and **153/153** local native/Studio
checks. Broader milestones remain **Parcial**; local checks do not establish
hosted CI, distribution, live-model quality or physical manufacturing acceptance.
Subsequent [030D realtime work](REALTIME_030D.md) addresses **A.04/D.02/D.04**
with GPU-retained busy scenes, UI queue scheduling and matched local preview
latency evidence. Its separate source/hash receipt preserves the earlier
feature-freeze evidence; no general inference or design-cost gain is claimed.
The [030D outcome correction](TEAM_OUTCOMES_030D.md) also preserves explicit
input reports after tool rejection and exposes read-only blocker inspection.
Actual interruption and completed-goal guards remain separate; A.03/D.02/D.04
remain **Parcial**.

029B extends A.01–A.05 and B.01–B.05 on the 028D base: local recovery,
fault-injection/corpus receipts, measured three-size performance, release
inventory/SBOM, editable history, configurations/selective evaluation and exact
DXF drawing export. [029B scope](iterations/029B.md) and
[verification](VERIFICATION_029B.md) record fresh local evidence and remaining
gates. A.01 retains its scoped identity status; the broader A.02–A.05 and
B.01–B.05 milestones remain **Parcial**. Hosted CI, trusted transport/signing,
external interoperability and manufacturing qualification are separate work.

025B adds an in-viewport visibility dock and selected-part/container access to
existing manufacturing sheets (B.01/B.05). Opening that view does not create a
drawing. [025B evidence](iterations/025B.md) records local interaction and visual
checks; broader milestones remain **Parcial**.

024B extends B.01/B.02/B.03 with embedded Stamps, exact split-face regions and
associative plane/line section authoring; D.02/D.03 with live multimodal steering
and the corrected inline-snapshot coordination contract. Conditional source39
addresses E.01. [024B verification](iterations/024B.md) distinguishes source,
local tests, live-provider behavior and user acceptance; broader milestones
remain **Parcial**.

023B adds bounded exact STEP/IGES reference import and reconstruction evidence
(B.03/B.05/D.04), parametric functional holes with local published nominal lookup
(B.02/B.03), and scoped assembly-container checkout/merge (B.04/D.03). Updated
agent discovery/onboarding addresses D.02; conditional source format 38 and
revision/hash guards address E.01. [Iteration evidence](iterations/023B.md)
separates native/UI checks, hosted CI and user acceptance. These scopes do not
complete the broader milestones or qualify manufacture.

Goal: work for days without lost work, ambiguous identity or unverifiable regressions.

| ID | Milestone | Status | Acceptance still governing the work |
|---|---|---|---|
| A.01 | Iteration identity and release records | Verificado no escopo | Validate `release.json`; expose one consistent identity in application, MCP, onboarding and packages. Preserve global sequence and runtime/document separation. [001A evidence](iterations/001A.md) [019B source identity](iterations/019B.md). [022B identity and compatibility](iterations/022B.md). |
| A.02 | Recovery and work protection | Parcial | Crash during save/modeling/update, disk-full and truncation tests preserve the last intact revision; recoverable autosave cannot replace the original silently. [029B local recovery and injected persistence failures](TRUST_FOUNDATION.md) retain explicit recovery choices; real power-loss qualification remains open. [045A save capacity and journal visibility](iterations/045A.md) keep an over-capacity saved-geometry cache from failing the save. [049A derived bakes](DERIVED_BAKES_049A.md) keep baked motion frames out of authoring and the journal, with an explicit backed-up journal migration. [051A archived compaction](HISTORY_COMPACTION_051A.md) preserves a verified complete archive, bounded undo and explicitly retained branch states. [072A growing edits](GROWABLE_EDITING_072A.md) prepares complete history retention and atomic capacity-schema upgrades with resource-guarded loading; verification is pending. [076A](iterations/076A.md) rejects deep program expressions on load and tool input instead of crashing, and keeps program bindings atomic with exact provenance. [084A](iterations/084A.md) checks journal states and saved geometry on bounded threads while opening, with the same acceptance, rejection and error text as the serial path. |
| A.03 | Regression corpus and release chain | Parcial | Authorized reproducible positives/negatives with seeds/hashes; native, UI, persistence and OTA suites; receipts for distributed artifacts; actual hosted CI execution. [019B hosted native/portable checks and relocated Linux package](iterations/019B.md) establish that scope, with broader release qualification still open. [022B native, persistence, consumer and viewport regression](iterations/022B.md) adds local evidence; hosted CI and user acceptance remain separate gates. [051A native evidence](NATIVE_GEOMETRY_051A.md) verifies the frozen OCCT patches with a supported LLVM-MinGW build route and unchanged regression oracles. [072A persistence/resource fixtures](GROWABLE_EDITING_072A.md) add large-source, legacy-format, expansion and atomic migration cases; execution evidence is pending. [076A](iterations/076A.md) adds red/green regressions for programs, feedback gating, dock DPI and installer recovery, refuses dirty-tree packages and adds an ARK Setup CI job that passed on a hosted `windows-2022` runner. |
| A.04 | Observable performance | Parcial | Measure cold/warm open, incremental save, p95 interaction and recompute at three project sizes against the same machine/baseline. [012D scope](iterations/012D.md) [022B source audit and equivalent synthetic measurements](PERFORMANCE_AUDIT_022B.md) distinguish native evaluation, pending gesture handlers, prepared commit and display work; three-size project p95 qualification remains open. 029B adds native viewport reuse and a matched native three-size control benchmark; see [029B performance](PERFORMANCE_029B.md). [043A opening/rebuild](iterations/043A.md) measures one large freeform document before and after. [046B background exact reads](ASYNC_EXACT_046B.md) keep the Studio viewport live during allow-listed exact reads on one synthetic fixture; write preparation was outside that scope. [051A background authoring](ASYNC_AUTHORING_051A.md) extends live navigation to ordinary geometry-changing doc_apply through private preparation, cancellation and revision/epoch-bound publication; other write paths and broad p95 qualification remain separate. [072A candidate retention](GROWABLE_EDITING_072A.md) replaces a fixed per-edit rejection with an observable adaptive soft cache target; no general speedup is claimed. [084A open/rebuild](iterations/084A.md) measures cold/warm open of three public or synthetic fixtures and five edit types at three synthetic sizes against 083D on one machine; three-size p95 interaction remains open. [090B](iterations/090B.md) adds a process-memory probe with an optional soft budget, releases unreachable undo copies and idle GPU buffers, caches uniform locations, moves scene identity hashing off the UI thread and reuses unchanged depth passes on stationary frames; it measures context-graph paging on one synthetic 4000-node project and, against 0.9.90 on one GPU and two example documents, stationary frames of 0.52–0.66 ms instead of 1.47–1.74 ms and orbit frames of 1.33–1.55 ms instead of 1.49–1.65 ms. |
| A.05 | Security, licensing and dependencies | Parcial | Apache-2.0 source license and dependency notices are adopted; source/publication inventory, software SBOM, binary provenance, signing and vulnerability handling need evidence. Never package credentials or user designs. [019B portable image decoder provenance and notices](iterations/019B.md). |

## B — Competitive CAD authoring

Goal: create and revise a complete product with clear, reliable interactions.

**A.02/B.02 — Parcial.** The [shelled loft regression](../tests/corpus/shelled-loft.json)
exercises the freeform offset geometry from [PR #50](https://github.com/CenturyMesh/Ark/pull/50).
On Windows, the native session and an isolated Studio session each reopened the
document, resized it, saved and reopened the edited history, then exported and
reimported STEP in millimetres. Scaling all dimensions by 1.25 checked the
expected area and volume ratios. The transferred shape had one valid solid and
four offset faces. Its symmetric difference from the reopened B-rep measured
0 mm³. [Test and acceptance checks](../tests/loft_step_roundtrip_tests.cpp)

| ID | Milestone | Status | Acceptance still governing the work |
|---|---|---|---|
| B.01 | Readable navigation and editing | Parcial | Stable cube/axes, free orbit, selection/Spotlight, shortcuts and DPI; no clipped controls at supported resolutions. Measurement and display units have [013B evidence](iterations/013B.md); BOM layout has [015B evidence](iterations/015B.md). [017B scoped evidence](iterations/017B.md). [018B editable authoring and coordination](iterations/018B.md). [019B native/mesh pointer selection, hover and visual authoring](iterations/019B.md). [020B exact extrusion gestures and source dimensions](iterations/020B.md). [021B direct handle and snapshot feedback](iterations/021B.md). [022B existing-solid resize, asynchronous previews, exact vertex tools and integrated sheets](iterations/022B.md). 029B adds accessible native fields, visible focus and dynamic DPI/work-area reflow; [sketch/accessibility evidence](SKETCH_ASSISTANCE_029B.md). [048B](iterations/048B.md) adds the Studio parametric HUD overlay with staged Rebuild/Auto. [053B native graph](PARAMETRIC_COMPONENTS_053B.md) connects authored relationships, geometry selection and local navigation. [065F](iterations/065F.md) unifies the Studio palette, ribbon grouping and one outline-icon family, with a floating sidebar on every tab. [072A storage visibility](GROWABLE_EDITING_072A.md) replaces discontinued quota percentages with actual retained counts/bytes and explicit resource errors; UI verification is pending. |
| B.02 | Everyday sketches and feature history | Parcial | Actionable constraint diagnostics, valid reorder, suppress/rollback and visible dependencies; rejection leaves the document intact. Arcs/snaps/expressions have scoped 005B/008D evidence. [017B scoped evidence](iterations/017B.md). [018B editable authoring and coordination](iterations/018B.md). [019B visual and parametric authoring](iterations/019B.md). [020B exact extrusion gestures and source dimensions](iterations/020B.md). [021B associative extrusion source](iterations/021B.md). [022B source-preserving edits, opaque validated preview handoff and version-37 journal checks](iterations/022B.md). 029B adds equilibrated QR solving and source/revision-bound reviewed conflict alternatives; [sketch assistance](SKETCH_ASSISTANCE_029B.md). [046B profile regions](PROFILE_REGIONS_046B.md) make multi-loop sketches with holes one extrude/revolve profile, with typed loop rejections and an optional region selection. [048B parametric HUD](PARAMETRIC_HUD_048B.md) exposes ranged named parameters and a sampled flex check. [051A scoped sketches](SCOPED_SKETCHES_051A.md) add definition ownership, explicit references and guarded per-scope capacity. [Parametric programs](PARAMETRIC_PROGRAMS.md) compile code-defined families into namespaced native features, with atomic re-runs that reject local edits and outside dependants (local CTest only). [072A growing history](GROWABLE_EDITING_072A.md) removes fixed history/node/replay ceilings without pruning or changing authoring semantics; local persistence and UI validation passed. [076A](iterations/076A.md) hardens program expressions and provenance, adds boolean/choice/text parameters (conditional format 60), `.arkprog` exchange and Studio HUD program controls; programs still emit no assembly. The HUD's Programs view and the Design variants window have since gained controls for booleans and numeric or text choices (local `studio-program-hud-ui` and `studio-design-variants-ui` only; not yet part of an identified iteration). |
| B.03 | Advanced solids and surfaces | Parcial | Difficult loft/sweep/guide/patch/trim/thicken corpus, measured continuity and explicit repair; no mesh fallback concealing exact failures. [017B scoped evidence](iterations/017B.md). [018B editable authoring and coordination](iterations/018B.md). [019B visual and parametric authoring](iterations/019B.md). [020B exact sketch extrusion](iterations/020B.md). [021B bounded face/extrusion geometry](iterations/021B.md). [022B exact polyhedral vertex pull](NATIVE_VERTEX_PULL_022B.md) adds a bounded faceted-solid domain with input/output validity and selfinterference checks. 029B adds bounded exact orientation repair and a difficult geometry corpus; [repair evidence](SURFACE_REPAIR_029B.md). [046B hollow sweep sections](PROFILE_REGIONS_046B.md) sweep inner loops with one shared placement and a volume-conservation check. [051A native regression evidence](NATIVE_GEOMETRY_051A.md) covers shallow C0 offset classification and translated analytic C2 lofts with unchanged tolerances. [090B](iterations/090B.md) adds 16 solid and 10 surface/curve operations, each with its own exact check, and [mesh sculpting and deformation](MESH_SCULPT_090B.md) as bounded mesh operations that refuse rather than repair. |
| B.04 | Large, configurable assemblies | Parcial | Subassemblies, reused instances, configurations, external references and selective loading; editing one definition updates all occurrences. Supported mechanisms are locally scoped. [022B source-linked component patterns](SPECIALIZED_PATTERNS_022B.md) cover inheritance, planar/spatial points, exact curve stations, chain alternation, skips and actual occurrence consumers; large configuration/loading qualification remains open. 029B adds semantic loading, measured derived-buffer/external-I/O reduction and scoped v2 configuration/pin ownership; [assembly evidence](ASSEMBLY_SCALING_029B.md). [048B exploded views](EXPLODED_VISUALIZE_048B.md) are display-only, revision-neutral and drivable by baked motions. [051A definition-owned sketches](SCOPED_SKETCHES_051A.md) are shared across occurrences and remapped with component checkout/merge. [053B reusable recipes](PARAMETRIC_COMPONENTS_053B.md) embed parts/assemblies with public overrides and explicit pinned revision updates. |
| B.05 | Technical drawings and exchange | Parcial | Local 022B binds part definitions, exact occurrences and root/group assemblies to source-linked views, isometric projections, planar sections/hatches, semantic dimensions and declared tolerances in the same CAD viewport. Agents author drawings only on explicit user request. 029B adds bounded exact DXF export with local readback and source metadata. Broader drafting standards, GD&T qualification, independent recipient interoperability and physical qualification remain open. [067G](DRAWING_LIBRARY_067G.md) adds local multipage vector PDF presentation and caller-declared named geometric tolerance frames. [Drawing contract](DRAWINGS.md) [022B viewport evidence](DRAWING_VIEWPORT_022B.md) [029B evidence](VERIFICATION_029B.md). [048B Visualize](EXPLODED_VISUALIZE_048B.md) renders exploded assembly images with balloons and a BOM table on explicit request. |

## C — Engineering and manufacturing

Goal: connect design choices to exact geometry and measured process evidence.

| ID | Milestone | Status | Acceptance still governing the work |
|---|---|---|---|
| C.01 | Industrial sheet workflows | Parcial | Exact STEP plus explicit inputs yields a canonical artifact or typed rejection; agreed corpus, refold/flat and material traceability. Local sheet support exists; external exchange depends on E.01/E.02. [022B local advanced sheet evidence](ADVANCED_SHEETMETAL_022B.md) covers miter/straight-edge contour flanges, corner/rip/tab-slot programs and declared bend tables; physical process and assembly-fit qualification remain open. |
| C.02 | Complete weldments | Parcial | Multi-member trim/extend, joints, preparation, beads and coherent cutlists; drawings and lengths derive from exact results. Scope/candidates/replay have [008D evidence](iterations/008D.md). |
| C.03 | Process-specific DFM | Parcial | Agent-accessible ruleset 1 screens laser/bend/FDM/CNC/weld under explicit inputs; 021B retains bounded exact editable candidates and all before/after rules, including collateral regressions, behind explicit acceptance. Recommendations and candidates remain distinct from functional approval and production qualification. [DFM contract](DFM.md) [021B proposal scope](iterations/021B.md). |
| C.04 | Structural checks and motion | Parcial | Units/load cases, analytical comparisons, mesh convergence and an audited external solver. Supported analytical/kinematic previews exist; FEA, contact and fatigue require separate validation. [019B static collision evidence](iterations/019B.md); response dynamics remain unqualified. [046B motion clearance](MOTION_CLEARANCE_046B.md) measures exact clearance over baked kinematic motions and certifies frame intervals for joint trees; closed loops remain assumed and dynamics unchecked. [049A](iterations/049A.md) verifies re-baked frames against receipt digests and reports `required_fps` for oversized frame steps. [093D](iterations/093D.md) shows a baked motion as one image and re-routes attached cables at each instant, for display only. |
| C.05 | Physical reference pilots | Planeado | Fabricate a sheet enclosure, welded frame and small assembly; measure deviation, fit, cost and time; feed observations back into design revisions. |

## D — Effective design agents

Goal: reach valid, useful designs with explainable quality, time and total cost.

033D addresses **A.03/A.04/D.02/D.04 — Verificado no escopo local** with actual retained-allocation
accounting, packed preview custody, explicit checked refresh/publication,
request-context measurements and specialist scope. [Contracts and verification](iterations/033D.md)
keep local checks separate from live provider gains, global BOM completion and
manufacturing qualification. Broader milestones remain **Parcial**.

026D adds explicit local Ollama discovery and capability-aware single/team model
selection. [026D evidence](iterations/026D.md) separates metadata declarations,
offline transport/UI checks and live scratch CAD tool use. Broader D.01/D.02
remain **Parcial**; primitive success does not establish general design quality.

| ID | Milestone | Status | Acceptance still governing the work |
|---|---|---|---|
| D.01 | Quality/time/cost benchmark | Parcial | At least 30 versioned briefs, three repeats per initial configuration and blind human evaluation. Cost per accepted design includes failures and coordination. The 008D pilots were 0/9 and 4/9 and 009B closed at 1/9. [051A outcome receipts](AGENT_OUTCOMES_051A.md) record completion, native postconditions, verified persistence and failed attempts with explicit tariff provenance. The [085A/086D live comparison](AGENT_READ_COMPARISON.md) covers two targeted synthetic briefs with one local model in Single mode. The full live corpus and blind human evaluation remain open. |
| D.02 | Responsible engineer and adaptive team | Parcial | Compare Single/Focused/Parallel; give specialists concrete useful assignments and choose concurrency by measured benefit. No default turn/token budgets. Context, completion, feedback and retained DFM proposal handoffs have scoped evidence; general quality/cost benefit remains unproven. [019B scope](iterations/019B.md) [021B proposal scope](iterations/021B.md). [022B contract/onboarding and independent performance audit](iterations/022B.md) preserve Focused defaults and explicit-request-only drawing work. [045A](iterations/045A.md) records live MCP bridge commits and failures for client feedback. [047D](iterations/047D.md) removes a CLI stdio deadlock and supersedes rejected reads of removed features. [048B](iterations/048B.md) gives agents the HUD protocol and the explicit-request explode/render rule. [051A task outcomes](AGENT_OUTCOMES_051A.md) add parametric edits, assembly changes and recovery after atomic rejection to the existing Single/Focused/Parallel harness. [065F](iterations/065F.md) shows provider-readable reasoning per reply and per Parallel role in the right assistant dock. A `ParametricDesigner` discipline and the `programs` onboarding topic let a team delegate rule-driven families as [parametric programs](PARAMETRIC_PROGRAMS.md); Studio offers it as an optional role from **Agents** in Focused and Parallel within the eight-role limit, and its default roles are unchanged. Evidence is scripted and offline: `studio-parametric-role-ui` takes a Focused team through Studio's tool queue to one published program, exact native volumes and a reported goal. No real provider run or quality, time or token benefit is claimed. [072A large edits](GROWABLE_EDITING_072A.md) preserves reviewed candidate/revision custody while allowing retained work to grow; no new turn/token budget or automatic replay is introduced. [076A](iterations/076A.md) scopes required tool feedback to the current run, ends a run without a false interruption, keeps team completion blocked on unrated teammate actions and attributes team reasoning per event; offline scripted evidence only. [090B](iterations/090B.md) adds the owner's context cycle (2026-12-09): three warm append-only prompts, compactions at the fourth and fifth, and an internal clear with a host handoff at the sixth, for every connector; a context policy, not a turn or token budget. Offline scripted evidence only; no provider cache or cost measurement. [093D](iterations/093D.md) adds one host check of the finished design (unseen shape, loose or overlapping parts, unplaced bodies) before an in-app run ends. |
| D.03 | Isolated part workspaces | Parcial | [023B design containers](DESIGN_CONTAINERS_023B.md) provide assembly-group checkout, explicit editable/read-only closure and atomic merge bound to parent source/revision and reviewed child digest. Conflicting ownership, unsupported cross-boundary references and stale source reject without silent rebase. Large-project scaling and general distributed collaboration remain unqualified. [093D](iterations/093D.md) lets an isolated specialist look at its private part and, when the lead shares them, the user's reference images. |
| D.04 | Multimodal feedback and correction | Parcial | Shared author/reviewer diagnostics, revision-bound previews and intent-preserving correction remain the acceptance scope. 021B adds Z-up/custom snapshot cameras and guarded Studio viewport readback. [032D authored body/face colors and steady emission](SNAPSHOTS_032D.md) and [pattern-copy sampled native clearance](ASSEMBLY_MOTION_032D.md) have local checked scope; textures/stamps, continuous collision and general correction quality remain separate. [020B scope](iterations/020B.md) [021B scope](iterations/021B.md). [022B drawing curve origins, alternate-copy identities and guarded direct previews](iterations/022B.md). [046B Baked Motions clearance markers](MOTION_CLEARANCE_046B.md) show interference, below-threshold and uncertified intervals bound to the measured revision. [047D](iterations/047D.md) sends user images through the Claude Code route. [048B](iterations/048B.md) `visualize_render` returns rendered assembly images to agents. [093D](iterations/093D.md) adds the four-view sheet, sections, part colours, motion frames and pictures of generated media; whether they improve designs is not measured. |
| D.05 | Concept alternatives and reusable knowledge | Parcial | Compare alternatives against requirements, mass, process/cost and human preference using validated examples. A proposal must not be reported as a created part. [093D](iterations/093D.md) ships five finished, checked designs with their commands and pictures. |

## E — Industrial ecosystem

Goal: preserve design identity and evidence through explicit, versioned exchange.

| ID | Milestone | Status | Acceptance still governing the work |
|---|---|---|---|
| E.01 | Shared identity and contracts | Parcial | Document/part/occurrence/revision IDs, units, source hash, geometry digest, provenance and idempotency; versioned schemas and compatibility tests. Local `ark.bom.v1` exists; external reconciliation is planned. [017B scoped evidence](iterations/017B.md). [018B editable authoring and coordination](iterations/018B.md). [019B source ownership and exact-identity selection contracts](iterations/019B.md). [022B conditional source format and occurrence/drawing identity](iterations/022B.md) retain observed revisions, atomic writes and explicit stale rejection. [053B component identity](PARAMETRIC_COMPONENTS_053B.md) adds portable definitions, digest chains, identity remapping and reviewed replacement. |
| E.02 | Geometry and analysis interchange | Parcial | Publish/consume by contract; preserve original source, body, options and producer version. Display rejection without substitute geometry. [089E measured scans](SCAN_REFERENCE_089E.md) consume the versioned `ark-scan-mesh` package with its producer name, payload digest and evidence, reject invalid packages without substitutes, and verify a producer-written fixture; other producers, real captures and round-trip publication remain open. |
| E.03 | External BOM interchange | Planeado | Explicit authorized adapter; incremental BOM quantities/configurations and stable revision mapping. Local BOM export exists; remote import needs a published contract and end-to-end verification. |
| E.04 | Manufacturing contour interchange | Planeado | Canonical contours identified by result ID/digest; placements, stock, utilization and package returned with explicit grain/kerf/units. Stock consumption remains a separate action. |
| E.05 | End-to-end industrial pilot | Planeado | Design → approved revision → flat → nest → package → BOM/cost/production; exercise change, revocation, retry, rejection and remnant custody without duplicate effects. |

External consumers need a published contract and independent verification.
Connecting an API does not establish manufacturing qualification.

## F — Product and distribution

Goal: make ARK understandable, installable, updateable and supportable.

| ID | Milestone | Status | Acceptance still governing the work |
|---|---|---|---|
| F.01 | Trusted online self-update | Parcial | The public 082D updater discovered and downloaded 089E, activated it and rolled back on a fresh Windows Server 2022 desktop with Mesa OpenGL. Both Studio versions reopened the same saved drawing and journal head. Independent publisher signing, additional channels and staged rollout remain open. [089E verification receipts](verification/windows-update-089e.json) |
| F.02 | Licensing and distribution guidance | Parcial | Apache-2.0 and attribution are published. Keep source, dependency and package terms discoverable; complete the distribution audit under A.05. [Public guidance](COMMERCIAL_STRATEGY.md) |
| F.03 | Onboarding and initial library | Parcial | English README/handbook, branch/PR guidance, a [first-part walkthrough](FIRST_TRY.md), structured experience reports and [launch materials](launch/README.md) are available. The assistant dock offers labelled OpenAI, Claude and API key routes before the first connector is set ([#72](ASSISTANT_CHAT_INPUT.md)). Clean-machine setup and five guided workflows still need observed first-valid-part time and abandonment evidence. Fabricable templates need their own qualification. |
| F.04 | Support and operational quality | Parcial | Contribution templates and security guidance support reporting; opt-in redacted crash reports, diagnostic export, migrations, hardware matrix and support policy need operational evidence. |
| F.05 | Public distribution and user pilot | Parcial | The [release page](https://github.com/CenturyMesh/Ark/releases) carries Windows Studio and Linux headless packages, checksums and dependency evidence. The [front page](../README.md) includes the robot recording and editable examples. A real-user cohort, broader clean-install qualification, publisher signing and measured adoption outcomes remain open. [ARK Setup](iterations/065F.md) installs through the update layout. [076A](iterations/076A.md) verifies signing compatibility with a test certificate, uninstall locking and reinstall recovery. |

The public repository and prerelease were verified on 2026-10-12. The active
main-branch ruleset requires PRs, resolved review threads and configured CI checks,
and blocks deletion/force pushes without automatic bypass. Check the
[live rules](https://github.com/CenturyMesh/Ark/rules/24953939) for the current check list.

## G — Advanced platform

Goal: explore alternatives and collaborate at complex-product scale.

| ID | Milestone | Status | Acceptance still governing the work |
|---|---|---|---|
| G.01 | Stable SDK and extensions | Parcial | Typed APIs/contracts/examples, permissions/sandbox and compatibility across two versions; define any SDK scope explicitly. [Parametric programs](PARAMETRIC_PROGRAMS.md) are a first typed, bounded design-source contract (`ark.parametric-program.v1`) with examples and no script execution; compatibility across two released versions and a general SDK remain open. |
| G.02 | Distributed collaboration and review | Parcial | [067G local revision review](DESIGN_REVIEW_067G.md) compares retained revisions with derived overlays and source/BOM changes; distributed collaboration remains unqualified.  Comments, geometric diffs and revision approvals; deterministic replay, conflict resolution and organization data isolation. |
| G.03 | Multi-objective parametric exploration | Parcial | [067G bounded exploration](DESIGN_VARIANTS_067G.md) evaluates explicit grids, native dimensions/volume, density-backed mass and declared static clearance pairs, retaining invalid trials; global optimization and structural ranking remain unqualified.  Search mass/stiffness/cost/manufacturing within validated domains; establish feasibility before ranking and compare with a human baseline. |
| G.04 | Portability and remote execution | Verificado no escopo | 016F locally verified Ubuntu 24.04 Linux CLI/MCP/OCCT 8.0.1 worker: native CTest 65/65, core-only 42/42, clean-container relocated package with exact-solid/STEP/document readback. Linux Studio, network/authentication transports, OTA, remote workers and macOS remain outside that scope. [Linux build evidence](NATIVE_BUILD.md#local-linux-verification--016f) |
| G.05 | Verifiable virtual product | Planeado | Assembly/material/load/motion/manufacturing/cost linked by revision; changes invalidate stale evidence; measured pilots show operational value. |

## How to choose the next increment

028D addresses **A.03/F.03 — Verificado no escopo** for native contracts and chat
controls, with **D.02/E.01/F.05 — Parcial**: a native Grok Build ACP
connector inside Assistant/Team with role-owned tool execution, and an open chat
panel on first launch with persisted user choice. [Iteration evidence](iterations/028D.md)
separates protocol, UI, authenticated inference and public artifact qualification.

027D addresses **A.03 — Verificado no escopo**, with **D.02/F.05 — Parcial**: a reproduced Ollama GGUF
tool-schema rejection, regression coverage and refreshed public packages.
[Iteration evidence](iterations/027D.md) separates transport, native CAD,
distribution and user acceptance. Broader milestone statuses remain **Parcial**.

Prioritize dependable documents and clear editing, then one complete workflow with
measured outcomes. Useful next contribution areas include crash recovery, sketch
editing diagnostics, large-assembly fixtures, typed failure resolution, batch library
inspection, exact-query profiling and the first isolated industrial contract.
The [015B follow-up analysis](iterations/015B.md) records concrete investigation leads;
agent self-reports remain leads until reproduced.

For each cycle, record the percentage of valid editable outcomes, time to useful
geometry/acceptance, total cost including failures, human assessment, recovery and
p95 interaction, integration identity, and support effort. Compare only equivalent
inputs, models, tasks and acceptance criteria. Preserve failed attempts.

## Decisions and gates still open

- Trusted update endpoint, independent signing and a real online upgrade trial.
- Authorized public regression corpus and shared industrial qualification criteria.
- Public distribution audit and clear support/reporting guidance.
- Capacity and priority before turning planning horizons into dates.
- Platform-specific native/desktop qualification and large-project acceptance.

[Contribute through an issue and a topic-branch pull request](../CONTRIBUTING.md).
[Apache-2.0](../LICENSE) governs ARK's source, alongside dependency-specific terms.
See [licensing and distribution guidance](COMMERCIAL_STRATEGY.md).
