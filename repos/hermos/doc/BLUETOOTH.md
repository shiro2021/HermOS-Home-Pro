# Bluetooth for HermOS

**Status: TARGET v1 (2026-12-06). Not locked. Nothing implemented.** Decision D-024.

## Where Genode stands (checked)

* The Genode tree used for HermOS (checkout `0f275e7`, 2026-05-19) has **no Bluetooth driver or
  stack**: the only match for "bluetooth" outside storage code is the `KEY_BLUETOOTH` key code.
  Drivers present: `usb_host`, `usb_hid`, `usb_net`, `usb_serial`, `wifi` (dde_linux), `ps2`, `nvme`,
  `ahci`, audio, framebuffer, GPU, I2C HID, ...
* The release notes of Genode 26.05 and 26.08 and the Sculpt OS 26.10 announcement name no Bluetooth
  work (Wi-Fi, LTE, I2C HID, SOF audio, ACPI, VirtualBox 7, pluggable USB host driver).
* So Bluetooth is new work for HermOS. Before starting, ask the Genode developers (mailing list /
  Codeberg) whether anyone is working on it, to avoid duplicate work and to aim for an upstream design.

## Why it matters for HermOS

Phone as a key (SECURITY.md 4), Bluetooth keyboards and mice, headphones and speakers, game
controllers, transfers from phones: normal users expect all of it.

## Approach

Follow the pattern Genode already uses for Wi-Fi and USB device classes:

1. **`usb_bluetooth` driver (dde_linux).** Most laptop Bluetooth (including Intel combo cards) is a USB
   device. Port Linux's `btusb` + vendor helpers (`btintel`, `btrtl`, ...) + the Bluetooth core (HCI,
   L2CAP, SMP; later HIDP, RFCOMM) through the Linux device-driver environment (Linux 6.18 in Genode
   26.08), on a USB session from `usb_host`. Firmware files come as ROM modules, as for Wi-Fi.
2. **Native `bt_manager` cell (HermOS, C++).** Scanning, pairing, the list of known devices, and policy.
   Pairing always goes through the approval cell; the device list is shown in Settings.
3. **Profiles, each mapped to an existing Genode session,** in this order:
   1. BLE HID (keyboards, mice) and Classic HID -> `Event` session (merged like PS/2 and USB HID)
   2. Phone as a key / FIDO over BLE -> the approval cell (SECURITY.md)
   3. Audio (A2DP, SBC codec; LE Audio later) -> Genode audio session
   4. File transfer from phones (OBEX) -> Files cell
4. **Security by default:** the driver and manager are their own cells with no network and no storage;
   Bluetooth is off until the user turns it on; pairing needs approval; a new device is a new permission
   check. Bluetooth stacks have a history of remote attacks, so the driver cell is treated as untrusted
   and can be restarted alone.

## Effort (estimate, not a promise)

This is the largest driver task on the HermOS list: months of work, not days. Step 1 alone (controller
up, firmware loaded, scan) is a milestone. Audio is the hardest part.

## First steps

1. On the laptop: identify the Bluetooth controller (`lsusb`, `dmesg | grep -i bluetooth`) and its
   firmware file.
2. Ask on the Genode mailing list / Codeberg about existing Bluetooth work.
3. Skeleton `usb_bluetooth` driver modelled on `dde_linux/src/driver/usb_net`: binds the controller,
   loads firmware, brings HCI up, logs a scan. Test in QEMU with a passed-through USB Bluetooth dongle,
   then on the laptop.
