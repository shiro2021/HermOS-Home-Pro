HermOS V11.12 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 51953537464 from commit 12f8308. This is the unchanged ISO of that run, which was also boot-tested in QEMU.

**Start:** write it to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. The attached README explains how HermOS works and how to use it.

**New**
- USB Wi-Fi sticks: Linux' rtl8xxxu driver on Genode's USB session, for 33 models with Realtek chips (RTL8188, 8192, 8723), among them the TP-Link 2357:010c. The driver runs in a component without access to any hardware but the stick.
- System > Network shows the networks of the built-in Wi-Fi and of the stick. You choose one; only one of the two connects at a time.
- The driver log on System > Network shows the Wi-Fi drivers' lines only.
- Shiro's answers carry his name; the System overview has more space.

**Tested in QEMU, with a USB keyboard and mouse and no PS/2 devices**
- Wi-Fi stick: a simulated RTL8188EUS and a simulated WPA2 network. HermOS finds the network, takes the password on System > Network, connects, and gets an address by DHCP. A wrong password does not connect. The password does not appear in the log.
- Live ISO: the mouse opens every program on the icon row except the installer. Notes saves a PDF, Calendar an entry, Lyra shows its film, and Iris loads wolframalpha.com with its scripts.
- Installed system on a computer with 8 GB: boots, answers from the built-in knowledge, reads example.com through W1, and the local AI answers.

**Known problems**
- The Terminal opens, but its shell stops at once (also in V11.11).
- Iris has no forms, logins, images, videos or downloads. Notes and Lyra therefore only have the files that are already on the system.
- USB sticks cannot be opened as storage.
- USB network adapters without a standard USB class work only if they are ASIX or AX88179 models; 4G/5G modem sticks with a class of their own are no longer taken.
- In the live system, notes and calendar entries are lost when you switch off.
- The touchpad of the Intel N97 test laptop (I2C) has no driver yet: use a USB mouse.
- HermOS shows the time of the computer's clock as it is; there is no time zone setting.
- NetSurf always uses the US keyboard layout. The menu cannot switch the computer off.

**Not tested with this version:** any real hardware, so no real Wi-Fi stick, no built-in Wi-Fi and no sound from a loudspeaker; also VirtualBox, USB network adapters, phone tethering, and the installer.

**If you test it, these photos help:** System > Network after a minute, whether Wi-Fi works or not; the desktop; Lyra while the film plays; System > Hardware.
