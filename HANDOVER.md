# HermOS: handover for a fresh session (2026-12-11)

Repo `shiro2021/HermOS-Home-Pro`, working branch `V10-beta` (PR #6 to `main`). Genode 26.08 + NOVA, built
only in GitHub Actions (`.github/workflows/build-v10.yml`; trigger: force-push to `ci/build-v10`; logs on
`ci/v10-log`; the ISO goes to an `iso/...` branch).

Latest ISO: release `V10.10-beta` (iso/V10.10-beta has the checksum), sha256 fe3a63604a4376255dff385dd7b76eedd4c9e3c9399ec501fabce0bb6d6c3017. V10.7 does not boot (do not use).

## Works (QEMU; most also on the ACEMAGIC N97 laptop)
Live boot, desktop (scene renderer), installer (whole disk, free space, replace one partition), installed boot
from NVMe, Terminal (bash), Files, ext2 data partition, hardware cell, all System pages, Shiro answers
(tiny model, poor answers), HermOS's GRUB with a Windows menu entry.
Details: `dist/V10_BETA_TEST_RESULTS.md`, `dist/V10_BARE_METAL_RESULTS.md`, `repos/hermos/doc/INSTALLER.md`.

## Does not exist / does not work
- Wi-Fi: never built. The laptop has Realtek RTL8821CE (10ec:c821) and a USB RTL8188EUS (2357:010c);
  Genode's wifi driver supports Intel only. Options: Intel card, NCM/ECM/AX88179A USB Ethernet, port Linux rtw88.
- Update: from a newer USB stick ('Update HermOS - keep your files', since V10.7 installs). Over the network: not built (no network).
- Browser (`tools/hermos-browser`, Qt6 WebEngine): stops at the linker's first IPC (depot built for an older Genode).
- Touchpad (I2C HID needs per-machine values), audio, camera, Bluetooth: no driver.
- Shiro: Qwen2.5-0.5B-Instruct on the installed system (not in the live session); answers sensibly but still invents things.

## User's goals for the next version
Update from inside (no more USB installs), working network/Wi-Fi, a real browser, everything a modern OS needs.
