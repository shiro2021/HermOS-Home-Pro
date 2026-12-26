HermOS V11.03 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 51826973634 from V11 commit 5c45661. This is the unchanged ISO of that run, which was also boot-tested in QEMU.

**Start:** write it to a USB stick. It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system uses about 2 GB of memory and changes no disk unless you start the installer and confirm it. The attached README explains how HermOS works and how to use it.

**Fixed**
- USB keyboards, mice and network adapters. They did not work in V11, V11.01 and V11.02: Genode 26.11 split the USB driver into a multiplexer (`usb`) and a host driver (`pc_usb_host`), and our configuration started only the host driver.
- The local AI of the installed system answers again. Its two threads shared one CPU and blocked each other.

**Tested in QEMU, with a USB keyboard and mouse and no PS/2 devices**
- Live ISO: boots, the pointer moves, a click reaches the ask bar, a typed question is answered.
- Installed system on a computer with 8 GB: boots, answers from the built-in knowledge, reads example.com through W1, and the local AI answers.

**Known problems**
- JavaScript in the W1 Browser does not work yet. Pages that need it stay unreadable.
- The touchpad of the Intel N97 test laptop (I2C) has no driver yet.
- USB sticks cannot be opened as storage, and the menu cannot switch the computer off.

**Not tested with this version:** any real hardware, Wi-Fi, sound, USB network adapters, the installer.

**If you test it, these photos help:** the desktop; System > Hardware; System > Network; the panel with driver messages, which appears if no input arrives for a while.
