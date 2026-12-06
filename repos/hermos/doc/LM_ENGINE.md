# HermOS LM engine ("Shiro Engine", working name)

**Status: TARGET v1 (2026-12-05). Not locked; expected to change.**
Nothing here is implemented beyond what ROADMAP_V7 (B-status) already lists: the llama.cpp port
(`ports/llama.port`, `lib/mk/llama.mk`), the `shiro_brain` component and the MyKee local route.

## Survey of existing engines (REA review, 2026-12-05, from public docs and press)

| Engine | What it is | Licence | Relevance |
|---|---|---|---|
| llama.cpp / ggml | C/C++ inference engine; 1.0.0 released 13 Nov 2026 | MIT | Base of most local engines; already ported to Genode for `shiro_brain` |
| Ollama | Daemon + CLI + API; runs GGUF through llama.cpp again since 0.30 (June 2026), plus an MLX engine for Apple silicon | MIT | Model packaging and lifecycle ideas |
| LM Studio | Desktop app on llama.cpp and MLX; `lms` CLI, Core SDK and mlx-engine MIT, app proprietary | Mixed | Runtime management ideas; only the app's behaviour would need clean-room observation |
| Strata | Engine for one 125B MoE model (Qwen3.8-Flash-Next); needs >= 12 GB VRAM and 32 GB RAM; own kernels since 0.2.16 | MIT | Does not fit HermOS hardware as is; determinism, speculative decoding and monitoring ideas |

Licence rule: MIT code may be reused, but HermOS ships every MIT copyright notice (llama.cpp, ggml and
anything else reused) in the image and in the release notes.

## Ideas taken

| From | Idea | HermOS form |
|---|---|---|
| Ollama | One package per model (weights + system prompt + parameters); pull/list/remove; unload when idle | Model manifest in HID with sha256 and RAM/caps quota |
| LM Studio | Engine version separate from the app, list/download/switch/remove | Swappable engine package; update by candidate -> verify -> rollback |
| LM Studio | Idle TTL, speculative decoding, KV-cache checkpoints for long agent sessions | Broker policy; long Hermes sessions |
| Strata | Byte-identical output across engine versions | Deterministic mode, for replay, audit and turning AI answers into deterministic procedures |
| Strata | Small draft model guesses ahead, large model verifies | Speculative decoding: main speed win without a GPU |
| Strata | Monitor page (speed, memory, recent requests) | Monitor cell |
| All | OpenAI/Anthropic-compatible API | Only at the network edge; inside HermOS a Genode session |

## Design

1. **Core:** llama.cpp 1.x, pinned to a release; CPU first. Target hardware (Intel N97, 16 GB RAM):
   about 1-8B parameter models at Q4. GPU (Vulkan over Mesa) later.
2. **One model per cell:** each loaded model is its own Genode component; RAM quota derived from the
   model size; no network, no file-system write. A failing model is killed alone (Kill Mode applies).
3. **Broker** (MyKee router, extended): loads/unloads models, queues requests, per-client quotas, idle
   TTL. Clients get a session capability, never direct access to a model cell.
4. **Model store:** GGUF files + HID manifests; sha256 verified before load. Shiro-Mini
   (`model/shiro-mini` branch) is the first entry.
5. **Deterministic mode:** fixed seed, byte-identical output; required for anything that becomes a
   procedure.
6. **Speculative decoding** with a draft model; then KV-cache checkpoints.
7. **Monitor cell:** tokens/s, RAM per model cell, active and recent requests.
8. **Engine updates:** candidate -> verify provenance/integrity -> rollback point -> stage -> test ->
   activate -> keep or roll back (master prompt, section 8).

## AI gateway: MyKee optional, the convenient default (D-022, target, not locked)

Owner's decision (2026-12-06, replaces the "MyKee only" draft of 2026-12-05): **MyKee is optional.**
It is the easiest way to use LLMs in HermOS, and that convenience is how it helps fund the official
HermOS, not a lock-in.

### Rule

1. **MyKee is the default AI route, never the only one.** A fresh HermOS offers MyKee first (one key,
   all models), and the user can skip it, remove it or replace it at any time.
2. **Other routes are allowed:** the user's own provider key used directly (without MyKee), another
   gateway, or local models only. Settings > AI lists the routes and their order; the user picks.
3. **Local first in every case.** The local Shiro route works without MyKee, without a key and offline.
4. **Same security rules on every route.** Cell levels apply whichever route answers (SECURITY.md 3):
   High never leaves the machine, Medium asks before using a cloud route, Low may use any route.
5. **Apps may bring their own AI endpoint**, but they must declare it in their manifest; the permission
   check (SECURITY.md 5a) shows it as "AI: direct to <host>", next to "AI: via MyKee" when MyKee is set
   up, and the user grants or denies it. AI keys are held only by the AI route cells, never by apps.
6. **Visible.** Settings shows which route answered each request and, where known, what it cost.

### What makes MyKee the convenient choice

* **One step in the installer:** sign in or paste one MyKee key, or skip.
* **One key for all models,** with automatic fallback when a provider is down (exists today:
  MyKee's fallback chain).
* **One bill and one usage view** instead of one account per AI provider.
* **Bring your own key inside MyKee too,** for users who already pay a provider but want MyKee's
  routing, fallback and overview.
* **Works out of the box:** Hermes, Shiro and every cell that asks for "AI" get MyKee without setup.

Funding comes from people choosing MyKee because it is easier, from the official HermOS builds and the
HermOS name. Genode is licensed under the GNU AGPL v3 and HermOS ships with it, so the code can be
forked anyway; a lock would not hold and would cost trust. (Not legal advice; check the licence position
before the first public release.)

### State today

| Part | State |
|---|---|
| MyKee router: route list with fallback chain, local `local://shiro` route first | BUILT |
| MyKee holds the AI key; `hermes_agent` reaches AI only through MyKee's report/ROM pair | BUILT |
| Cloud route chosen by the build: `HERMOS_MYKEE_URL` = MyKee route; else `HERMOS_AI_URL`/`HERMOS_AI_MODEL` = provider used directly (default DeepSeek). The misleading "master-proxy" name is gone | DONE in the run scripts (V10), route logic checked with tclsh; NOT TESTED on Genode. The MyKee service URL does not exist yet |
| Settings > AI (choose, order, remove routes; direct provider keys without MyKee) | TO DO |
| Installer step: MyKee key or skip | TO DO |
| Manifest field for an app's own AI endpoint, shown in the permission check | TO DO |
| Per-request route and cost view | TO DO |
| MyKee in its own network domain (`ai`, 10.0.4.0/24); `hermes_agent` and the browser stay on `downlink` | DONE in `hermos_monolith.run` (V10); NOT TESTED on Genode |

## Not now

MLX (Apple only); Strata's GPU/SSD expert streaming (needs a GPU); Ollama's cloud features; copying any
engine's GUI.

## Order of work (proposal)

Pin llama.cpp 1.x in the port -> model manifest + store with sha256 -> one-model-per-cell with quota ->
broker load/unload/TTL -> deterministic mode -> monitor cell -> speculative decoding -> KV checkpoints ->
swappable engine updates.
