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

## AI gateway: MyKee only (D-022, target, not locked)

Owner's decision (2026-12-05): **every use of an LLM in HermOS goes through MyKee**, local or remote,
so that the official HermOS can be funded through MyKee.

### Rule

1. **MyKee is the only AI provider.** No cell talks to an LLM directly. A cell that wants AI declares
   "AI access" in its manifest; the only route that can satisfy it is a session to MyKee.
2. **Local models too.** Model cells (Shiro Engine) accept sessions only from MyKee; MyKee's
   `local://` route stays first, so local AI keeps working offline and costs nothing per request.
3. **Only MyKee reaches AI services on the network.** MyKee gets its own network domain on the
   `nic_router`; it alone holds the MyKee key and speaks TLS to the AI routes (as today).
4. **Bring your own key goes through MyKee too** (BYOK route), so users are never forced to pay twice
   and every request is still counted and metered by MyKee.
5. **The Capability Broker refuses** a cell whose manifest asks for its own LLM endpoint or bundles an
   AI key; the permission check (SECURITY.md 5a) shows "AI: via MyKee" for every AI permission.
6. **Visible, not hidden.** Settings shows which MyKee route answered and what it costs; the master
   prompt's "observable" rule applies.

### What this can and cannot enforce (honest limits)

* **Enforceable by Genode routing:** the AI session (only MyKee provides it), model cells (only MyKee
  may connect), the key (only MyKee holds it), HermOS's own components (Hermes, Shiro, Forge).
* **Not fully enforceable technically:** a cell that is granted general network access could call an AI
  web API itself over HTTPS; `nic_router` filters by IP address, not by host name, and AI services share
  cloud IPs with everything else. Mitigations: grant network only when needed (permission check), give
  networked cells a HermOS DNS resolver that refuses known AI API host names, and enforce rule 5 in the
  Capability Broker and in the HermOS cell store.
* **Websites stay open:** a person using an AI chat website in the browser is not blocked. The rule is
  about apps and the OS, not about what people may visit.
* **Licence:** Genode is licensed under the GNU AGPL v3, and HermOS ships with Genode, so anyone may
  study, change and redistribute the code, including removing this rule in their own build. Funding
  therefore rests on the **official HermOS builds, the HermOS name and the MyKee service**, not on a
  technical lock. (Not legal advice; check the licence position before the first public release.)

### State today

| Part | State |
|---|---|
| MyKee is the only component holding the AI key and speaking TLS to AI routes | BUILT (run script) |
| MyKee `local://shiro` route before cloud routes | BUILT |
| `hermes_agent` reaches AI only through MyKee's report/ROM pair | BUILT |
| `hermes_agent` and the browser still get a `Nic` session on the same `downlink` domain as MyKee | TO CHANGE: own domains; Hermes keeps only what its status page needs |
| The "master-proxy" route points straight at `api.deepseek.com` | TO CHANGE: must point at the MyKee service for funding/metering |
| AI as a Genode session served only by MyKee; model cells accept only MyKee | TO DO |
| Capability Broker rule 5, DNS resolver for networked cells, Settings cost view | TO DO |

## Not now

MLX (Apple only); Strata's GPU/SSD expert streaming (needs a GPU); Ollama's cloud features; copying any
engine's GUI.

## Order of work (proposal)

Pin llama.cpp 1.x in the port -> model manifest + store with sha256 -> one-model-per-cell with quota ->
broker load/unload/TTL -> deterministic mode -> monitor cell -> speculative decoding -> KV checkpoints ->
swappable engine updates.
