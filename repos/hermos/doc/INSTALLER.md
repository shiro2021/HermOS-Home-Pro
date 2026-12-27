# HermOS disk installation

## Sculpt OS installation model

Sculpt OS 26.04 does not ship a separate graphical whole-disk installer. Its
documented PC installation procedure writes the verified hybrid system image
to a whole SATA/NVMe disk from a live Linux environment. After boot, Sculpt's
AHCI/NVMe dialogs manage and expand its storage partition. HermOS follows the
image-write step with [`tools/install-hermos-to-disk.sh`](../tools/install-hermos-to-disk.sh).

## Write the HermOS boot image

1. Obtain the HermOS Genode GPT/EFI disk image and verify its SHA-256. The V8
   prototype output is
   `/home/shiro/HermOS/HermOS Versions/HermOS-Genode-26.08-V8-Aladar-System-Prototype.img`.
2. Boot a separate live Linux environment. Do not run the installer from the
   HermOS disk that will be replaced.
3. Identify the whole target disk with `lsblk`. Use a dedicated disk; the
   target must not contain the running system or mounted filesystems.
4. Run the installer with the image path and whole-disk path. It prints the
   model, capacity, and image digest, then requires the exact target path to be
   typed before writing. It reads back and hashes the image after the write.

```sh
sudo repos/hermos/tools/install-hermos-to-disk.sh \
  HermOS-Genode-26.08-V8-Aladar-System-Prototype.img /dev/nvme1n1
```

The write replaces the target's partition table and data. The script refuses
partitions, undersized disks, the disk backing `/`, and any target with a
mounted filesystem. It does not unmount devices automatically.

## Current limits

The Genode `image/disk` output is a GPT/EFI disk image with a GRUB boot
partition and a Genode system partition. It was copied to a same-size
disposable QEMU disk file, read back byte-for-byte, and booted without ISO
media. The guarded host-side writer can write that image to a whole disk but
has not been run against a physical disk. It does not resize the Genode
partition, create persistent user storage, or offer dual-boot. The integrated
HermOS GUI wizard, target-selection view, and final confirmation screen remain
unimplemented. The in-system write executor is present as a prototype service;
the test-only client is not included in the product ISO.

On 2026-10-11, the executor was run in a separate QEMU test ISO against a
64 MiB disposable AHCI disk. Its client had to send the explicit
`CONFIRM_ERASE` RPC before the executor wrote the 7,979,008-byte system image.
It then read the same range back and verified every byte. The run also
enumerated QEMU USB HID keyboard and pointer devices. Serial evidence is in
`artifacts/logs/hermos-v8-installer-qemu.serial.log`. This proves the executor
path in QEMU only; it does not prove a graphical installer, physical disk
safety, or bare-metal hardware support.

The separately built installer prototype ISO is
`/home/shiro/HermOS/HermOS Versions/HermOS-Genode-26.08-V8-Aladar-Installer-Prototype.iso`
has final-build SHA-256
`dd76885c6c37ffdbf8fcf21ae3a21ea75c95f7ef6b038c847762b353a13691f5`. It
contains the executor but has not been runtime-booted since this build. An
attempt to expose the nested installer session to a top-level client stalled;
the working QEMU test client therefore remains beside the executor inside
the test-only driver subsystem. Bridge failure evidence is in
`artifacts/logs/hermos-v8-installer-service-bridge-failed.serial.log`. The
product ISO is not a complete end-user installer and should not be used to
install onto a physical disk.

The runtime image includes the Genode PC USB HID, AHCI, and NVMe drivers. The
image writer does not imply that every laptop peripheral is supported; see
[`HARDWARE_SUPPORT.md`](HARDWARE_SUPPORT.md) for observed devices and gaps.

## Where HermOS goes (V10.6)

The installer's setup page has an **Install to** choice for the selected disk:

| Choice | What is written | What is kept |
|---|---|---|
| Free space (default when a gap of 2 GiB or more exists) | HermOS's boot partition (ESP "GRUB2"), system partition ("GENODE"), data partition ("HERMOS-DATA"), all inside the gap; then the GPT (primary and backup) with three added entries | every existing partition, the protective MBR, every existing GPT entry |
| Replace partition N (any partition of 2 GiB or more except EFI and MSR) | the same, inside partition N's range; entry N is removed from the GPT | every other partition, the MBR, every other entry |
| Whole disk | a new GPT, the MBR, the payload's partitions including the BIOS boot partition, the data partition | nothing |

Planner and executor stay separate:

- The planner (`Installer::scan_disk`, read only) lists partitions and free gaps when the disks are scanned; the setup page shows the choice, a one-line plan and a confirmation that names exactly what is written.
- The executor (`Installer::Job`, mode `ALONGSIDE`) reads the GPT again immediately before writing and refuses unless: both header and entry CRCs are valid; 128 entries of 128 bytes start at LBA 2; the backup header is at the last sector; the region lies inside the usable area and overlaps no partition but the one to replace; and the entry array is the one the plan was made from (`expect_entries_crc`).
- There is no wipe step when installing alongside. HermOS's entries appear only in the last write step, so an interrupted install leaves the old partition table and every old partition as they were.

### Booting next to another system

HermOS cannot add itself to the firmware's boot list: Genode has no access to EFI variables, which Linux installers write with `efibootmgr`. So on a disk that also holds Windows, the firmware keeps starting Windows Boot Manager. To start HermOS, open the computer's boot menu (often F7, F11 or F12) and choose HermOS's boot partition, or add it as a boot option in the firmware setup.

HermOS's own GRUB (`tools/disk/hermos-grub.sh`, GRUB 2.12 EFI with `search` and `chain`) finds HermOS's system partition by its boot loader file on the same disk first, at any partition number. When a Windows Boot Manager is on any disk, GRUB shows a menu for 5 seconds: **HermOS** (the default) and **Windows Boot Manager**.

The legacy-BIOS path is Genode's original: BIOS GRUB, with GENODE as partition 3. A whole-disk install keeps it; an alongside install is UEFI only, because the BIOS boot partition is not copied.

### Tests (2026-12-10)

- **Host** (`tools/installer_test`): a 48 GiB disk laid out like Windows (ESP, MSR, basic data, recovery, free space).
  - Alongside and replace-3 both pass: sha256 of every kept partition, the MBR and the kept entries is unchanged.
  - Both GPT copies are valid and equal, and `e2fsck -fn` is clean.
- **QEMU** (OVMF), V10.6 live ISO with the same disk:
  - The setup page offers "Free space - 23 GB" by default, and the installer completes with read-back verification.
  - Partitions 1-4, the MBR and entries 1-4 are byte-identical afterwards.
  - The firmware still starts the stand-in Windows by default.
  - Booting HermOS's partition shows the GRUB menu (HermOS, Windows Boot Manager). HermOS boots, finds its data partition (entry 7), and Terminal works.
  - Choosing Windows in the menu chainloads the stand-in (an earlier test with the same GRUB).
- **Bare metal:** NOT TESTED.

## Two system areas and the start choice (V11.15)

If at least 4 GiB stay for the files, an installation creates a second system area, `GENODE-B`
(3 GiB). An online update writes the area that is not in use. `/boot/grub/grubenv` on the boot
partition holds `active` (a or b), `try` (for the next start only) and the two partition numbers.
GRUB removes `try` before it starts that system, so a version that does not come up is not
started a second time by itself; "HermOS, the other version" is in the start menu for 3 seconds.

Tested in QEMU/OVMF with a small stand-in system: fresh, area B written but not chosen,
`try=b`, the start after an unconfirmed `try`, `active=b`, and HermOS at partition 5.

Fixed with this: the boot script from V10.6 to V11.14 did not parse (`"^efi$"` in double quotes),
so it always loaded partition 3. A HermOS installed next to another system did not start.

### Online update (System > Updates, V11.15)

| Program | Sees | Does |
|---|---|---|
| `desktop_builder` (`updates.h`) | the click | starts one program at a time, never two |
| `update_fetch` | network, the folder Updates | `hermos-update.txt` of the newest release; after the click the system image, continued where it broke off |
| `update_writer` | the download (read-only), the free system area | SHA-256 of the file, write, read back, SHA-256 again; the first 64 KiB come last |
| `update_writer`, `switch` | the boot partition | `try` and `pending` in grubenv |

`part_block` gives the writer the area that is not running and no other. GRUB notes the area it
started in `booted`; the desktop of an installed system makes that area `active`. The settings block
(keyboard, Wi-Fi) at the end of the first area serves both. GRUB counts starts that did not reach the desktop (`starting`); after two, the third takes the other area (`fell`). The update does not change GRUB itself
or the partition table. The files are protected by HTTPS and SHA-256; they are not signed yet.

Tests: `src/test/update_host` (host), `tools/update-test/test.py` (QEMU: installer, update by clicks,
power cut while writing, a version that does not come up).
