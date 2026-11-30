# Onboarding delta — 083D

083D removes repeated static documentation from what the in-app agents
receive, without removing any information. It addresses **A.03/D.02**, which
stay **Parcial**. The contracts below are **Verificado no escopo local** by
offline tests (no model calls). Only serialized bytes are reported. No token,
cost, latency or design-quality change is claimed; that needs the equivalent
A/B comparison described in [AGENT_TOOL_LAYER_042D.md](AGENT_TOOL_LAYER_042D.md).

`agent_onboard` itself is unchanged for every caller except one list entry (see
*Topic list*). External MCP clients, standalone `ark-mcp` and pack-less isolated
part specialists still receive complete guides. Geometric authority,
`expected_revision`, atomic publication and explicit rejections are unchanged.
Nothing here adds a turn or token budget.

## Preloaded packs (A.03)

`agentOnboardingPack(topics)` builds the `ARK_PREBAKED_GUIDE_V1` developer
message. From 083D, for every topic after the first:
- a top-level key is dropped when its serialized value equals the value of the
  same key in an earlier topic of the pack (compared after the existing
  `expected_revision` stripping);
- `topic` is never dropped;
- the existing identity strip for non-overview topics is kept.

This is one generic rule, not a list of keys. It removes, among others,
`geometry_extensions`, `functional_holes`, `prepared_refresh`,
`classification_protocol`, `schematic_protocol`, `drawing_usage`,
`drawing_authorization`, `targeted_reads`, `next_step`, `detail` and
`document_state_included` wherever they repeat an earlier topic.

The pack `authority` states the reading rule: each shared section is given
once, in the first topic that lists it, and applies to every loaded topic; a
later topic lists only sections whose value differs. Topic order and the
`topics[].topic` names are unchanged, so tool activation
(`assistantActiveTools`, `assistantDeferredCatalogue`), the
`already_loaded` receipt for preloaded topics and the 075D content refresh read
the pack as before. The single agent's `interaction` note is unchanged.

**Design brief (A.2).** `design_start` is no longer in any pack topic. Every
in-app route that receives a pack also sends `agentDesignBriefPolicy()` in its
provider instructions:

| Route | Where the policy is sent |
|---|---|
| HTTP `runAssistant` (Responses, ChatGPT plan, Chat Completions, Messages, Ollama) | `instructions`, the leading system message or the Messages `system` blocks |
| Claude Code | `--system-prompt-file` = role preamble + the same `instructions` |
| Grok Build ACP | each `session/prompt` text includes the same `instructions` |
| Team roles (Studio `teamRoleOnboardingPack`, `agent_team.cpp`) | the role's own route above; team roles call `runAssistant` |

The pack authority says so. Guides requested through `agent_onboard` still
contain `design_start`.

**Topic list.** `available_topics` now ends with `commands` in every guide, not
only in overview. `commands` is a valid topic from any guide; with one list the
identity strip loses no entry and on-demand deltas can omit it. This adds
11 bytes to each non-overview guide.

## On-demand guides as a delta (A.03)

`assistantOnboardingDelta083D(tool, args, receipt, pack)` in
`include/ark/assistant_onboarding.hpp` runs where each in-app route receives a
tool result, only when `AssistantConfig::onboardingPack` is non-empty: the HTTP
round loop after `callTool`, `toolCall` in the Claude Code route and the ACP
`tools/call` handler.

**Applies to** a successful `agent_onboard` receipt whose `structuredContent`
has `detail:"guide"`, `document_state_included:false`, no `document`,
`product:"ARK"`, a non-empty `version` and `iteration_code`, and a `topic`
that is not in the pack. It also applies to `agent_onboard` rows of a
`query_batch` receipt when the query count matches, the row's `query_index` and
`tool` match its query, the row's topic is the requested topic, and the query
selects no `fields` or `paths`.

**Omits** a top-level key when:
- its value, after removing `expected_revision` the way the pack does, equals
  that key's value in a pack topic; or
- the key is `design_start` and its value is the policy already in the provider
  instructions.

**Always keeps** `product`, `version`, `iteration_code`, `topic`, `detail`,
`document_state_included` and every `activity*`, `feedback*` and
`pending_feedback*` field, so history projection (`staticGuide` in
`src/assistant_context.hpp`) still retains the guide and the feedback gate still
sees its activity.

**Marker.** Omitted keys are named explicitly. Observed for `containers`
against the single-agent pack:

```json
"shared_sections_omitted":{
  "location":"ARK_PREBAKED_GUIDE_V1 developer message",
  "keys":{"overview":["name","tagline","units","workflow","available_topics","drawing_authorization","classification_protocol","schematic_protocol","component_reuse","boundaries","capabilities","next_step","prepared_refresh","drawing_usage","functional_holes"],"sketch":["targeted_reads"]},
  "provider_instructions":["design_start"],
  "rule":"Each omitted section has the value of that key in the named preloaded topic, or in the provider instructions, and applies to this topic."}
```

The containers delta keeps its identity fields, `tools` and `rules`.

Within a 083D pack a key never holds the same value twice, so each omitted key
names exactly one source topic.

**MCP text.** The text part that mirrored `structuredContent` is rebuilt so it
still equals the new `structuredContent` dump; `compactToolReceipt` then drops
it as before. A `query_batch` row's text and the outer receipt's text are both
rebuilt. A receipt whose text was not that exact duplicate, an error, a live
`full` guide, a preloaded topic, an unidentified build, a `commands` catalogue
result and any other tool are returned byte-identical. Applying the helper twice
changes nothing.

## Measured bytes

Serialized bytes as ARK sends them (C++ `arkjson` dump), measured offline by
`ark-onboarding-delta-083d-tests` on this build. Pack sizes include the
22-byte `ARK_PREBAKED_GUIDE_V1\n` prefix. *Before* is the 082D pack algorithm
rebuilt from the same guides. An earlier measurement that re-serialized the
guides with JavaScript reported 67,606 / 90,498 / 28,470 / 33,843 bytes for the
same 082D packs; the difference comes from number formatting, not content.

| Role pack | Topics | Before | 083D |
|---|---|---:|---:|
| single agent (with `interaction`) | overview, sketch, solids | 67,901 | 54,635 |
| designer | overview, sketch, solids | 67,633 | 54,367 |
| lead | overview, sketch, solids, assembly | 90,553 | 70,742 |
| physics reviewer | overview, physics | 28,481 | 23,272 |
| parametric designer | overview, programs | 33,843 | 32,609 |

On-demand guide `structuredContent` against the single-agent pack (before is
the complete 083D guide):

| Topic | Complete | Delta |
|---|---:|---:|
| containers | 11,023 | 2,338 |
| physics | 12,589 | 3,904 |
| bom | 9,494 | 5,563 |
| programs | 15,512 | 13,685 |
| assembly | 27,257 | 17,070 |
| surfacing | 32,382 | 18,879 |
| automation | 41,466 | 26,182 |

Sum over every guide topic not preloaded (excluding `commands`):

| Role pack | Topics | Complete | Delta |
|---|---:|---:|---:|
| single / designer | 40 | 511,416 | 237,954 |
| lead | 39 | 484,159 | 212,431 |
| physics reviewer | 41 | 554,971 | 272,119 |
| parametric designer | 41 | 552,048 | 280,771 |

In the HTTP route the retained and re-sent `function_call_output` for
`agent_onboard{topic:containers,detail:guide}` was 11,061 bytes without a pack
and 2,376 bytes with the single-agent pack.

These are byte counts of static documentation. Whether a provider charges or
caches them differently, and whether agents behave differently, is not
measured.

## Verification

`ark-onboarding-delta-083d-tests` (`onboarding-delta-083d`):
- **Pack shape**, for the five role packs: topic order unchanged; no key repeats
  an earlier topic's value; no `document`, `design_start` or baked
  `expected_revision`; every pack value exists unchanged in that topic's
  complete guide; every key/value of each preloaded topic's complete guide is in
  that topic or an earlier one, or is an identity key equal to overview's, or is
  `design_start` equal to the instruction policy.
- **Lossless delta**, for each of the five role packs and each of the 44 guide
  topics: preloaded topics and `commands` are byte-identical; otherwise every
  key/value of the complete guide is either kept unchanged or named in the
  marker and equal to the named pack section (after `expected_revision`
  stripping) or to the instruction policy; nothing is invented; identity fields
  are kept; `staticGuide` still accepts the receipt; the MCP text mirrors
  `structuredContent`.
- **Batch rows**: a matching guide row is reduced; a `fields` row, a non-guide
  row and a preloaded-topic row are unchanged; a mismatched query count leaves
  the receipt unchanged.
- **Unchanged cases**: no pack, unreadable pack, other tool, live full guide,
  error, diverging MCP text, unidentified build, preloaded topic, repeated
  application.
- **Instructions**: `openai`, `claude`, `deepseek`, `ollama`, `claude-code` and
  `grok-build` presets carry the design-brief policy in their instructions.
- **Routes**: the HTTP round loop and a Team Orchestrator role return the delta
  to the provider and keep it in history; the same request without a pack
  returns the complete guide.

`assistant-claude-code` and `assistant-acp` add the same route check through
their scripted CLI channels, with and without a pack. `onboarding-current-075d`
and `agent-workflow-033d` now assert the 083D pack shape (shared sections in the
first topic that lists them) instead of a copy in every topic.

## Limits

- The pack uses union semantics: a key absent from a later topic may be either
  shared or absent from that topic's guide. No value is lost; per-topic key
  membership of shared sections is not encoded.
- The identity strip is unchanged. It is lossless for the five role packs. A
  pack that preloaded `transmission` would still drop that topic's own
  `capabilities`; no role preloads it.
- A delta receipt points at the pack of the running build. After an update,
  075D refreshes the pack in a retained conversation, so omitted sections then
  resolve to the current build's static documentation, not the producing
  build's. The receipt's `version` and `iteration_code` identify its build.
- Omitting `design_start` relies on the provider instructions built by
  `assistantRequest`. A future route that sends a pack with different
  instructions must also send the policy, or stop removing it.
- Local, offline proof on one machine. No provider-side, deployment or
  production evidence.
