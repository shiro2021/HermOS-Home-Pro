# HermOS V10.2 Beta on real hardware (2026-12-07)

Machine: ACEMAGIC laptop, Intel N97, 16 GB, internal NVMe "G537N 512G" (the owner chose to install over
its Ubuntu). ISO: `iso/V10.2-beta` written to a USB stick with balenaEtcher (after the hybrid-ISO fix).
Evidence: the owner's photos of the screen, 21:49-22:06 local time. Values read from photos; small text
partly unreadable.

| Check | Status | Evidence / notes |
|---|---|---|
| USB stick written and boots (UEFI) | PASS | live desktop came up |
| Installer finds the internal NVMe by name | PASS | "Writing to G537N 512G" |
| Install: prepare, copy, data partition, partition table + verify | PASS | 46% at 21:49, complete 22:03 (about 15 min, mostly the data partition) |
| "HermOS installation complete - Installed and verified" | PASS | photo |
| Reboot Now | PASS | screen went black, machine restarted |
| Installed system boots from the NVMe | PASS | desktop at 22:05 |
| Screen mode installed | PASS (probably) | full-screen 16:9 desktop |
| Uptime fix (V10.2) | PASS | System Overview shows "under a minute" |
| Hardware cell on real hardware | PASS | System > Hardware lists the laptop's devices (below) |
| USB mouse | PASS | "USB Optical Mouse: working"; pointer used throughout |
| Touchpad | NOT CONFIRMED, probably FAIL | it is I2C HID; the Intel serial-bus (I2C) controllers show "no driver yet" |
| Internal keyboard | NOT TESTED | no photo of typing |
| Shiro Brain answer | FAIL / NOT YET | Agents panel: "Hermes Agent - Waiting for an answer..." |
| Wi-Fi | NO DRIVER | "Realtek Wi-Fi: no driver yet" (Genode's wifi driver is Intel-only) |
| Bluetooth | NO DRIVER (expected) | "Bluetooth Radio: no driver yet" (USB) |
| Webcam, audio, card reader | NO DRIVER | "HD WebCam", "Intel audio", "USB2.0-CRW": no driver yet |
| System Overview storage line | FAIL | "Storage: no disk found" on the installed system |
| Terminal | FAIL | cell opens and shows "Running", but only a cursor block, no shell prompt (same as in QEMU: bash never starts) |
| Files | FAIL | cell opens and shows "Running", but its content stays empty |
| Agents panel | BUG | Terminal and Files listed twice: under Active (Running) and under Inactive |
| Hardware summary | PASS | "4 working, 1 found but not started, 9 without a HermOS driver" |

Hardware list as shown (first 12 of more): Intel graphics (found, not started: the desktop uses the boot
framebuffer), Intel USB 3 controller (working), Intel serial bus controllers (no driver yet), Intel
device (other), Intel SATA controller (working), Intel audio, Realtek Wi-Fi, HD WebCam, Bluetooth Radio,
USB2.0-CRW card reader (no driver yet), USB Optical Mouse (working); "More devices are in the hardware
report."

## Design and layout problems seen

1. Installer window: washed-out, low-contrast glass; very small text at 1920x1080.
2. Wallpaper on 16:9: mirrored left-right (two suns) in one photo; normal in the later photos (to check).
3. Cells do not scale with the resolution: text in the System cell is tiny; the Welcome cell
   (maximised) covers the rail.
4. Hardware page: 12 rows only; the NVMe disk is not among them.

## Fix list (proposal, in order)

0. Terminal and Files start but show nothing. **Cause found:** the build never enabled `repos/dde_rump`, so `vfs_rump.lib.so` was missing (CI log: "Library-description file 'vfs_rump.mk' is missing"). On the installed system `data_fs` stops ("parent denied ROM-session vfs_rump.lib.so"), and Terminal's vfs and Files both wait on its File_system session forever, so bash stays "incomplete". Fixed for V10.3: dde_rump repo + port in CI, and the run script now stops if the rump libraries are missing. V10.3 in QEMU (installed disk, 1920x1080): data_fs starts, Terminal shows `bash-5.3#` and writes /home/persist.txt; after a power-off and reboot Files lists persist.txt (13 B) and lost+found. QEMU PASS; bare metal NOT TESTED. (init still reports bash as "incomplete": that flag is not a sign of a hang.)
1. Shiro does not answer on real hardware: read the log; probably RAM/threads or the model route.
2. Touchpad: I2C HID driver (Genode has `i2c_hid` for some Intel laptops) in the driver set.
3. Storage line "no disk found" on NVMe systems.
4. Wi-Fi: Realtek chip; check which one (PCI ID) and whether any Genode driver covers it.
5. New Cells open on top of each other (Files exactly over Terminal).
6. Layout: scale cells and text to the screen; fix the mirrored wallpaper; installer contrast.
7. Hardware page: scrolling, all devices.

## V10.5 on the ACEMAGIC N97 (live USB, photo 2026-12-10 18:50)

| Check | Status | Evidence (photo) |
|---|---|---|
| Real desktop (scene renderer), not the legacy fallback | PASS | Scene desktop at 1920x1080, no "Missing:" line |
| Wallpaper | PASS | clean dawn-lake image, one sun |
| Shiro answers | PASS (path) | "Hermes AI" panel shows an answer; quality poor (tiny model, same text as in QEMU) |
| System Overview storage | PASS | "G537N 512G, 476 GB, data 470 GB" (was "no disk found" in V10) |
| Agents panel | PASS | Hermes Agent active; Files, Terminal, Install HermOS once each under Inactive |
| System Overview | PASS | 4 CPUs, 1920x1080 32 bpp boot framebuffer, desktop process 43 MiB |
| Files | PASS | second photo (19:52): Files opens, Home on the NVMe data partition lists `lost+found` (ext2, works now) |
| Terminal | PASS | third photo (18:54): `bash-5.3#` prompt, `ls` lists bin dev home lib pipe share tmp (live USB) |
| Second Cell placement | PASS | Terminal opened beside Files, not exactly on top |
| Mouse responsiveness, install, installed boot | NOT TESTED | all photos are from the live USB session |
| Minor | BUG | the "Hermes AI" answer panel stays open over the Files Cell |
