# HermOS security: cell levels, no passwords, AI under the same rules

**Status: TARGET v1 (2026-12-05). Not locked; expected to change.** Decision D-021.
Section 7 lists what is built today; everything else is design only.

## 1. Principles

* **Least authority.** A cell gets only the capabilities its task needs; Genode routing enforces it.
* **The human authorises; nothing authorises itself.** No component and no AI can approve its own action.
* **No memorised secrets in daily use.** No passwords or PINs to remember; something you have (a
  security key), later something you are (fingerprint), and the machine itself (TPM).
* **One task, one cell, then gone** (founding idea, master prompt section 7):
  create -> configure -> grant minimal capabilities -> execute/observe -> report -> revoke -> destroy.
* **Honest status.** The UI shows only security state the system really enforces (D-008).

## 2. Cell security levels

Every cell has a level. The user chooses it per cell; HermOS proposes a default per cell type, so a new
user decides nothing at first.

| Level | To open / use the cell | Stays unlocked | Default for (examples) |
|---|---|---|---|
| **Low** | Nothing beyond the machine being unlocked (TPM disk unlock) | While logged in | Calculator, weather, music, notes, browser |
| **Medium** | One touch of the security key (fingerprint once supported) | Until screen lock or a set time | Mail, files, photos, chat |
| **High** | Key touch every time it opens; second factor for sensitive actions | Locks when left or after minutes | Banking, secrets vault, health documents, Hermes permissions |

Rules:

1. **System floors.** Settings, the installer, granting Hermes new permissions and disk-wide actions can
   never be set below Medium.
2. **Lowering costs more than raising.** Raising needs no check; lowering needs the current level's
   check.
3. **Data follows the level.** Each Medium/High cell's data is encrypted with its own key. A lower cell
   has no route to it; copying data down a level needs the user's approval.
4. **Visible and unforgeable.** The level is drawn on the cell's title bar (one to three marks) by the
   system compositor, never by the app.

## 3. AI under the same levels

| Cell level | Which AI may see its data | What AI may do | May data leave the machine |
|---|---|---|---|
| **Low** | Local Shiro or a cloud model (MyKee routes) | Read and act on its own | Yes |
| **Medium** | Local; cloud only with approval per session | Read; act after one approval per session | Only with approval |
| **High** | Local only | Suggest only; every action needs a key touch | Never |

Rules:

1. **High-water mark.** An AI session takes the highest level it has touched, until it ends. After
   reading a High cell it cannot use a cloud route or write to a lower cell without approval.
2. **Inform, never authorise.** Content from a lower cell (a web page, a mail) may inform the AI but can
   never authorise an action in a higher cell. Defends against prompt injection.
3. **AI drafts, procedures run.** For High work the AI may draft a deterministic procedure once; the user
   approves it at High; afterwards it runs without any AI call (master prompt section 2).
4. **One task, one cell.** Each AI task at Medium or High runs in a fresh worker cell at that level and is
   destroyed when done, so nothing it read survives into the next task. Its result is the only output and
   carries the cell's level.
5. **Ending is enforced by the parent.** A worker ends itself when done; its parent also removes it,
   reclaims its RAM/capability quota and logs the end, and kills it when its budget (time, RAM) runs out.

## 4. No passwords

| Job a password used to do | HermOS replacement | Notes |
|---|---|---|
| Unlock the encrypted disk at boot | Key sealed to the TPM: unlocks only on this machine with an untouched HermOS | Needs a TPM driver (Genode has none today) |
| Unlock the session / a Medium or High cell | FIDO2 security key over USB (touch) | Realistic first: Genode has a USB stack |
| Same, later | Fingerprint reader; phone as key | Needs per-sensor drivers; phone needs Bluetooth |
| Approve a meaningful action | Trusted approval cell + key touch | See section 5 |

Day to day it stays quiet: on the owner's machine with the key present, Low cells never ask; checks come
only for Medium/High cells, meaningful actions, after reboot or long inactivity.

## 5. Approval cell

A small, separate, trusted component. It alone can show approval prompts in a reserved area that no app
or AI can draw over. It shows exactly what will happen (the action, the cell, its level, the data
involved) and takes the key touch. An approval is a **capability grant**, scoped to that action and
revoked afterwards. Every approval and denial is written to an audit log.

## 5a. Permission check when a cell is created

Every new cell triggers a permission check, shown by the approval cell (section 5), before it gets any
capability. This applies to cells the user installs, cells Hermes or Shiro generates, and cells that
arrive with an update.

The prompt shows, from the cell's manifest (Capability Broker):

* who made it (user, Hermes/Shiro, signed package) and whether its manifest validated;
* every capability it asks for, in plain words: network, files (which), devices (camera, microphone,
  USB), AI access (local / cloud), other cells it wants to talk to;
* the proposed security level and its RAM/caps budget.

The user can grant or deny **each permission separately**, change the level, or refuse the cell. A cell
starts only with what was granted; anything denied is simply not routed. A cell that cannot work without
a denied permission says so instead of failing silently.

Rules:

1. **Nothing before the check.** No cell runs before its permissions are granted; denying all means it
   is not started.
2. **New permission, new check.** If an update or a running cell asks for more than was granted, the
   check appears again, showing only what is new. Removing permissions never needs a check.
3. **AI-made cells are checked like any other**, and are proposed at least at Medium until reviewed.
4. **No prompt floods.** One-task worker cells (section 3, rule 4) are not checked one by one: they may
   only use profiles from the Director's allowlist (D-019), and the user's approval of the task covers
   the workers it spawns at that level. A worker that needs anything outside its profile triggers a check.
5. **Reviewable later.** Settings lists every cell with its granted permissions and level; any
   permission can be revoked there at any time.

## 6. Recovery

Losing the key, a dead laptop or a TPM reset must never lock the owner out for good:

* a **second security key**, kept at home;
* a **printed recovery code**, stored like a passport, never typed in daily use;
* optional for High cells and families: a **trusted second person** who confirms a reset.

## 7. Status (2026-12-05)

| Part | State |
|---|---|
| Component isolation, capability routing, RAM/caps quotas | BUILT (Genode) |
| Capability Broker: app manifests validated before launch | BUILT (FUNCTIONS.md) |
| Kill Mode (Meta+K) | BUILT |
| Hermes Director worker sandbox: allowlisted worker, caps {LOG,Timer,Hermes}, teardown on command | BUILT (D-017..D-019) |
| MyKee router: local Shiro route before cloud routes | BUILT |
| Encrypted storage base (Genode tresor / file_vault) | EXISTS in Genode, not used by HermOS yet |
| Cell levels, level marks, floors | TO DO |
| AI level rules, high-water mark | TO DO |
| Worker ends itself after its job; budget timeout; result carries level | TO DO |
| Approval cell, audit log | TO DO |
| Permission check on cell creation (per-permission grant, re-check on new permissions) | TO DO |
| FIDO2 security key | TO DO |
| Per-cell encryption keys | TO DO |
| TPM disk unlock | TO DO (needs a TPM driver) |
| Fingerprint, phone as key | LATER |
| Recovery (second key, recovery code) | TO DO |

## 8. Order of work (proposal)

Level field in cell manifests + system floors -> level marks drawn by the compositor -> approval cell
(confirm with keyboard first, key touch later) -> permission check on cell creation -> worker self-end + parent budget -> AI level rules in
MyKee/Hermes -> FIDO2 key -> per-cell keys on tresor -> recovery -> TPM.
