# The HermOS system agent (Hermes core)

**Status: TARGET v1 (2026-12-06). Not locked; expected to change.** Decision D-023.

## Today (honest)

| Part | What it does | Agent? |
|---|---|---|
| `hermes_agent_cpp` | Passes the user's question to MyKee, shows the answer | Chat only: it cannot act |
| `hermes_director` | Starts/stops allowlisted workers in a sandbox ({LOG, Timer, Hermes}) | Lifecycle only |
| Shiro-Mini (16.8 MB GGUF) + BM25 retrieval | Answers from HermOS docs | Too small to plan or call tools reliably |

## Decision

Hermes core is a **small native C++ Genode component** (owner's decision, 2026-12-06). Existing agent
frameworks (mostly Python) are studied for ideas, not ported. Hermes is the first agent, not the
definition of the OS: the tool interface stays open (agent-neutral, master prompt section 2).

## Design

1. **The AI plans, executors act.** The model turns an intent into a structured plan (a list of
   actions with arguments). Small deterministic executors carry it out. Same planner/executor split as
   the installer: a wrong plan cannot do anything by itself.
2. **Tools come from cell manifests.** Each cell manifest gains an `actions` list (name, arguments,
   effect: read | change | delete, level). The agent can call only listed actions, through the cell's
   session, at the cell's security level. A new cell brings new abilities automatically.
3. **Approval by level** (SECURITY.md): Low acts directly; Medium asks once per session; High needs
   a key touch per action; any `delete` needs approval. The approval cell shows the exact plan.
4. **Procedures first, AI second.** A plan the user approves can be saved as a deterministic
   procedure ("every night back up Documents") and later runs without an AI call. The model is asked
   only when no procedure fits or a procedure cannot proceed.
5. **Three model tiers**, all through MyKee or local routes (D-022):
   tiny local (Shiro: intent recognition and routing, instant) ->
   mid-size local, about 1-4B parameters with tool calling (private Medium/High data, on the machine) ->
   cloud, optional (heavy reasoning, Low data only). The concrete mid-size model is chosen by measuring
   on the N97, not in advance.
6. **One task, one worker cell** (founding idea): each Medium/High task runs in a fresh worker at that
   level, destroyed afterwards; the high-water-mark rule applies.
7. **Observable and reversible.** Every step goes to the audit log in plain words; executors provide an
   undo where the action allows it (copy -> remove copy; move -> move back; settings -> previous value).
8. **Open tool interface.** The action lists and plan format are documented, so other agents can use
   them; an MCP-compatible bridge is possible later.

## Plan format (first version)

```
+ plan | intent: "copy March photos to the USB stick" | level: medium
  + action | cell: files | name: list    | path: /pictures | filter: 2026-03
  + action | cell: files | name: copy    | from: $1 | to: /usb/photos
  + check  | cell: files | name: exists  | path: /usb/photos | count: $1
```

HID, like every HermOS config. `$1` refers to an earlier action's result. Unknown cells or actions make
the whole plan invalid before anything runs.

## First steps

1. `actions` in the manifest schema (`include/hermos_manifest/manifest.h`) + validation + host tests.
2. Action lists for two cells: Files (list, open, copy, move, mkdir; delete with approval) and Settings
   (brightness, volume, Wi-Fi on/off, show info).
3. Plan parser + validator + executor path for those two, with the audit log; keyboard approval first.
4. Hermes core: intent -> Shiro routing -> plan (from a procedure, else from the model) -> approval ->
   executors -> result in the agent panel.
5. Measure candidate mid-size models on the N97; pick one.
6. Procedures store; then workers per task.

## Status

Everything in this document is TO DO except the parts listed under "Today".
