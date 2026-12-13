# HermOS V10 Beta

First build meant for **bare metal**. Contains everything up to V9.03 plus:

- **Live OS with installer**: `HermOS-V10-beta.iso` runs live and changes nothing; installing is an explicit step.
  New: the installer shows what is on the selected disk ("holds 3 partitions: EFI System Partition, ubuntu -
  ALL WILL BE ERASED") before the erase confirmation. Installing erases the whole disk; HermOS has no USB storage
  driver, so on a laptop the listed disks are the computer's own.
- **Look-only variant** for computers that must not change: `HERMOS_NO_INSTALL=1` (`--hermos-allow-install no`)
  makes every SATA/NVMe disk read-only at the driver level; the installer refuses before the first write.
- **Built-in laptop keyboard and touchpad**: Genode's PS/2 driver (i8042) now runs next to USB HID; Genode's
  event_filter merges both. Both come from `pkg/drivers_interactive-pc`, which HermOS already imports.
- Bare-metal guide: `repos/hermos/doc/BARE_METAL.md` (USB stick, firmware settings, checklist, known limits).
- Version label "HermOS V10 Beta (Genode 26.08)"; release files `HermOS-V10-beta.iso` (and `-look-only.iso`).

Checked without a Genode build: `desktop_builder` syntax check against Genode headers (0 errors, same 4 warnings);
partition summary host test (GPT with 5 long names, GPT with an unnamed partition, MBR, blank, installed HermOS disk);
Genode's pci_decode publishes the `ps2` and `acpi` devices the new platform policies name; ps2/event_filter wiring
follows Genode's own `drivers_interactive-pc` configuration.

| V10 check | Status |
|---|---|
| Live ISO boots on bare metal; screen, keyboard, touchpad | NOT TESTED |
| Installer shows existing partitions of the selected disk | NOT TESTED |
| QEMU: install, Reboot Now, installed boot, persistence | NOT TESTED |
| Look-only build: installer refuses, disks unchanged | NOT TESTED |

# HermOS V9.03 Beta

Test build of the V9.02 fixes (no new features). Version label "HermOS V9.03 Beta (Genode 26.08)",
release files `HermOS-V9.03-beta-*`.

## Pre-build tests (29 Nov, cloud workspace, QEMU 9.2.4 TCG, no Genode toolchain)

| Check | Result |
|---|---|
| Forge host test (`tools/shiro-brain/forge_test.cc`) | PASS |
| Installer core host test (`repos/hermos/tools/installer_test`) on a 16 GB blank disk: primary and backup GPT valid, HERMOS-DATA = partition 4, 15360 MiB | PASS |
| `set-grub-gfxpayload.py` on a system image, then installed by the installer core: boots without media at 1920x1080 (was 1280x800), data partition found, `/home` writable | PASS |
| Desktop scene at 1920x1080 / 1280x800 (host scene preview): no smeared edges, taskbar full width; 1536x1024 pixel-identical | PASS |
| `desktop_builder` syntax check against Genode headers | PASS (0 errors, same 4 warnings) |
| Full Genode build, Reboot Now via acpica, new desktop binary on 16:9 | NOT TESTED (needs the laptop build) |

Note: on the installed disk GRUB picks 1920x1080, not 1536x1024 (that GRUB only offers the firmware's mode
list; the live ISO's GRUB can set 1536x1024). With the 16:9 fix the desktop fills either.

## Changes in V9.02 (BUILT, not yet boot-tested end to end)

- **Reboot Now restarts the computer**: the reset request now goes to Genode's acpica (ACPI reset); up to V9.01 it
  went only to the platform driver, which ignores it. Build note: `tool/ports/prepare_port acpica` once.
- **Installed system uses the same screen modes as the live ISO**: the installed disk's GRUB said
  `gfxpayload=auto` (QEMU: 1280x800). The release build now writes the ISO's mode list into it.
- **No smeared screen edges on 16:9 and 16:10 screens**: the wallpaper fills the whole screen and the taskbar spans
  the full width. 3:2 screens (1536x1024) look exactly as before.
- Version label: "HermOS V9.02 Beta (Genode 26.08)".

## V9.01 test in QEMU (29 Nov, release ISO from `iso/V9.01-beta`, sha256 0203a5a6…)

| Check | Result |
|---|---|
| Boot to desktop, no mock-up Cells, version label | PASS |
| Meta+A / pane X hide pane and rail, slim bar restores | PASS |
| Rail System tile (System Cell closed first), Files tile, dimmed tiles | PASS |
| Meta+D hide/show all Cells | PASS |
| Terminal commands and file write | PASS |
| Shiro Brain answer | NOT CONCLUSIVE (prompt received; no answer in 13 min under software emulation on 2 cores) |
| Install blocked without the erase confirmation | PASS |
| Install to 16 GB disk, verified by read-back; GPT incl. backup header | PASS |
| Reboot Now | FAIL (fixed in V9.02, see above) |
| Boot installed disk without ISO | PASS (but 1280x800 with smeared edges; fixed in V9.02) |
| File survives a hard power-off | PASS |

## Changes in V9.01 (BUILT, not yet boot-tested)

- **Right side hides completely**: the navigation rail now leaves the screen together with the Agents & Workers
  pane (X, Agents tile, `Meta+A`); only the slim bar stays to bring both back. Cells get the rail's width too.
- **Hide/show all Cells**: `Meta+D` hides every open Cell and shows the same Cells again.
- **Rail tiles work**: System opens the System Cell, Files opens Files. Network, Devices and Settings have no
  component yet and are drawn dimmed, not clickable.
- **Mock-up Cells off by default**: the invented Hydroponics, Create Worker, Updates and Files-list Cells only
  appear with the build option `--hermos-preview yes`. V8 and V9 showed them in every image.
- **Docs**: Cells are irregular octagons (decision D-020, replaces the six-sided D-006); `DESIGN.md` and
  `FUNCTIONS.md` updated. Version label: "HermOS V9.01 Beta (Genode 26.08)".

Checked without a Genode build: `desktop_builder/main.cc` compiles (syntax check, g++ 13, Genode `master`
headers) with no errors and the same four warnings as V9 Beta.

# HermOS V9 Beta

UEFI/BIOS x86_64 installer ISO for HermOS on Genode 26.08 / NOVA. This is a **beta**: not tested on real
hardware, not for installing onto a computer you care about.

V9 Beta has the same features as V8. What changed is the project around it: one repository, one default
branch, images outside git, and a reproducible build command.

## In this release

| Feature | State |
|---|---|
| HermOS desktop (Cells, command bar, Files, Agents pane, Capability Broker, Kill Mode Meta+K) | as in V8 |
| Shiro Brain: llama.cpp on Genode, answers questions about HermOS offline from a knowledge base of 203 facts | as in V8 |
| Shiro-Mini model (4.2 M parameters): copies its answer from the retrieved facts; 27/40 on unseen questions | as in V8 |
| MyKee router: local `local://shiro` first, cloud routes after (no cloud key in the image) | as in V8 |
| Forge: checks component proposals ("Create a component named stopwatch.") | as in V8 |
| Installer with persistence partition (HERMOS-DATA as the terminal's /home) | as in V8 |
| Version shown in the System window: "HermOS V9 Beta (Genode 26.08)" | new |

## Not in this release

- Reasoning: the model picks and copies facts. It can pick a wrong fact; a question the facts do not cover may
  get a loosely related one.
- Storing or approving generated components (no Vault, no approval step, no REA Cell UI).
- Hermes Director, workers and procedures in the image; approval and audit log.
- A HermOS boot screen. Testing on real hardware.

## Repository changes

- HermOS-Home-Pro is the only repository. HermOS-V4beta, hermos5 and HermOS-Private are fully contained in it;
  the HermOS-Server history is kept as `archive/hermos-server`, and its design documents are in `docs/server/`.
- `main` is the default branch and follows the newest release line. Old branches are archived as `archive/*` tags.
- ISO images are attached to releases instead of committed. Python bytecode is no longer committed.
- `tools/build-hermos-v9-beta.sh` builds the release files and records the exact commit, Genode tree and model
  checksum in `BUILD-INFO.txt`.

## Test evidence

<!-- Fill in from the laptop run before publishing. Do not publish with these lines empty. -->

| Check | Status | Evidence |
|---|---|---|
| Build (`tools/build-hermos-v9-beta.sh`) | NOT TESTED | |
| ISO boots to the desktop in QEMU (UEFI) | NOT TESTED | |
| System window shows "HermOS V9.03 Beta" | NOT TESTED | |
| Reboot Now restarts the VM (installer complete screen) | NOT TESTED | |
| Installed disk boots in the ISO's screen mode, no smeared edges | NOT TESTED | |
| `Meta+A` / pane X hides pane **and** rail; slim bar brings both back | NOT TESTED | |
| `Meta+D` hides all Cells, second press shows them again | NOT TESTED | |
| Rail: System and Files tiles open their Cells; Network/Devices/Settings dimmed | NOT TESTED | |
| No mock-up Cells without `--hermos-preview yes` | NOT TESTED | |
| Shiro Brain answers "What does Meta+K do?" | NOT TESTED | |
| Install to a blank 16 GB target image, reboot from it | NOT TESTED | |
| Real hardware | NOT TESTED | |

## Checksums

See `SHA256SUMS` attached to this release.
