# HermOS V10 Beta: QEMU test results (2026-12-06)

ISO: branch `iso/V10-beta`, `HermOS-V10-beta.iso` (85,157,888 bytes, `sha256sum -c SHA256SUMS`: OK).
Built by GitHub Actions run 47714222665 from commit 276561e, Genode tag 26.08 (d18ee9e), tool chain
25.05 (genode-x86-gcc 14.2.0), Shiro-Mini model sha256 01c1d94b..., hardware cell on, no AI URL.

Test: QEMU 9.2.4 TCG (no KVM), q35, edk2 UEFI, 2 vCPUs, 2 GiB, fresh 16 GB target disk.
Scripts: full_test.py (live, install, Reboot Now, installed disk) + two short live sessions.
This is emulation, not bare metal.

| Check | Status | Evidence |
|---|---|---|
| Live ISO boots to the desktop | PASS | 1536x1024 after 69 s |
| acpica starts | PASS | serial log |
| Hardware cell runs and reports | PASS | `hardware: 4 working, 2 found, 0 without a HermOS driver`; report in report_rom |
| System > Hardware page | PASS | lists QEMU graphics, USB 3 controller, 2 SATA controllers, USB tablet, USB keyboard with states |
| Meta+D hide/show | PASS | serial log |
| Install refused without confirmation | PASS | no install started |
| Install + read-back verification | PASS | "HermOS installation complete ... Installed and verified" |
| Reboot Now restarts the machine | PASS | QMP RESET (guest-reset), `<system state="reset"/>` |
| Installed disk boots without the ISO | PASS | desktop from the 16 GB disk |
| Installed system screen mode | PASS | 1920x1080 (was 1280x800 before the gfxpayload fix) |
| Data partition found | PASS | serial log |
| Shiro Brain answers | NOT TESTED (too slow in emulation) | model loads ("Shiro Brain: model ready, context 2048, 2 threads"); no answer within 5 minutes under TCG; Hermes shows "Waiting for an answer..." |
| Terminal / file survives power-off | FAIL (test could not run) | Terminal window opens, but bash never starts (init state `incomplete`), so no prompt; persistence not checked. To investigate. |

Not tested: bare metal, PS/2 on real hardware, Wi-Fi/Bluetooth (no drivers), partition warning with an
existing partitioned disk.

## 2026-12-07: USB stick fix

The first upload had no partition table, so balenaEtcher refused it ("no valid partition table") and it
could not boot from a USB stick (QEMU had booted it as a CD only). The ISO on `iso/V10-beta` is now the
same files rebuilt as a hybrid image (GPT + protective MBR, EFI System partition), sha256
1574cea9f0f558cccf3efb4353ee1ae322417d47f47be6c1a6e7f16c70f66b7f.

| Check | Status | Evidence |
|---|---|---|
| Partition table | PASS | GPT: ISO data 80.9M, EFI System 8M |
| Boots under UEFI written raw to a disk (as on a USB stick) | PASS | QEMU: desktop after 33 s |
| Still boots as a CD | PASS | QEMU: desktop after 54 s |
| Writing with balenaEtcher / booting a real USB stick | NOT TESTED | needs the user's machine |

`tools/iso/make-hybrid-iso.sh` now builds this layout.

## 2026-12-07: V10.1 (mouse) and V10.2 (drawing speed)

Bare-metal report from the owner: the mouse looked bad and the desktop responded very slowly.

| Build | Branch | sha256 (ISO) | QEMU result |
|---|---|---|---|
| V10.1: pointer-only fast path, antialiased arrow cursor | `iso/V10.1-beta` | see SHA256SUMS there | PASS: boots from a raw-disk (USB-style) image in 18 s; cursor drawn and moves without leftovers |
| V10.2: wallpaper cache, 1-Lipschitz skipping in fill/stroke/glow, no per-second redraw | `iso/V10.2-beta` | 1d9c7aed7570ab311ce9e5a276eda457f9b9903d391093c29c93c7861b313d00 | PASS: boots from a raw-disk image in 18 s; desktop identical; System > Hardware works; hardware cell reports |

Measured on the host with the real scene code at 1920x1080: base layer 88 ms -> 34 ms per change; output
pixel-identical. Speed on the N97 itself: NOT TESTED (needs the owner's laptop).

## V10.4 / V10.5 (2026-12-09), QEMU only (TCG, 2 CPUs, no network card)

ISO: `iso/V10.5-beta`, sha256 `f536f63b85fdadb761d28a43bbbe28397b58b1f421ec65fe3c59d1ae6540ffce` (CI run 48365153239).

| Check | Status | Evidence |
|---|---|---|
| hermes_agent and mykee_router start | PASS | V10.4 trace: `construct` never reached with lwIP/DHCP and no network. V10.5 (no network stack in the local AI path): "hermes: construct", "MyKee router ready (1 routes)" |
| Shiro answers a prompt end to end | PASS (path) | "hello" -> hermes -> mykee -> shiro_brain -> answer after 100 s under TCG -> "Hermes AI" panel on screen. Answer quality: poor (tiny model) |
| Desktop survives a missing picture | NOT TESTED | code path only; V10.3 on the N97 fell back to the legacy renderer (photos) |
| Agents panel lists a running app once | PASS | Terminal / Files only under Active while running (screenshots v104-disk1-21, v105-cells-82) |
| 2nd app Cell does not cover the 1st | PASS | Files opens at the right edge, Terminal title and prompt visible (v105-cells-82) |
| Wallpaper | PASS | clean dawn-lake image, no mirrored half (preview + QEMU) |
| Installer readability | PASS | opaque glass, larger text, no invented MyKee key (v104-live-10) |
| Install, Reboot Now, installed boot, Terminal, data partition | PASS | full_test v104 |
| Install to NVMe and boot from it | PASS | QEMU nvme: storage line "QEMU NVMe Ctrl, 16 GB, data 15 GB" (V10.3) |
| Hardware page, more than 12 devices | PASS (preview) | two columns, host preview with the N97's 14 devices |
| Bare metal (N97) | NOT TESTED | |

## V10.6 (2026-12-10), QEMU only (TCG, OVMF)

ISO: `iso/V10.6-beta-ci` (CI run 48649092354, commit a8927dd), sha256 `3391458bc627f877e5a40d0f571c3d2c889e6deae79fdf85e79c85a81fdb8918`. (`iso/V10.6-beta` holds an earlier build of the same day, without the menu redraw fix and the margin fix; the session could not delete that branch.)

| Check | Status | Evidence |
|---|---|---|
| System Cell: all ten menu entries open their page | PASS | Storage, Network, Displays, Security and About clicked in a normal-size Cell (shots v106-menus-p0..p4); cause of the V10.5 failure: sys_page was missing from the scene-state hash |
| Cells opaque | PASS | no desktop text through the System Cell |
| App Cells: background reaches the octagon, no text smear | PASS | Terminal (v106b-disk2-22) |
| Install alongside (free space) on a Windows-like disk | PASS | first V10.6 build (same installer code); partitions 1-4, the MBR and entries 1-4 byte-identical (sha256); read-back verified |
| Firmware default afterwards | PASS (expected) | still starts the stand-in Windows |
| HermOS from its own boot partition: GRUB menu (HermOS, Windows Boot Manager), HermOS boots, data partition entry 7, Terminal | PASS | v106-al-boot, v106-fw2-04 |
| Whole-disk install, Reboot Now, installed boot, data partition, file survives power-off | PASS | full_test v106b |
| Legacy BIOS boot of a HermOS disk with the new boot config | PASS | SeaBIOS reaches NOVA (grubtest) |
| Install speed on the N97 | NOT TESTED | host: 248,186 -> 4,826 write requests for a 470 GB data partition |
| Bare metal | NOT TESTED | |

## V10.7 (2026-12-11): DOES NOT BOOT, do not use

Release `V10.7-beta` (sha256 271c8ab7...): in QEMU (OVMF, 4 GiB) GRUB loads the 1 GB boot image, then
Bender stops with "no memory for relocation found" and the machine resets. Cause: the Shiro model
(Qwen2.5-0.5B, ~400 MB) was in the boot image twice (live session + the system image inside it).
Fixed for V10.8: the model is only in the system image (installed HermOS); the live session answers
"Shiro runs on the installed HermOS".
