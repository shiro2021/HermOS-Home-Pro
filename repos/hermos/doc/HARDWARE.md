# Hardware and network recognition: the first HermOS cell

**Status: TARGET v1 (2026-12-06). Not locked. Nothing implemented beyond "Today".** Decision D-025.

## Idea (owner, 2026-12-06)

The first system cell recognises the hardware and the network, Bluetooth included. Everything else
(installer, desktop, Settings, the agent) asks it what the machine has.

## Today (honest)

* The driver set is fixed in the run script (`hermos_monolith.run`, `drivers` subsystem): platform,
  acpica, pci_decode, framebuffer, ps2, usb_host + usb_hid, event_filter, ahci/nvme, nic.
* Hardware facts are read separately by the System cell and the installer's Computer screen
  (`platform_info`, block info). There is no single inventory and no Bluetooth (BLUETOOTH.md).

## Step 1 in code (2026-12-06): the inventory, NOT TESTED on Genode

* `include/hermos_hw/inventory.h`: classification core (PCI class codes, USB device/interface
  classes incl. Bluetooth E0/01/01, vendor names, state from evidence: PCI `used` / USB `acquired`
  = working; a driver exists in HermOS but none holds the device = found; none = no driver).
  Host test `tools/hardware_test/hardware_test.cc`: 22 checks PASS (QEMU q35 devices, laptop parts,
  Bluetooth, truncation).
* `src/app/hermos_hardware`: Genode component; reads ROMs `pci_devices` and `usb_devices`, publishes
  report `hardware` (one `device` per recognised device + counts) and logs a one-line summary.
  Syntax-checked against the Genode 26.08 headers with Genode's strict flags
  (`-Wextra -Weffc++ -Werror -Wsuggest-override -Wconversion`); not compiled with the Genode tool chain.
* Run script: opt-in `--hermos-hardware-cell yes` (build: `HERMOS_HARDWARE_CELL=1`). The cell runs in
  the drivers subsystem with only ROM (two device reports), Report and LOG; drivers quota +100 caps,
  +2 MiB. Without the flag the generated drivers config is byte-identical to before (checked with tclsh).
  The report reaches the top-level report_rom (`verbose: yes`), so it appears in the boot log.
* Step 2 (same day): the System Cell's **Hardware** menu entry now opens a page listing the report
  (name, category, state, counts); "Overview" returns. The installer's disk screen shows one line
  "This computer: ...". Both read ROM `hardware` only when the desktop config has `hardware: yes`
  (set by the same build flag); without it the page says the list is not in this build, and while
  the report is still missing it says it is waiting. Header check: 0 errors (the 4 known warnings
  are elsewhere). Host render of the real drawing code with the q35 sample device set:
  `assets/design/previews/system-hardware-page*.png` (`tools/scene_preview`, env
  `HERMOS_PREVIEW_HARDWARE=1`). Not a Genode screenshot.
* Known limit: "no driver" means "not in this HermOS build" (e.g. Genode has a Wi-Fi driver that
  HermOS does not include yet).

## Design

1. **Recognition cell (the brain), no hardware access.** It reads what Genode already reports:
   the platform driver's device list (PCI, ACPI; `pci_decode`), `usb_host`'s device list, block
   devices, framebuffer/connector state, network-driver state. It builds one **hardware inventory**
   (a report): CPU, memory, display, storage, wired network, Wi-Fi, Bluetooth, audio, camera, input,
   battery.
2. **Driver cells (the hands).** For each device it chooses the driver and writes the configuration
   that starts it; each driver gets only its own device (platform-driver policy), so one failing driver
   takes nothing else down and can be restarted alone. Genode/Sculpt mechanisms may be reused; the
   policy is HermOS's own (master prompt section 3).
3. **Honest states per device:** `working` (driver running), `found, no driver yet` (e.g. Bluetooth
   today), `off` (switched off by the user), `driver failed` (with restart), `not present`.
   Unknown values are shown as unknown, never guessed.
4. **Network included, without network access:** it recognises the wired and Wi-Fi hardware and starts
   their drivers; choosing a Wi-Fi network is done in Settings; the recognition cell itself has no Nic.
5. **Bluetooth from day one:** the controller is recognised by its USB IDs even before a driver exists
   and shown as `found, no driver yet`.
6. **The inventory is a permission:** hardware IDs can fingerprint a machine. Installer, Settings and the
   agent may read it; any other cell gets it only through the permission check (SECURITY.md 5a).
7. **Hardware support report:** the user can export the inventory (devices + states, no personal data)
   to help HermOS add missing drivers. Export only on request.

## Users

* Installer "Computer" screen and the System cell: show the inventory instead of reading hardware
  themselves.
* Agent (AGENT.md): answers "what can this computer do?"; tools exist only for working devices.
* Settings: device list, turn devices off/on, restart a failed driver.

## Mockup

`assets/design/mockups/hardware-cell/` (design mockup, not a screenshot; example data).

## First steps

1. Inventory from existing reports (PCI, USB, block, framebuffer) -> one `hardware` report; host tests
   with captured report samples; QEMU run (emulated NIC, USB, disks).
2. System cell and installer Computer screen read the inventory.
3. Recognise Bluetooth controllers by USB class (0xE0/0x01/0x01) and known IDs.
4. Dynamic driver start from the inventory (replaces the fixed driver list), one driver at a time,
   starting with the NIC.

## Laptop findings (ACEMAGIC N97, V10 bare-metal test)

**Touchpad (I2C HID).** Genode has `pc_i2c_hid` (repo `pc`, `src/driver/i2c_hid/pc`, run scripts
`run/i2c_hid*.run`). It supports Intel LPSS I2C controllers from Tiger Lake on, Alder Lake N included
(the N97 is Alder Lake N). It cannot find the touchpad by itself: the config must give the touchpad's
GPIO interrupt pin (`irq`), I2C address (`bus_addr`), HID descriptor register (`hid_addr`), GPIO chip
name, and the controller timing (`fmcn` hcnt/lcnt/hold_time). Genode does not read these from ACPI yet
(README of the driver). They are machine-specific; the known sets in the run script are for Fujitsu,
Framework, HP and StarLabs machines, not this one. Next step: a small acpica-based probe cell that finds
the HID-over-I2C device (`_CID` PNP0C50/ACPI0C50) and reports its `_CRS` (I2cSerialBus address, GpioInt
pin) and `_DSM` HID address, so the driver config can be generated per machine. Until then: a USB mouse.
(Checked in a Genode 26.02 tree; the 26.08 tree is reachable only from CI.)

**Wi-Fi (Realtek).** Correction (checked in the 26.02 tree, 2026-12-13): Genode's `wifi` driver uses
the `pc_wifi` driver library, which carries Intel `iwlwifi`, Atheros `ath9k` and the older Realtek
`rtlwifi` family (RTL8188CE/EE, RTL8192CE/DE/EE, RTL8723AE/BE, RTL8821AE). It does **not** carry `rtw88`,
which the laptop's RTL8821CE (10ec:c821) needs, nor `rtw89`; the USB stick RTL8188EUS (2357:010c) needs
`r8188eu`/`rtl8xxxu` over USB, also not carried. Next step for this laptop: port `rtw88_8821ce` into
`pc_wifi` (Linux sources are in the `linux` port already).

## Network, the Sculpt OS way (V10.11, `--hermos-wifi yes`)

* The drivers subsystem runs the wired `ipxe_nic`, the `wifi` driver (`wifi` + `pc_wifi.lib.so` +
  `pc_wifi_firmware.tar` from the `linux-firmware` port) and `usb_net` (AX88179, CDC ECM/NCM, MBIM).
  Each is an Uplink client of `nic_router`; all are interfaces of its `uplink` domain, which gets its
  address by DHCP on whichever interface has a link (nic_router README: a domain may have many interfaces).
  The platform driver gives `wifi` only PCI class WIFI (02/80); usb_host gives `usb_net` only CDC
  (class 2) and the listed AX88179/RTL8156 ids.
* `desktop_builder` manages the wifi driver as the driver README's "externally managed" mode describes:
  it reads `accesspoints`, `state` and `devices`, and reports `wifi_config` with at most one network.
  The passphrase is typed on System > Network, encoded (`\xNN` for `& " | \` and non-printables), handed
  to the driver and cleared from the desktop's memory; it is not stored on disk (rejoining after a reboot
  needs it again).
* System > Network shows the nic_router's state report (address, gateway, DNS, link per interface), the
  Wi-Fi state (connected / connecting / wrong passphrase / no supported chip) and up to six networks.
  The rail's Network tile opens that page.
* Phones' USB tethering uses RNDIS, which Genode has no driver for.

## Driver families (V10.15+, `HERMOS_DRIVERS=1` in CI, tools/drivers/apply.py; was rtw88 only in V10.12-V10.14)

Wi-Fi (pc_wifi): Intel iwlwifi, Atheros ath9k, Realtek rtlwifi (all PCIe models), rtw88, rtw89, MediaTek
mt7921/mt7922/mt7925. USB network (usb_net): AX88179/ASIX/SMSC adapters, CDC ECM/NCM docks, MBIM/QMI modems,
RNDIS (Android USB tethering). Not covered: USB Wi-Fi sticks, Broadcom Wi-Fi, iPhone tethering.

### How rtw88 was added first

Genode's `pc_wifi` is built from a Linux tinyconfig plus `LX_ENABLE` (repos/pc/src/pc_linux/target.inc),
a list of Linux files (src/lib/pc_wifi/spec/x86_64/source.list) and an initcall table
(src/include/lx_emul/initcall_order.h; an initcall missing there is "unknown in initcall database" and
never runs). The CI step:
1. builds the unchanged `lib/pc_wifi` and records its undefined symbols;
2. enables RTW88 + RTW88_8821CE/8822CE/8822BE/8723DE, adds the rtw88 files named by the kernel's rtw88
   Makefile (31 files), adds the four `rtw_*_driver_init6` initcalls after the rtlwifi ones;
3. builds again; every new undefined symbol gets a stub (`hermos_rtw88_dummies.c`). V10.12: 5 symbols
   (`_bcd2bin`, `pci_set_power_state`, `pci_enable_wake`, `rtw_led_init`, `rtw_led_deinit`), all given
   real/no-op bodies; any other future one traces and stops (it shows in the log by name);
4. downloads `rtw88/rtw88xx_fw.bin` from upstream linux-firmware (sha256 in the CI STATUS log;
   rtw8821c_fw.bin 2ef409bc…3f0) and the run script appends them to `pc_wifi_firmware.tar`.

Status: builds and links (PASS). Running on the RTL8821CE: NOT TESTED (no emulated Wi-Fi in QEMU;
needs the laptop). What to look for in a serial/log: `rtw_8821ce` probe lines, firmware load of
`rtw88/rtw8821c_fw.bin`, then `accesspoints` reports; any `lx_emul_trace_and_stop` names the next
missing kernel function.
