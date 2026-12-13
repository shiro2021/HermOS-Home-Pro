# HermOS: handover for a fresh session (2026-12-13)

Repo `shiro2021/HermOS-Home-Pro`, working branch `V10-beta` (PR #6 to `main`). Genode 26.08 + NOVA, built
only in GitHub Actions (`.github/workflows/build-v10.yml`; trigger: force-push to `ci/build-v10`; logs on
`ci/v10-log`; the ISO goes to an `iso/...` branch).

Latest ISOs: release `V10.11-beta` (network, sha256 a6b11a6d…cdd6d9), `V10.12-beta` (+ rtw88 compiled in, but its
initcalls were not registered: rtw88 cannot probe there), `V10.13-beta` (rtw88 initcalls registered). The iso/... branch of
each has the checksum. V10.7 does not boot (do not use).

## Works (QEMU; most also on the ACEMAGIC N97 laptop)
Live boot, desktop (scene renderer), installer (whole disk, free space, replace one partition), installed boot
from NVMe, Terminal (bash), Files, ext2 data partition, hardware cell, all System pages, Shiro answers
(tiny model, poor answers), HermOS's GRUB with a Windows menu entry.
Details: `dist/V10_BETA_TEST_RESULTS.md`, `dist/V10_BARE_METAL_RESULTS.md`, `repos/hermos/doc/INSTALLER.md`.

## Does not exist / does not work
- Network (V10.11+, Sculpt way, repos/hermos/doc/HARDWARE.md): wired ipxe_nic + wifi driver + usb_net on the
  nic_router uplink; System > Network lists Wi-Fi networks and takes the passphrase. Wired DHCP PASS in QEMU.
  Wi-Fi joining NOT TESTED (no Wi-Fi in QEMU). The laptop's RTL8821CE needs rtw88: ported into pc_wifi by CI
  (tools/rtw88/apply.py), builds; NOT TESTED on the laptop. USB RTL8188EUS: no driver.
- Claude key (V10.14): System > Security, sent to mykee_router via secret_rom (not logged), kept in the
  settings block = last 4 KiB of the installed GENODE partition (plain text on that disk). Claude is route 1
  (OpenAI-compatible endpoint, claude-sonnet-5-5), local Shiro route 2. MyKee lwip: static 10.0.4.4, DNS 1.1.1.1.
- Wi-Fi debugging: log_tap shows the wifi driver's important lines on System > Network ('Driver log').
- Update: from a newer USB stick ('Update HermOS - keep your files', since V10.7 installs). Over the network: not built yet (next).
- Browser (`tools/hermos-browser`, Qt6 WebEngine): stops at the linker's first IPC (depot built for an older Genode).
- Touchpad (I2C HID needs per-machine values), audio, camera, Bluetooth: no driver.
- Shiro: Qwen2.5-0.5B-Instruct on the installed system (not in the live session); answers sensibly but still invents things.

## User's goals for the next version
Update from inside (no more USB installs), working network/Wi-Fi, a real browser, everything a modern OS needs.
