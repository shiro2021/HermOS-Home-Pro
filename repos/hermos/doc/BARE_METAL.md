# HermOS V10 Beta on bare metal

How to boot HermOS directly on a PC or laptop from a USB stick, without changing
anything on the computer.

## Which ISO

| File | Use |
|---|---|
| `HermOS-V10-beta-live.iso` | **Bare metal.** Every SATA/NVMe disk is read-only at the driver level; the installer shows the disks but refuses to install ("Installing is off in this build"). Nothing on the computer can be changed. |
| `HermOS-V10-beta-installer.iso` | QEMU tests only, with a disposable disk image. Built with `HERMOS_ALLOW_INSTALL=1`. **Do not boot it on a computer whose disks you want to keep.** |

HermOS has no USB storage driver, so on bare metal the only disks it sees are the
computer's internal ones. That is why the bare-metal ISO never writes.

## Write the USB stick (Ubuntu)

Use a stick whose contents you do not need; it is overwritten completely.

    lsblk -o NAME,SIZE,MODEL,TRAN          # find the stick: TRAN = usb, e.g. sdb
    sha256sum -c SHA256SUMS                # check the download first
    sudo dd if=HermOS-V10-beta-live.iso of=/dev/sdX bs=4M conv=fsync status=progress

Replace `sdX` with the stick (the whole device, not a partition like `sdb1`). Writing
to the wrong device destroys its data: check `lsblk` twice. Then `sync` and unplug.

## Firmware settings

- Boot mode **UEFI** (the ISO also boots in legacy BIOS mode).
- **Secure Boot off** (HermOS is not signed).
- Intel VT-d / AMD-Vi may stay on; NOVA uses the IOMMU.
- Boot the stick from the one-time boot menu (often F12, F10, F9 or Esc).

## What to check

| Check | What to look for |
|---|---|
| Boots to the desktop | HermOS glyph, "Good Morning", System window says "HermOS V10 Beta (Genode 26.08)" |
| Screen | Fills the screen at the panel's resolution, no smeared stripes at the edges, taskbar full width |
| Built-in keyboard and touchpad | Typing in the search field; pointer moves (PS/2 laptops; I2C-HID touchpads are not supported yet) |
| USB keyboard / mouse | Work as in QEMU |
| Pane and rail | Meta+A hides both, slim bar brings them back; Meta+D hides/shows all Cells |
| Terminal | Opens from the Agents pane; `uname -a` |
| Installer | Lists the internal disk(s) but refuses: "Installing is off in this build" |
| Network | Wired Ethernet via iPXE drivers (common Intel/Realtek); no Wi-Fi driver |
| Switching off | Hold the power button for a few seconds (ACPI power-off is not enabled in this build) |

Take phone photos of anything wrong, especially the screen right after boot and any
error text. There is no serial console on most laptops.

## Known limits

- No Wi-Fi, no audio, no Bluetooth, no suspend.
- I2C-HID touchpads (many laptops since about 2016) need a driver HermOS does not have
  yet; use a USB mouse.
- The Shiro Brain needs 2 GB of RAM or more; answers take time on small CPUs.
- Not tested on real hardware before V10 Beta.
