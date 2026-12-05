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

## Not now

MLX (Apple only); Strata's GPU/SSD expert streaming (needs a GPU); Ollama's cloud features; copying any
engine's GUI.

## Order of work (proposal)

Pin llama.cpp 1.x in the port -> model manifest + store with sha256 -> one-model-per-cell with quota ->
broker load/unload/TTL -> deterministic mode -> monitor cell -> speculative decoding -> KV checkpoints ->
swappable engine updates.
