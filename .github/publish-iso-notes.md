HermOS V11.02 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 51807829086 from V11 commit 4bf83d5. This is the unchanged ISO of that run, which also boot-tested it in QEMU.

**Start:** write it to a USB stick. It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system uses about 2 GB of memory and changes no disk unless you start the installer and confirm it.

**New**
- Shiro answers questions about HermOS and each of its components from built-in knowledge: offline, at once, without an AI model. Type `help` or `list all components` into the ask bar.
- Falkon is gone. The installed system reserves about 3.8 GB of memory instead of 9.2 GB.
- After a web page that never finishes loading, the web reader works again.

**Tested in QEMU**
- Live system: boots to the desktop with network.
- Installed system on a computer with 8 GB: boots, answers from the built-in knowledge, reads example.com through W1.

**Known problems**
- Built-in keyboard and touchpad of an Intel N97 laptop did not work with V11. Not fixed.
- JavaScript in the W1 Browser does not work yet.
- The local AI model of the installed system did not answer within two minutes.

**Not tested with this version:** any real hardware, Wi-Fi, sound, the installer.

**If you test it, these photos help:** the desktop; the panel with driver messages, which appears if no input arrives for about a minute; System > Hardware and System > Network.
