HermOS V11.11 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 51923906862 from commit 08afbc0. This is the unchanged ISO of that run, which was also boot-tested in QEMU. It joins V11.04, V11.05 and the new programs.

**Start:** write it to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. The attached README explains how HermOS works and how to use it.

**New**
- A row of icons at the top of the desktop. Every icon opens a program in a Cell of its own.
- Notes: write notes and save them as PDF; read, search and write on PDF files. Every PDF is opened by a locked Cell without network, files or window.
- Lyra, the HermOS player for films and music. Every file is decoded by a locked Cell that can only read the media folders. A short welcome film is included.
- Calendar, Clock (with stopwatch and timer) and Calculator.
- Iris shows more pages that need JavaScript. A test build with the same Iris showed a Bluesky profile and its posts.
- The ask bar is an octagon with an orange glow.
- A held key repeats, in every program.

**Tested in QEMU, with a USB keyboard and mouse and no PS/2 devices**
- Live ISO: boots, the mouse opens every program on the icon row except the installer, and typing works in Notes, Calendar, Calculator and Iris. Notes saves a PDF. Lyra shows its film. Iris loads wolframalpha.com with its scripts.
- Installed system on a computer with 8 GB: boots, answers from the built-in knowledge, reads example.com through W1, and the local AI answers.

**Known problems**
- Iris has no forms, logins, images, videos or downloads. Notes and Lyra therefore only have the files that are already on the system.
- USB sticks cannot be opened as storage.
- In the live system, notes and calendar entries are lost when you switch off.
- The touchpad of the Intel N97 test laptop (I2C) has no driver yet: use a USB mouse.
- HermOS shows the time of the computer's clock as it is; there is no time zone setting.
- NetSurf always uses the US keyboard layout. The menu cannot switch the computer off.

**Not tested with this version:** any real hardware, sound from a real loudspeaker, how smoothly films play, VirtualBox, Wi-Fi, USB network adapters, and the installer.

**If you test it, these photos help:** the desktop; Lyra while the film plays; System > Hardware; System > Network; the panel with driver messages, which appears if no input arrives for a while.
