# Context epochs — 083D

083D keeps each provider request an exact extension of the previous one
between projection epochs, and rolls old tool exchanges into one host-built
task ledger. It addresses **A.04/D.02**, which stay **Parcial**. The contracts
below are **Verificado no escopo local** by offline tests. No real-provider
run, prompt-cache hit, cost reduction or design-quality change is claimed; the
A/B procedure at the end defines the evidence that would.

Geometric authority, `expected_revision`, atomic publication and explicit
rejections are unchanged. Nothing here adds a turn or token budget, and a
roll-up never stops, shortens or caps a run.

From 090B the context cycle (Studio default; `ARK_CONTEXT_CYCLE=0` turns it
off) decides what the requests of a conversation with carried state contain
between user prompts, in place of the epochs described here. See
[iterations/090B.md](iterations/090B.md).

Scope: every agent connector. The HTTP `runAssistant` path (Responses, Chat
Completions and Messages) builds epochs per request. The host that owns a
conversation carries its epoch state across runs. Claude Code and ACP sessions
start from the task ledger, and Claude Code restarts a compacted session from
ARK's own projection. See [Routes](#routes).

## Append-only requests between epochs (A.04)

**Invariant.** Within one run, the `input` or `messages` of each provider
request is a byte-identical prefix extension of the previous request, except
at a projection epoch boundary. Changes to the model, instructions or tool
list are outside this contract.

**Epoch boundary.** Once host history exceeds the proactive projection
threshold (512 KiB, or 96 KiB for Ollama), a boundary projects history exactly
as the per-round path does:
- graph deduplication, when it makes the request smaller;
- the proactive projection, with its verbatim recency window of half the
  threshold;
- the byte-limit fallback and image pruning, when the request is still too large.

The whole wire history of that request is then frozen, including graph
deduplication.

**Between boundaries.** The request is the frozen wire plus every host item
added since, verbatim. A new boundary is taken when either of these holds:
- the request has grown by more than `projectionStepBytes` since the last
  boundary;
- the request no longer fits the connector byte limit.

A boundary is also taken if the frozen part of host history no longer hashes
to the same bytes. Host history only grows during a run, but image pruning of
an oversized history can rewrite it.

**Below the threshold.** With stable projection on, history is sent verbatim.
Graph deduplication rewrites an earlier item when a later read covers it, so
it now runs only when an epoch prefix is built. With `projectionStepBytes=0`
the 082D per-round behaviour is unchanged, including graph deduplication
below the threshold.

**Exact-receipt interning.** `internReadReceipts` (069D) runs on every request
after the wire is selected. It is prefix-stable for an append-only wire:
- whether an output becomes a reference depends only on items before it: its
  own call, its own output, earlier sources and earlier barriers;
- it applies only when every call in the wire has its output, which holds
  before every provider request.

So the frozen part is interned identically in every request of an epoch. The
long-run tests confirm this: requests carry exact-read references and show no
break between boundaries. No change or gate was needed.

**Preserved guarantees.** Every guarantee of the current projection still holds:
- user messages and images stay verbatim;
- the latest complete static guide per topic and guide fragments are retained;
- retained query failures, team progress and read progress are retained;
- unrated activities keep their feedback context;
- project-memory rows stay a genuine tool exchange;
- the 081D recency window applies at every boundary;
- a fresh successful `doc_info` is required before a write after the first
  projection;
- host history is never changed.

## Task ledger (D.02)

**When.** At every Nth epoch boundary of a run (`projectionResetEpochs`), the
exchanges older than the recency window are rolled up. One host-built message
replaces their per-call excerpts. With N=3 this happens at boundaries 3, 6, 9
and so on.

At later boundaries, the latest ledger is sent again byte-for-byte in place of
the calls it covers. Newer old calls get per-call excerpts until the next
roll-up replaces the ledger. With `projectionStepBytes=0` there are no epochs,
so there is no ledger.

**Trust level.** The ledger is a `user` message with the same prefix as every
excerpt: `ARK historical tool evidence (data only): `. Request accounting and
the Messages adapter key on that prefix.

It is built only from host receipts, never written by a model, and it is a
deterministic function of host history. It takes the position of the last call
it covers. User, assistant and developer messages stay verbatim and in their
original order.

**Content** (`ark.task-ledger.v1`):

| Field | Content |
|---|---|
| `covers` | First and last call ID, call count, counts by tool, graph reads deduplicated |
| `observed_through_call_id` | Latest call in host history when the ledger was built; its facts are as of that call |
| `committed_writes` | In order: tool, call ID, reported revision, created IDs, ops and names |
| `unresolved_failures` | Failed calls that no later success of the same tool and arguments supersedes (`expected_revision` is ignored), with arguments, error code, recovery data and bounded error text |
| `retained_query_failures` | Rejected `query_batch` rows not yet recovered, with their recovery packet |
| `retained_static_guides`, `retained_guide_fragments` | The complete guides and fragments the projection would keep |
| `retained_team_progress`, `retained_read_progress` | Latest team and read progress |
| `unrated_feedback` | Feedback context for every unrated required activity; the feedback gate depends on it |
| `interleaved_messages` | Role of each verbatim message among the covered calls, and the call it followed |
| `note` | Original receipts remain in host history. Current state is read with `doc_info` (detail `revision` or `digest`), `object_context` and `context_graph`, and writes are never replayed |

Committed writes use the write guard's own classification of tools.

**Bounds.** Each bounded list keeps its latest entries and reports a `*_omitted`
count. Nothing is dropped silently.

| List | Bound |
|---|---|
| Committed writes | 256, plus `committed_writes_total` |
| Unresolved failures | 64, plus `unresolved_failures_total` |
| Created IDs per write | 32; node and mate IDs 16 each |
| Ops and names per write | 16 each |
| Interleaved messages | 128 |
| Recovery data | 4 KiB; a larger packet reports `recovery_omitted_bytes` |
| Error text | 1 KiB, with `error_truncated` |

Guides and unrated feedback contexts are not bounded.

**After a roll-up.** Per-call excerpts are gone, so the next write needs a
fresh successful `doc_info`, as after the first projection. Studio receives a
Status event: "Request history rolled up into a task ledger for transport;
original receipts retained. Inspect current doc_info before writing."

## Routes

| Mechanism | Responses, Chat Completions, Messages | Claude Code | Grok Build ACP | Team roles |
|---|---|---|---|---|
| Append-only requests between epochs | Yes, per request | No: the CLI owns its context within a session | No: the CLI owns its context within a session | As the role's connector |
| Task-ledger roll-up | Every Nth epoch | At each session start above the threshold, and at a compaction restart | At each session start above the threshold | As the role's connector |
| Epoch state carried across runs | When the host passes one (Studio does) | Session starts advance it | Session starts advance it | One state per role |
| Fresh `doc_info` before the next write | After the first projection and every roll-up | After a projected start, a compaction or a restart | After a projected start (new in 083D) | As the role's connector |
| Compaction signal handled | Not applicable | `compact_boundary`: restart from ARK's projection (`auto` only) | None exposed; see [ACP](#acp) | As the role's connector |

### Carried epoch state

**Owner.** The host that owns a conversation passes one
`AssistantConfig::projectionState` (`makeAssistantProjectionState`) to every
run of that conversation:
- Studio holds one for the single assistant;
- `AgentTeam` holds one per role and always passes it, overriding any state in
  the role's configuration.

One run at a time uses a state. Core callers that pass none keep a state local
to each run, as before.

**What is carried.** The frozen wire, the epoch serial, the roll-up count and the
latest ledger with the calls it covers. So a short-turn role counts epochs
across its turns and reaches a roll-up. The first request of a later run reuses
the frozen prefix byte for byte while it stays within the step. The write
classifier refers to one run and is cleared when that run ends.

**When it starts clean.** At run start, and at a CLI session start, the state
is checked against the run's input history:
- the frozen prefix must still hash to the same bytes (the existing source-hash
  check);
- the route must match: provider, protocol, authentication mode, byte limit,
  step, roll-up period and session threshold.

A replaced, cleared or edited conversation, a pruned image or a refreshed
onboarding guide therefore starts clean. That means epoch 0, no ledger and
`clean_starts` + 1.

**Counters.** `AssistantPerformance` counters stay per run. The trace's
`projection_epoch` is the conversation's serial.

### CLI session start

A new Claude Code or ACP session is an epoch boundary that always rolls up. It
cannot reuse an earlier session's prompt prefix, so its retained context is the
first prompt (`assistantSessionStartRequest`):
- **Ledger options off** (`projectionStepBytes` or `projectionResetEpochs` is
  0), or history at or below the session threshold: the retained context is
  `assistantRequest`, unchanged.
- **Above the threshold**: graph deduplication when smaller, then one ledger
  for every complete exchange older than the recency window, with the byte-limit
  fallback. The threshold and window are the HTTP cloud ones: 512 KiB, with a
  window of half of it.
- The 081D recency guarantees hold, and every guarantee listed under the
  epoch boundary still applies.
- A projected start adds `ARK_ACP_INSPECT_REQUIRED` to host history and to the
  prompt. The next write then needs a fresh successful `doc_info`.
- A ledger start emits a Status event and counts one epoch and one roll-up.

With a carried state, a projected start advances it: the serial, the roll-up,
the latest ledger and an anchor hash. No frozen prefix is reused on a CLI
route, because the next session cannot reuse it.

**ACP guard (new in 083D).** Before 083D, ACP sent per-call excerpts above the
threshold without a fresh-inspection guard. The guard now applies to any
projected ACP start, with or without the ledger, as on Claude Code since 071D.
A write refused by a guard that the projected start armed says so ("ARK
projected older tool history for this CLI session start"). A real interruption
(a failed ACP turn or host tool) keeps "A previous ACP turn was interrupted",
also when its restarted session is projected.

### Claude Code compaction restart

**Trigger.** All of these must hold:
- the CLI reports `compact_boundary` with trigger `auto` during an active turn;
- `cliCompactionReseed` is on;
- both ledger options are on.

**Sequence.**
1. **Record.** As in 071D, ARK records the bounded boundary metadata and
   requires a fresh `doc_info` before the next write. It then previews its own
   projection of the complete host history. When nothing is older than the
   recency window, the session continues as today and a Status event says so.
2. **Interrupt.** ARK sends the existing `interrupt` control request. Packets
   are handled one at a time, so a tool call that began before the notice has
   already completed, been answered and been recorded.
3. **Refuse late calls.** A tool request that the old turn sends afterwards is
   recorded with an explicit "Not executed" refusal and never runs.
4. **Turn ends.** The interrupted turn ends with its result packet, and its usage
   is recorded. A turn that had already completed with a final reply is
   accepted as today; a later turn of that run then starts restarted.
5. **Restart.** ARK stops that CLI process and starts a new session: handshake,
   model negotiation (recorded again) and a first prompt with the forced
   ledger roll-up of the complete host history. The prompt carries the recency
   window, the task verbatim and `ARK_ACP_INSPECT_REQUIRED`. The CLI's summary
   is never copied.
6. **Guard.** The next write is refused until a fresh `doc_info` succeeds.
   Nothing is replayed. Status events mark the interrupt and the restart.

**No loop.** If the restarted session compacts again before it makes any tool
call, ARK does not restart again. It continues on the CLI's compacted context
for the rest of that run, with the fresh `doc_info` guard, and says so in a
Status event.

**Never a cap.** The restart never stops, shortens or caps a run. With a host
`maxRounds`, the restart prompt counts as a round, like a steering restart.

**Not restarted.**
- `manual` or unknown triggers;
- the policy off, or either ledger option at 0.

### ACP

ARK's ACP client handles these `session/update` kinds:
- `agent_message_chunk`;
- `agent_thought_chunk`.

It accepts these stop reasons:
- `end_turn`;
- `cancelled`, after its own cancel.

It reports `refusal`, `max_tokens` and `max_turn_requests` as incomplete turns.

Neither the protocol messages ARK implements nor the Grok Build extensions it
verifies expose a compaction or context-usage signal. On ACP, the 083D scope
is therefore the session start. Whether the CLI compacts internally is not
observable here.

## Options in 083D and 084A

From 085A the default projection step is 256 KiB for cloud connectors and
48 KiB for Ollama. The measurements below use the 083D settings.
[085A request options](iterations/085A.md)

| Variable | Option | Core default | Studio default | Bounds |
|---|---|---|---|---|
| `ARK_PROJECTION_STEP_BYTES` | `AssistantConfig::projectionStepBytes` | 0 | 128 KiB (cloud), 24 KiB (Ollama) | 16,384–4,194,304 |
| `ARK_PROJECTION_RESET_EPOCHS` | `AssistantConfig::projectionResetEpochs` | 0 | 3 | 1–1024 |
| `ARK_CLI_COMPACTION_RESEED` | `AssistantConfig::cliCompactionReseed` | off | on; `0` turns it off | `0` or any other value |
| `ARK_CLI_SESSION_PROJECTION_BYTES` | `AssistantConfig::cliSessionProjectionBytes` | 0 (proactive threshold) | 0 (proactive threshold) | 16,384–proactive threshold |
| — | `AssistantConfig::projectionState` | none (per run) | single assistant and each team role | — |

- An explicit `0` disables either of the first two options.
  `ARK_PROJECTION_STEP_BYTES=0` restores 082D per-round projection on HTTP.
- On the CLI routes, either `0` restores the 082D session-start context
  (`assistantRequest`) and turns the compaction restart off. The ACP
  fresh-inspection guard stays.
- `ARK_CLI_SESSION_PROJECTION_BYTES` is an opt-in A/B arm. It lowers only the
  CLI session-start threshold, and the window is half of it. Unset, `0` or
  unparsable leaves every threshold unchanged, and it never raises one.
- An unset or unparsable value keeps the Studio default.
- The Studio default step is a quarter of the proactive threshold.
- `applyAssistantProjectionDefaults` applies these defaults. The core defaults
  stay off, so external hosts opt in.

## Evidence counters

- **`AssistantPerformance`.** `projectionEpochs` and `ledgerResets` count the
  boundaries and roll-ups built in a run. Team totals add them up.
- **Request-context metrics.** `assistantContextMetrics` reports
  `projection_epochs` and `ledger_resets`.
- **Trace rows.** `ARK_ASSISTANT_TRACE` `provider_round` rows add:
  - `projection_epoch`: the run's epoch serial;
  - `epoch_boundary`: whether this round opened an epoch;
  - `ledger_resets`: roll-ups so far;
  - `ledger_in_request`: whether the sent request holds a ledger.

  These sit beside the existing `prefix_reuse_bytes` and `prefix_break`.
  With a carried state, `projection_epoch` is the conversation's serial and
  `ledger_resets` stays per run. Rows also add:
  - `carried_epoch_state`: whether earlier runs' epochs were kept;
  - `conversation_ledger_resets`: roll-ups across the conversation's runs.
- **CLI routes.** Claude Code and ACP runs now fill these counters:
  - `projectionEpochs`, `ledgerResets` and `projectedRequests` for each
    projected session start or ledger seed;
  - `lastInputBytes` and `inputBytes` (the prompt's retained context or new
    input);
  - `lastOriginalHistoryBytes` and `originalHistoryBytes`.

  Claude Code also counts `cliCompactions` (boundaries during active turns) and
  `cliSessionRestarts`. `assistantContextMetrics` reports them as
  `cli_compactions` and `cli_session_restarts`, and team totals add them up.
- **CLI trace rows.** `ARK_ASSISTANT_TRACE` adds:
  - a `cli_session_start` row per session, with `reason` (`run_start` or
    `compaction_restart`), `history_bytes`, `retained_context_bytes`,
    `threshold_bytes`, `projected`, `ledger_in_request`,
    `ledger_covered_calls`, `projection_epoch` and `carried_epoch_state`;
  - a `cli_compaction` row per Claude Code boundary, with `trigger`,
    `pre_tokens`, `action`, `session_restarts` and `tool_calls`. The `action`
    is one of `restart`, `restart_pending`, `fallback_no_new_tool_call`,
    `fallback_for_run`, `fallback_nothing_to_roll_up` or
    `continue_on_cli_context`.

## Verified scope

These are local measurements of request shape and bytes on synthetic
histories with offline transports. Provider caching was not exercised.

**Test.** `context-epochs-083d` passes 284 checks in about 46 s.

**Long runs.** Each run has 120 scripted rounds, with reads, writes, graph
reads, repeated digests, ratings, a guide, an unresolved failure and a
superseded retry. After each roll-up a probe write runs.

| Run | Requests | Epochs | Roll-ups | Rounds with a prefix break | Non-boundary breaks | Prefix reuse |
|---|---|---|---|---|---|---|
| Responses, step 128 KiB, N=3 | 129 | 13 | 4 | 13 | 0 | 0.922 |
| Responses, step 0 (082D) | 121 | 0 | 0 | 65 | 65 | 0.717 |
| Messages, step 128 KiB, N=3 | 129 | 13 | 4 | 13 | 0 | 0.918 |
| Chat (Ollama), step 24 KiB, N=3 | 131 | 16 | 5 | 16 | 0 | 0.965 |
| Chat (Ollama), step 24 KiB, N=0 | 121 | 16 | 0 | 16 | 0 | 0.960 |

The extra requests in the roll-up runs are the probe writes.

**Every stable run also showed:**
- each roll-up rejected the probe write until a fresh `doc_info` succeeded;
- each ledger listed every unrated covered activity and no rated one, plus the
  complete guide, the unresolved failure (not the superseded retry) and the
  ordered committed writes;
- the user task travelled verbatim;
- host history stayed append-only and byte-identical.

Two identical runs sent byte-identical requests, ledgers included.

**Step 0.** Every step-0 request equals `assistantRequest`, and equals an
independent copy of the 082D selection.

**Request bytes.** The Responses stable run sent 66,055,636 request bytes
over 129 requests (mean 512 KB, peak 724,142). Step 0 sent 58,532,746 over 121
(mean 484 KB, peak 683,557). On this run, stable projection sends more bytes
per request. It helps only if a provider actually caches the shared prefix.

**Graph reads below the threshold.** A later read covered an earlier one:
- with step 128 KiB, no request broke the prefix, and the earlier receipt
  stayed verbatim (third request 31,439 input bytes);
- with step 0, the third request broke at `history item 2 (user)`, with the
  earlier read deduplicated (19,131 input bytes).

**Ledger size.** The history had 1,000 calls and 1,280,566 bytes. Per-call
excerpts projected it to 512,993 bytes. The ledger projected it to 304,848
bytes, with a 36,694-byte ledger covering 796 calls. The write list reached its
bound and reported the omitted count.

**Ledger unit checks.**
- The ledger is deterministic.
- The host memory pair stays verbatim.
- User and assistant text keep their order.
- The recency window stays verbatim.
- A frozen ledger stays byte-identical at a later boundary, and newer calls
  get excerpts.

**Existing suites.** The existing assistant, provider connector, context
graph, team and tool-layer suites pass unchanged, because the core defaults are
unchanged.

### Routes (`context-routes-083d`)

These use offline transports, a scripted stream-json peer for Claude Code and
a scripted ACP peer. No CLI process, provider or user drawing is involved. The
test passes 441 checks in about 9 s alone, or 18 s in the parallel suite.

**Full suite.** All 210 CTest suites pass on the local build tree, with the
toolchain's CMake first on `PATH`. With a CMake that lacks its modules first on
`PATH`, `distribution-fixtures` fails for that reason alone.

**Short-turn runs (Responses).** One conversation ran 14 runs. Each run made two
60 KiB reads and a reply, with step 128 KiB and N=3.

| State | Roll-ups | Epochs in one run (max) | Run starts that extend the previous request |
|---|---|---|---|
| Per run (no state) | 0 | 1 | 4 of 13 |
| Carried | 2 (7 epochs in all) | 1 | 13 of 13 |

The carried run also showed:
- a frozen ledger reached the next run's first request unchanged;
- two fresh states sent byte-identical requests;
- a pristine state's first run equalled a run without a state.

**Clean starts.** These each started clean, with no earlier ledger reused:
- an edited first message;
- a replaced conversation;
- a changed byte bound.

**Team role.** One `AgentTeam` role ran 14 short turns. It reached 7 epochs and
2 roll-ups through its carried state, and its trace rows were marked
`carried_epoch_state`.

**Claude Code session start.** The history had 43 calls and 814,522 bytes. The
first prompt was 248,588 bytes. It carried:
- one ledger with the guide, the committed write and the unresolved failure;
- the task verbatim and the recency window verbatim;
- the inspection notice.

The first write was refused until `doc_info` succeeded. With either ledger
option at 0, the retained context equalled `assistantRequest`. Below the
threshold it was unchanged. The opt-in 128 KiB threshold rolled up a 300–500 KB
history that the default leaves verbatim.

**Session-start retained context**, measured with `assistantSessionStartRequest`:

| History | Verbatim bytes | Per-call excerpts (082D) | Ledger (083D) | Calls in ledger |
|---|---|---|---|---|
| 123 calls, 8 KB reads | 996,882 | 288,316 | 261,512 | 92 |
| 603 calls, 2 KB reads | 1,371,962 | 413,729 | 265,060 | 489 |
| 123 calls, opt-in 128 KiB threshold | 996,882 | — | 62,793 | — |

Most of the ledger seed is the 256 KiB verbatim recency window. These are bytes
on synthetic histories, not tokens or cost.

**ACP session start.** On the same 814,522-byte history, the prompt was 259,268
bytes with the ledger and 267,435 with it off. The off arm equals
`assistantRequest` plus the new inspection notice. The first write was refused
until `doc_info` succeeded. Below the threshold the prompt was unchanged.

**Claude Code compaction restart.** The run started from 486,710 bytes, below
the threshold, so the first prompt was 486,897 bytes verbatim. `compact_boundary`
(`auto`) arrived while the host executed write W2. Then:
- W2 completed, was answered before the interrupt, and its receipt was
  retained before the second session started;
- W3, sent after the interrupt, was recorded as refused and never ran;
- the second session's seed was 249,086 bytes, with a ledger covering 9 calls
  and W2 verbatim in the window, and no CLI summary text;
- its first write was refused until `doc_info`, then ran once;
- counters showed one compaction, one restart and one roll-up;
- trace rows showed both session starts and the `restart` decision.

**No loop.** A restarted session that compacted before any tool call fell back
with a Status event. That run had 2 compactions, 1 restart and no replayed
write.

**Today's behaviour kept.** Each of these kept one session and the write guard:
- the policy off;
- `ARK_CLI_COMPACTION_RESEED=0`;
- either ledger option at 0, or both;
- a `manual` trigger;
- a turn that completed before the interrupt;
- a history with nothing older than the window.

## Limits

- **Messages user turns.** Messages merges consecutive same-role turns. A user
  steering message right after a tool result extends that turn, which breaks
  the prefix whether or not history is projected. The Messages long run
  therefore has no steering.
- **Messages host notes.** On Messages models without in-place system notes,
  a mid-run host note (feedback reminder or repeated-read note) changes the
  top-level system prompt. That is an instructions change, outside this
  contract.
- **Carried state.** It lives in memory only. After a Studio restart, or a
  team restart, the first run starts clean. It holds one frozen wire per
  conversation, up to the request size. An onboarding refresh or image pruning
  that rewrites an early item starts it clean, which is correct but loses the
  carried cadence.
- **Ledger facts.** Ledger facts are as of `observed_through_call_id`. A frozen
  ledger can list an activity that was rated afterwards. The later
  `tool_feedback` receipt in the same request is newer, and the next roll-up
  drops it.
- **Below-threshold graph deduplication.** This is no longer applied by
  default in Studio, so those requests can be larger until the first epoch.
- **Request bytes.** Stable projection sends more request bytes than per-round
  projection, as measured above.
- **Inside a CLI session.** Claude Code and ACP hold the conversation in the
  CLI session after its first prompt. ARK has no append-only contract there, and
  later prompts send only new host input.
- **Live CLI behaviour.** The restart relies on the existing interrupt
  mechanics. After an `interrupt`, the turn is assumed to end with a `result`
  packet, as the steering fixtures and 044B describe. A live CLI interrupt,
  compaction or restart was not exercised in 083D.
- **Cost of a restart.** A restart sends a whole new seed. Its cost against
  continuing on the CLI's summary was not measured.
- **Late refusals.** A late tool request of the interrupted turn is refused,
  reads included.
- **ACP.** No compaction or context signal is observable; see [ACP](#acp).
  The ACP guard reuses the existing refusal text, which names an interrupted
  turn.

## What a real-provider A/B must still measure

**Arms.** Keep everything else equal:
- 082D per-round projection (`ARK_PROJECTION_STEP_BYTES=0`);
- epochs without a ledger (`ARK_PROJECTION_RESET_EPOCHS=0`);
- the Studio default.

On Claude Code and ACP, add these arms:
- the 082D session start (`ARK_PROJECTION_RESET_EPOCHS=0`);
- the Studio default;
- the compaction restart off (`ARK_CLI_COMPACTION_RESEED=0`);
- the opt-in lower session-start threshold (`ARK_CLI_SESSION_PROJECTION_BYTES`).

Record `cli_session_start` and `cli_compaction` rows. Also record whether a
restarted session re-reads design state or repeats rejected writes.

**Controls.** Use the same briefs, model, reasoning effort, mode, onboarding
packs and machine for every arm. Run at least three interleaved repeats per
arm, on runs long enough to cross several epochs.

**Record per run** from `provider_round` rows and `studio_team_diagnostics`:
- cached, uncached and output tokens by round, split by `epoch_boundary`,
  `projection_epoch` and `ledger_in_request`;
- `prefix_break` and prefix reuse;
- write rejections and repeated reads after a roll-up;
- rating coverage at completion;
- the design outcome against fixed acceptance criteria;
- wall time.

**Primary metric.** Uncached input summed over all runs of an arm, including
failed and interrupted runs, divided by the number of accepted designs. It
must show whether the provider caches the frozen prefix. It must also show
whether the ledger changes how often the model re-reads design state or
re-rates activities.

**Scope of results.** These would be local proof on one machine, not
deployment, production or fabrication evidence.
