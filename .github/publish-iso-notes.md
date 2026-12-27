HermOS V11.15 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 52038282519 from commit 86e8190. This is the unchanged ISO of that run, which was also boot-tested in QEMU.

**Start:** write it to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. The attached README explains how HermOS works and how to use it.

**New: updates by click.** On an installed HermOS, System > Updates looks for a new version when you click it, shows what is new, downloads and checks it after a second click, and writes it next to the running version. Files and settings stay. If the new version does not start, the old one comes back at the next start. If a version breaks later, the third start takes the other one.

**One new installation is needed for this**, because the disk now gets two system areas. Older installations cannot update themselves, and neither can the live USB. "Whole disk" erases everything on the disk.

**Fixed**
- An installed HermOS starts from any place on the disk. From V10.6 to V11.14 the start menu always loaded partition 3, so a HermOS next to another system did not start.
- The installer is much faster on large disks: in QEMU 477 GB took under half a minute; before, it was not finished after 25 minutes.

**From V11.12 and V11.13:** USB Wi-Fi sticks with Realtek chips (RTL8188, 8192, 8723) on System > Network; internet search from the ask bar; the Terminal works again.

**Seen on real hardware (Intel N97 laptop, V11.13):** starts from the stick; USB mouse and keyboard work; a TP-Link USB Wi-Fi stick (2357:010c) joined a home network and got an address. The built-in Realtek Wi-Fi did not come up.

**Tested in QEMU, with a USB keyboard and mouse and no PS/2 devices**
- Internet search with the real internet: "how high is musala" gave four sentences from three pages; two pages that refused automatic readers were skipped.
- Terminal: the shell runs a command.
- Wi-Fi stick: a simulated RTL8188EUS joins a simulated WPA2 network with its password.
- Live ISO, once without a disk and once with a 477 GB disk that has a HermOS data partition: the mouse opens every program on the icon row except the installer. Notes saves a PDF, Calendar an entry, Lyra shows its film, and Iris loads wolframalpha.com with its scripts.
- Installer: whole 477 GB disk over an older HermOS, by mouse, then a start from that disk.
- Update, with a test build of the same source and a test server instead of GitHub: found, downloaded and installed by mouse clicks; power cut while the disk was written; a destroyed version; a broken update. HermOS started again each time.
- Installed system on a computer with 8 GB: boots, answers from the built-in knowledge, reads example.com through W1, and the local AI answers.

**Known problems**
- Updates are protected by HTTPS and a checksum, but not signed yet.
- Internet search: only one question was tried on the real internet. Many sites refuse automatic readers, and DuckDuckGo may do so too.  Sources cannot be clicked yet.
- Iris has no forms, logins, images, videos or downloads. Notes and Lyra therefore only have the files that are already on the system.
- USB sticks cannot be opened as storage.
- USB network adapters without a standard USB class work only if they are ASIX or AX88179 models.
- In the live system, notes and calendar entries are lost when you switch off.
- The touchpad of the Intel N97 test laptop (I2C) has no driver yet: use a USB mouse.
- HermOS shows the time of the computer's clock as it is; there is no time zone setting.
- NetSurf always uses the US keyboard layout. The menu cannot switch the computer off.

**Not tested with this version:** any real hardware, and an update from GitHub itself (this is the first version that can do it). Never tested at all: sound from a loudspeaker, VirtualBox, USB network adapters, phone tethering, and the installer on a real disk.

**If you test it, these photos help:** System > Network after a minute, whether Wi-Fi works or not; the desktop; Lyra while the film plays; System > Hardware.
