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

**Wi-Fi (Realtek).** Genode's `wifi` driver (`dde_linux`) carries Intel `iwlwifi` only. No Genode driver
covers Realtek Wi-Fi chips. Options: a wired USB-Ethernet adapter (if its chip has a driver), or porting
the matching Realtek driver (rtw88/rtw89) into the `dde_linux` wifi driver (large work).
