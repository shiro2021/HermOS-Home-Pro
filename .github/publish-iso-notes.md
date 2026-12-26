HermOS V11.14 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 51988637875 from commit 4462c9e. This is the unchanged ISO of that run, which was also boot-tested in QEMU.

**Start:** write it to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. The attached README explains how HermOS works and how to use it.

**Fixed**
- Programs start again on a computer that has a HermOS data partition on its disk. From V11.11 to V11.13 every program window stayed on "Starting..." there; without such a partition they worked.
- Internet search reads Wikipedia last, only when the other pages have no answer.
- System > Network shows what the driver of a built-in Wi-Fi chip reports when no network comes up.

**Please run this version from the USB stick and do not install it.** The start menu of an installed HermOS always loads partition 3 of the disk (since V10.6). Next to another system or an older HermOS, the installed one does not start or an older one does. The next version fixes this.

**From V11.12 and V11.13:** USB Wi-Fi sticks with Realtek chips (RTL8188, 8192, 8723) on System > Network; internet search from the ask bar; the Terminal works again.

**Seen on real hardware (Intel N97 laptop, V11.13):** starts from the stick; USB mouse and keyboard work; a TP-Link USB Wi-Fi stick (2357:010c) joined a home network and got an address. The built-in Realtek Wi-Fi did not come up.

**Tested in QEMU, with a USB keyboard and mouse and no PS/2 devices**
- Internet search with the real internet: "how high is musala" gave four sentences from three pages; two pages that refused automatic readers were skipped.
- Terminal: the shell runs a command.
- Wi-Fi stick: a simulated RTL8188EUS joins a simulated WPA2 network with its password.
- Live ISO, once without a disk and once with a 477 GB disk that has a HermOS data partition: the mouse opens every program on the icon row except the installer. Notes saves a PDF, Calendar an entry, Lyra shows its film, and Iris loads wolframalpha.com with its scripts.
- Installed system on a computer with 8 GB: boots, answers from the built-in knowledge, reads example.com through W1, and the local AI answers.

**Known problems**
- Internet search: only one question was tried on the real internet. Many sites refuse automatic readers, and DuckDuckGo may do so too.  Sources cannot be clicked yet.
- Iris has no forms, logins, images, videos or downloads. Notes and Lyra therefore only have the files that are already on the system.
- USB sticks cannot be opened as storage.
- USB network adapters without a standard USB class work only if they are ASIX or AX88179 models.
- In the live system, notes and calendar entries are lost when you switch off.
- The touchpad of the Intel N97 test laptop (I2C) has no driver yet: use a USB mouse.
- HermOS shows the time of the computer's clock as it is; there is no time zone setting.
- NetSurf always uses the US keyboard layout. The menu cannot switch the computer off.

**Not tested with this version:** any real hardware. Never tested at all: sound from a loudspeaker, VirtualBox, USB network adapters, phone tethering, and the installer on a real disk.

**If you test it, these photos help:** System > Network after a minute, whether Wi-Fi works or not; the desktop; Lyra while the film plays; System > Hardware.
