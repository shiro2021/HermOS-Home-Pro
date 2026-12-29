HermOS V11.17 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 52625608392 from commit c28aaef. This is the unchanged ISO of that run, which was also boot-tested in QEMU. V11.16 was not published; everything in it is here.

**You have V11.15?** No USB stick needed: System > Updates, then Update, then Restart. Files and settings stay.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**New**
- Icons for MyKee, Hermes, the local AI and the web reader. Below every running program and component are two buttons: hold and stop. Hold pauses it, a click on the icon starts it again.
- Terminal: `hermos test` tests all parts one after another, `hermos status` lists them, `hermos start`, `hold` and `stop` with a name control them, `hermos wifi` shows the messages of the built-in Wi-Fi.

**Changed after the first test of an installed V11.15 on an Intel N97 laptop** (films stuttered, the mouse lagged, sound was very low)
- Pictures are written to the screen memory in a faster way (write-combined).
- The work is spread over the processor cores; before, everything ran on the first one. The local AI and the programs give way to the desktop and the drivers.
- A film redraws only its own area, not the whole desktop.
- The sound chip's volume is set, and the sound has a larger reserve against gaps.
- Maximized windows no longer reach under the navigation rail on wide screens. The handle of the left panel is at the edge of the screen.
- Shiro's answer box is solid and has an x.

**Tested in QEMU:** start, hold and stop by mouse clicks; `hermos test`; every program on the icon row; a simulated USB Wi-Fi stick with WPA2; an installed system that answers questions and reads a web page. The update path was tested with a test build made one commit earlier: installation over an older HermOS, update by clicks, a power cut while writing, a destroyed version, a version that does not start.

**Known problems**
- Whether films, mouse and sound are really better can only be seen on a real computer. That has not been checked yet.
- `hermos test` may report the graphics card as "found, but it does not run". The picture comes from the firmware; there is no own graphics driver yet.
- A question asked while MyKee is stopped is answered after its next start.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- Iris has no forms, logins, images, videos or downloads. Video sites such as YouTube do not work.
- USB sticks cannot be opened as storage. The built-in Realtek Wi-Fi and the touchpad of the N97 laptop do not work yet.
- There is no time zone setting. The menu cannot switch the computer off.
