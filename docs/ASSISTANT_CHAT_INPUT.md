# Assistant chat input (#72)

Scope **D.02/D.04/F.03 — Parcial**. Four composer inputs in the Studio
assistant dock, requested in CenturyMesh/Ark#72: pasted images for discussion,
several objects for the agent, a voice prompt and a first-run connector choice.
Nothing here sends a message by itself: the user reviews the composer and
presses Send (or Queue). The iteration identity is assigned when this work is
prepared for distribution; `release.json` is unchanged.

## 1. Pasted and dropped images

- **Sources.** Ctrl+V, Shift+Insert or the message box's Paste, and file drops
  on the Studio window. The clipboard offers, in this order: text (the ordinary
  text paste, no image is attached), copied image files (PNG, JPEG, BMP, GIF,
  TIFF, WebP when Windows has the codec), a `PNG` clipboard image, or a bitmap
  (`CF_DIBV5`/`CF_DIB`, decoded by WIC as a BMP file).
- **Bounds.** A clipboard image, or a file above the bounds, is decoded locally,
  scaled to a long side of at most 1568 px and encoded within 1 MiB: PNG when it
  fits, else JPEG (quality 0.88), else three quarters smaller until one fits. A
  PNG/JPEG file already within the bounds keeps its bytes. One message carries at
  most 32 images and 6 MiB of image base64 (`assistantMessageImageBytes`); the
  connector's own request bound still applies at Send.
- **Intent.** The first image pasted or dropped into an empty composer selects
  **Discuss**: the images are conversation context. The card offers Discuss,
  Inspire and Image to CAD; files chosen with the attach button start in an
  authoring intent as before. The Discuss label is
  `[ARK user image | mode: Discuss]` and tells the agent that a shared image is
  the user's reference, never geometry authority, and that it authors or edits
  from it only when the user asks.
- **Connectors.** The image travels as each protocol's own image block:
  Responses `input_image` (data URL), Chat Completions `image_url`, Messages
  `image` with a base64 source, the ChatGPT plan route, and Claude Code
  stream-json image blocks (047D). A connector without image input (Grok Build,
  a text-only local model) is named in red on the image card, and Send refuses
  with a message while the composer keeps the text and images. Pixels are never
  dropped or replaced by a filename.
- **Context cycle (090B).** Discuss images are bounded like viewport snapshots:
  they count toward `kContextCycleSnapshotImages`, and from a compaction on only
  the two latest image items keep pixels. Warm prompts stay append-only byte for
  byte; host history drops older pixels when the next run starts. An omitted
  discussion image keeps its label and text and gets the note *"Earlier image
  the user shared … ask the user to share it again if its appearance is still
  needed"*, which the cycle anchors ignore like the snapshot note. Inspire and
  Image to CAD references keep their pixels, as before.

## 2. Several objects for the agent

- Select several bodies with Ctrl-click (faces, edges, curves and mesh patches
  with Ctrl or Shift in their pick modes), then press **+ Selection** on the
  message label row or **Add selection to chat** in a body's context menu.
- Each object becomes a removable chip above the message (two rows; the last
  cell summarizes the rest and clears them). At most 24 objects per message;
  the same object is not added twice.
- At Send every chip is checked against the current drawing: a deleted object,
  a removed occurrence or sketch, or one from a previous drawing turns red and
  blocks the send until it is removed. Nothing is sent meanwhile.
- The message carries one block, schema `ark.chat-references.v1`: the current
  revision and, per object, `kind`, `feature_id`, `node_id`/`copy` for an
  occurrence, the persistent `reference` name for a face or edge, `sketch` for a
  curve, bounded mesh triangle/vertex ids with the mesh topology fingerprint,
  a label and `added_at_revision`. It is identity only: the agent reads geometry
  with `object_context` or `native_inspect` and writes with `expected_revision`.
  The conversation row shows `[Objects: …]`. Chips are consumed by a successful
  Send or Queue.
- **Ask Agent about this object** (one target with its `object_context`) is
  unchanged.

## 3. Voice prompt

- The microphone button beside Attach records; a red button, a pulsing dot,
  the elapsed time and **Stop** / **Discard** show the recording. Stop puts the
  text at the caret in the message box (Ctrl+Z undoes it); Discard drops the
  recording. Recording stops itself after 120 s.
- No engine is chosen until the user chooses one in **Voice input**
  (first click on the microphone, or Account > Voice input):
  - **Windows recognizer (offline)**: SAPI 5.4 in-process dictation of the
    installed Windows speech recognizer. Without one, the microphone says how to
    add a speech language and records nothing; it never switches engine.
  - **Connector transcription (sends audio)**: needs the box *Allow sending
    audio there* for the exact host shown; a different host asks again. The
    route is the connector's own OpenAI-compatible API base (OpenAI or custom,
    API key, Responses or Chat Completions) plus `/audio/transcriptions`, or
    otherwise the OpenAI API with the OpenAI key saved in ARK or
    `OPENAI_API_KEY`. The ChatGPT plan login, Claude and CLI connectors are
    never used for audio. The recording (16 kHz mono 16-bit WAV) is posted once
    on Stop as multipart with `model` (default `gpt-4o-mini-transcribe`),
    `response_format=json` and the optional ISO-639-1 `language`; HTTPS, or
    unauthenticated loopback HTTP; no redirects or cookies; error bodies are
    not shown. The transcript is trimmed and bounded to the composer's 12000
    characters.
- The preference is saved in the UI settings as `voice_input`
  (`engine`, `model`, `language`, `consent_host`).
- Dependencies: Windows SAPI and winmm, part of Windows. No third-party library,
  model download or paid service is added.

## 4. First-run connector choice

While no connector is ready (no model chosen, or a ChatGPT plan without a
model) and the user has not sent a message, the dock shows **Connect an AI to
start** in place of the empty conversation:

| Button | One line | Next step |
| --- | --- | --- |
| OpenAI / ChatGPT | Use your ChatGPT plan, no API key. | Browser sign-in, then pick a model (the button follows: *Enable ChatGPT plan*, *Choose ChatGPT model*). |
| Claude | Claude Code with your Claude account. | ARK checks the `claude` CLI and its sign-in without inference; when the CLI is missing it says how to install it and leaves the connector unchanged. |
| API key | OpenAI, Anthropic, xAI, DeepSeek or a compatible endpoint, paid per use. | Provider, model and key (saved encrypted for this Windows user). |
| Local model (Ollama) | Free and offline when the PC can run it. | Local model settings. |

The account button reads *Connect an AI* until a model is set. Choosing a route
starts no inference. The dock is open by default on first start.

## Evidence (local Windows, offline)

Release build with the prepared OCCT SDK and `ARK_TEST_STUDIO_LIVE=ON`: the
full CTest suite passed, 341 of 341 tests (225 non-Studio, 116 Studio).
`studio-chat-dock-ui` now sets an offline connector, because without one an
empty dock shows the connector choice instead of the conversation it checks.

- `assistant-chat-input` (94 checks): Discuss message, label and bound; the same discussion
  message through openai, grok, claude, claude-chat, deepseek, ollama, opencode
  and custom request shapes plus the ChatGPT plan envelope; explicit refusal
  without image input; five-prompt context cycle (warm append-only, two images
  at each compaction, host pixels 1, 2, 3, 4, 2 against 1, 2, 3, 4, 5 for
  Inspire); prune and omission note; the references block; WAV, transcription
  route, multipart and transcript bounds.
- `studio-chat-composer-ui` (1440×900) and `studio-chat-composer-ui-compact`
  (1366×800): connector choice layout, a missing and a present Claude CLI, the
  API key dialog; two bodies by Ctrl-click, duplicate, removal, the context menu,
  the provider request and a deleted object blocking Send; a 2400×1200 bitmap
  pasted as a 1568×784 Discuss image, text paste left alone, a copied file, Ctrl+V,
  the Grok Build refusal, the provider request and a drop; voice without a local
  recognizer, consent required, a 1 s recording posted once to a loopback route
  and the transcript in the composer with nothing sent, Discard, and consent
  asked again for a new host. Captures of each composer state were inspected.
- Not verified: a real microphone, SAPI recognition (the verification PC has no
  Windows speech recognizer), a real transcription provider, real providers
  receiving pasted images, the system clipboard itself (the test environment
  has no input desktop; the paste path reads through a seam from the same
  decoder), and dragging images out of a browser (only file drops are handled).
