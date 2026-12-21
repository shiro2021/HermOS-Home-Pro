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

## V10.8 - V10.10 (2026-12-11), QEMU (TCG, OVMF, 4 GiB) and host

ISO: release `V10.10-beta`, https://github.com/shiro2021/HermOS-Home-Pro/releases/download/V10.10-beta/HermOS-V10-beta.iso,
sha256 `fe3a63604a4376255dff385dd7b76eedd4c9e3c9399ec501fabce0bb6d6c3017` (541 MB).

| Check | Status | Evidence |
|---|---|---|
| Live ISO boots (model no longer in the live image) | PASS | V10.8/V10.9: 185-190 s incl. GRUB under TCG |
| Live Shiro answers at once that it runs on the installed system | PASS | V10.9 |
| Whole-disk install with read-back verification | PASS | V10.9 (about 60 min under TCG for the 520 MB system image) |
| System partition reserve | PASS | GENODE 3072 MiB |
| Installed system boots; Shiro Brain loads Qwen2.5-0.5B ("model ready") | PASS | V10.9 (V10.8: shiro_brain asked init for 615 MB more and hung; RAM now 2x model + 1 GiB) |
| Shiro answers within the 15-min router timeout | NOT TESTED in QEMU | TCG runs the model too slowly (the request reached shiro_brain); expected ~1 min on the N97 |
| Answer quality (exact model from the system image, sha256 74a4da8c..., native llama.cpp, greedy, V10.10 prompt) | PARTIAL | updating: correct (USB stick, "Update HermOS"); no Linux commands any more; still invents some features (0.5B model) |
| Update from a newer stick (V10.9 installed -> V10.10), read-back verified | PASS | 2116 s under TCG; setup offers "Update HermOS - keep your files" by default |
| Updated system boots; file written before the update is still there | PASS | `cat /home/note.txt` -> kept-across-update (v1010-after-31-note) |
| Host: update keeps the data partition and GPT byte-identical; refuses a pre-V10.7 install whose system partition is too small (disk unchanged) | PASS | installer_test |
| Bare metal | NOT TESTED | |

## V10.11 - V10.13 (2026-12-13): network, Sculpt OS way

QEMU (TCG, OVMF, 4 GiB) with an e1000 on a socket netdev and a small DHCP/ARP responder
(/home/claude/test/fake_lan.py; this QEMU build has no slirp). Test: /home/claude/test/net_test.py.

| Check | Status | Evidence |
|---|---|---|
| V10.11 build (wifi, pc_wifi, usb_net, firmware tar 31.8 MB) | PASS | CI run 49119022742 |
| Wired DHCP through nic_router uplink | PASS | serial: `[uplink] dynamic IP config: interface 10.0.2.15/24, gateway 10.0.2.2 ... DNS 10.0.2.3`; fake LAN log: DISCOVER/OFFER/REQUEST/ACK |
| System > Network shows address, cable, Wi-Fi state, Intel Ethernet working | PASS | shots/v1011-net-01-network.png |
| wifi driver and usb_net start without devices, no errors | PASS | serial log: 0 error/denied lines |
| Joining a Wi-Fi network | NOT TESTED | QEMU has no Wi-Fi device |
| rtw88 compiled into pc_wifi (31 files, 5 stubbed symbols) | PASS | CI run 49122810903, STATUS.txt |
| V10.12 rtw88 probing | FAIL (by inspection) | rtw88 initcalls missing from initcall_order.h -> would never run; fixed in V10.13 |
| V10.13: rtw88 initcalls registered (4), 5 helper functions given bodies; wired DHCP + desktop regression | PASS | CI run 49127719578; net_test v1013-net |
| rtw88 on the RTL8821CE laptop | NOT TESTED | needs the laptop |

## V10.14 (2026-12-13): Claude key, MyKee online, Wi-Fi driver log

Laptop feedback on V10.13 (photos): the Realtek Wi-Fi chip is held by the wifi driver but no network
interface came up; "Internet: connected, address 0.0.0.0/32" (router's "none" shown as an address).
QEMU (TCG, 4 GiB, e1000 on fake_lan.py, a V10.10-installed 24 GB disk attached): /home/claude/test/key_test.py

| Check | Status | Evidence |
|---|---|---|
| MyKee starts with its network stack (static 10.0.4.4, no DHCP wait) | PASS | serial: "MyKee router ready (1 routes)" in the live session |
| No key: Shiro says where to enter it | PASS | "Shiro needs your Claude key on this system: System > Security > Claude key ..." |
| Key typed on System > Security, saved in the settings block | PASS | "HermOS settings: saved"; disk: GENODE tail starts "HERMOSSET1", CRC ok |
| GENODE filesystem intact after the write | PASS | e2fsck -fn clean |
| Key loaded after restart | PASS | "HermOS settings: loaded (Claude key)" |
| MyKee routes to Claude with the key | PASS | "routing to 'claude'"; DNS query to 1.1.1.1:53 left through nic_router NAT |
| Key never in the serial log | PASS | key and its last 12 characters absent |
| Real answer from Claude | NOT TESTED | the sandbox has no internet for the VM ("Timeout was reached", reported to the user) |
| Wi-Fi driver log on System > Network | NOT TESTED | needs the laptop's chip |
| Wi-Fi rejoin after restart | NOT TESTED | needs Wi-Fi |

## V10.15 (2026-12-13): drivers by family

Build (CI run, STATUS.txt): tools/drivers/apply.py evaluates the kernel's own Makefiles against Genode's generated
.config. pc_wifi +168 Linux files (rtw88, rtw89, rtlwifi 8192de/8192ee/8192se/8723ae/8723be/8821ae + btcoexist);
MediaTek mt7921/mt7922 were already in Genode 26.08's pc_wifi (compiled in the unmodified baseline), mt7925 added;
19 initcalls registered; 3 stubs (_bcd2bin, pci_enable_wake, pci_set_power_state, all with real bodies);
nothing unresolved. usb_net + rndis_host.c. Firmware: 50 MB, 81 files (rtw88, rtw89, rtlwifi, mediatek).

QEMU (TCG, fake_lan.py DHCP):

| Check | Status | Evidence |
|---|---|---|
| Wired e1000 (ipxe_nic) gets an address | PASS | 10.0.2.15/24 via nic_router uplink; 0 error/denied lines |
| USB network device (CDC Ethernet, docks/adapters) | PASS | `cdc_ether ... eth0: register`, DHCP 10.0.2.15 (QEMU usb-net) |
| Android-style USB tethering (RNDIS only) | PASS | QEMU usb-net built with only its RNDIS configuration: `rndis_host ... usb0: register 'rndis_host' ... RNDIS device`, DHCP ACK 10.0.2.15, Network page "connected" |
| Wi-Fi families on real chips | NOT TESTED | no Wi-Fi emulation in QEMU; the Network page shows each driver's log |

## V10.16 (2026-12-14): Wi-Fi families verified on emulated chips

New test device: QEMU 9.2.4 + hw/misc/fake-wifi.c (a PCI device with a chosen vendor/device id, class 0x0280 and a
RAM-backed register BAR; /home/claude/test/qemu-wifi). The Wi-Fi driver goes through the real probe of each family.
Test: wifi_probe_test.py with fake RTL8821CE (10ec:c821), RTL8852BE (10ec:b852), RTL8723BE (10ec:b723), MT7921 (14c3:7961).

| Check | Status | Evidence |
|---|---|---|
| V10.15 bug: rtlwifi chips and mt7925 dropped ("Driver 'sw'/'pci' is already registered") | FIXED | V10.16 log has no "already registered"; KBUILD_MODNAME per Linux module |
| rtw88 (RTL8821CE) probes, loads firmware 24.11.0 | PASS | stops at "mac power on" (a fake chip cannot power on) |
| rtw89 (RTL8852BE) probes, loads rtw89/rtw8852b_fw-1.bin | PASS | stops at "xtal si not ready" (fake chip) |
| rtlwifi (RTL8723BE) probes to a Wi-Fi interface | PASS | "Using firmware rtlwifi/rtl8723befw_36.bin", "create uplink for net device wlan0", nic_router: interface drivers -> wifi -> wlan0 link up |
| mt76 (MT7921) probes | PASS | stops at "firmware own failed" (fake chip) |
| Wi-Fi driver stays running, resources | PASS | init state: RAM used 7052K of 128M, caps 89 of 800 |
| Real chips | NOT TESTED | needs hardware |

Note on the laptop photo of 2026-12-14 01:45: "Realtek Wi-Fi: no driver" can only come from an inventory older than
V10.13 (since V10.13 a Wi-Fi chip no driver holds reads "not started"); the boot USB stick (Intenso) is missing from
the device list, so that boot was most likely the older HermOS installed on the NVMe, not V10.15.

## Package system (step 1, private test builds, 2026-12-20/21; no ISO published)

CI boot test (QEMU TCG, -nic user = real internet), --hermos-package-selftest yes, install list:
genodelabs/pkg/sticks_blue_backdrop/2026-12-10 + genodelabs/index/26.10.

| Check | Status | Evidence (ci/v10-log serial-boot.log, run 50740478411) |
|---|---|---|
| Uplink via DHCP in the VM | PASS | nic_router uplink 10.0.2.15, DNS 10.0.2.3 |
| Download from depot.genode.org (fetchurl over lxip) | PASS | states download -> fetched |
| Signature check against sculpt/depot/genodelabs/pubkey | PASS | "good signature" for index and pkg |
| Dependency resolution (depot_query) | PASS | src+bin of backdrop, libc, vfs, zlib, libpng queued |
| Stage (fs_tool) + extract (libarchive) | PASS | 9 archives "extracted ... to /depot/...", 0 failed/malformed |
| All archives complete within the 15 min TCG window | NOT TESTED | the window ended during the last bin extracts |
| Store on the data partition, fs_rom + deploy (running a package) | NOT DONE | part of the Falkon step |

Fixes on the way: manager ROM label 'manager -> install'; fs_tool (26.08 stage step); libarchive/liblzma;
vfs import at the vfs top level + vfs_import.lib.so; CI port download cache, time limits, www.x.org fallback.
