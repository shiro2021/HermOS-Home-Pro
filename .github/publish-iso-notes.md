HermOS V11.13 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 51964830048 from commit 104a32d. This is the unchanged ISO of that run, which was also boot-tested in QEMU.

**Start:** write it to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. The attached README explains how HermOS works and how to use it.

**New**
- Search the internet from the ask bar: ask Shiro, then click "Search the internet" in his answer box. DuckDuckGo gets the question only after this click. HermOS reads up to three of the best pages, each in a cell of its own, and shows the sentences it found, word for word, with the name of the site. If no sentence fits, it says "Not found". No AI is involved.

**Fixed**
- The Terminal works again (its shell stopped at once in V11.11 and V11.12).

**From V11.12:** USB Wi-Fi sticks with Realtek chips (RTL8188, 8192, 8723), next to the built-in Wi-Fi on System > Network.

**Tested in QEMU, with a USB keyboard and mouse and no PS/2 devices**
- Internet search with the real internet: "how high is musala" gave four sentences from three pages; two pages that refused automatic readers were skipped.
- Terminal: the shell runs a command.
- Wi-Fi stick: a simulated RTL8188EUS joins a simulated WPA2 network with its password.
- Live ISO: the mouse opens every program on the icon row except the installer. Notes saves a PDF, Calendar an entry, Lyra shows its film, and Iris loads wolframalpha.com with its scripts.
- Installed system on a computer with 8 GB: boots, answers from the built-in knowledge, reads example.com through W1, and the local AI answers.

**Known problems**
- Internet search: only one question was tried on the real internet. Many sites refuse automatic readers, and DuckDuckGo may do so too. Wikipedia often comes first. Sources cannot be clicked yet.
- Iris has no forms, logins, images, videos or downloads. Notes and Lyra therefore only have the files that are already on the system.
- USB sticks cannot be opened as storage.
- USB network adapters without a standard USB class work only if they are ASIX or AX88179 models.
- In the live system, notes and calendar entries are lost when you switch off.
- The touchpad of the Intel N97 test laptop (I2C) has no driver yet: use a USB mouse.
- HermOS shows the time of the computer's clock as it is; there is no time zone setting.
- NetSurf always uses the US keyboard layout. The menu cannot switch the computer off.

**Not tested with this version:** any real hardware, so no real Wi-Fi stick, no built-in Wi-Fi and no sound from a loudspeaker; also VirtualBox, USB network adapters, phone tethering, and the installer.

**If you test it, these photos help:** System > Network after a minute, whether Wi-Fi works or not; the desktop; Lyra while the film plays; System > Hardware.
