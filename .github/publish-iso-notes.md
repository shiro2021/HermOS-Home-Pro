HermOS V11.04 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 51883996724 from V11 commit c36a19d. This is the unchanged ISO of that run, which was also boot-tested in QEMU.

**Start:** write it to a USB stick. It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system uses about 2 GB of memory and changes no disk unless you start the installer and confirm it. The attached README explains how HermOS works and how to use it.

**New**
- JavaScript in Iris, the web browser (before: W1 Browser). Pages that are empty without their scripts get them run in a Cell without network, files or screen. This is a first version: some pages work, others stay empty.
- Keyboard layouts: English (US), French (AZERTY) and German (QWERTZ), in the installer and under System > Users.
- Iris has a logo, and the programs have icons of their own.

**Fixed**
- After Iris is opened, typing goes into Iris and no longer into the ask bar.

**Tested in QEMU, with a USB keyboard and mouse and no PS/2 devices**
- Live ISO: boots, the pointer moves, a typed question is answered, and Iris loads wolframalpha.com with its scripts.
- Installed system on a computer with 8 GB: boots, answers from the built-in knowledge, reads example.com through W1, and the local AI answers.

**Known problems**
- Iris has no forms, logins, images or videos.
- NetSurf always uses the US keyboard layout.
- The touchpad of the Intel N97 test laptop (I2C) has no driver yet.
- USB sticks cannot be opened as storage, and the menu cannot switch the computer off.

**Not tested with this version:** any real hardware, VirtualBox, Wi-Fi, sound, USB network adapters, the installer, and the French and German layouts in a running system (their tables are tested on Linux).

**If you test it, these photos help:** the desktop; System > Hardware; System > Network; the panel with driver messages, which appears if no input arrives for a while.
