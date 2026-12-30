HermOS V11.19 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 52771399573 from commit 4906868. This is the unchanged ISO of that run, which was also boot-tested in QEMU. V11.18 was not published; everything in it is here.

**You have V11.15 or V11.17?** No USB stick needed: System > Updates, then Update, then Restart. Files and settings stay.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**The freeze of V11.17**
- V11.17 can stand still completely, usually when a program opens. A test in QEMU reproduced such a freeze: a bug in the NOVA kernel sent one processor into an endless loop when programs start and end on several processors. The kernel is repaired. In the same test 3 of 4 machines froze with the old kernel and none of 8 with the repaired one.
- An Intel N97 laptop froze with the same symptoms. That it was the same bug is likely, but not confirmed. The CPU priorities of V11.17, the first suspect, are also gone.
- Technical note, patch and test: https://github.com/shiro2021/HermOS-Home-Pro/tree/nova-freeze-report
- Ctrl+Alt+Del restarts HermOS when the desktop hangs. Windows key + K closes the program in front.

**New**
- Devices opens the hardware list. Settings changes the keyboard layout and the sound volume, restarts the computer and switches it off (second click to confirm).
- `hermos wifi` in the Terminal also shows what the Wi-Fi drivers wait for.

**Changed**
- Sound: Lyra hands it over with exact timing and 60 ms ahead of time; the first second was distorted before. The sound driver keeps five blocks in reserve instead of one.
- The panel on the right stands at the edge of wide screens. In enlarged System windows the title and the close button no longer lie on the cut corners. The greeting follows the time of day.
- The hardware list no longer calls Bluetooth and a Wi-Fi chip without a network interface "working". `hermos test` no longer counts graphics without an own driver as a failure.
- A question asked while MyKee is stopped is not answered later.

**Seen on real hardware (Intel N97 laptop):** the update by click from V11.15 to V11.17 over Wi-Fi; `hermos test` of V11.17 with 21 passed, 1 failed (the graphics line above), 5 not tested.

**Tested in QEMU:** every program on the icon row; Lyra with 4 processors at 1920x1080; Settings, volume, switching off; Ctrl+Alt+Del; start, hold and stop; `hermos test`; a simulated USB Wi-Fi stick; the update by clicks, also with a power cut while writing, a destroyed version and a version that does not start.

**Known problems**
- The changed sound driver finds no sound chip in QEMU, so sound from a loudspeaker has not been checked with this version.
- Switching off has only been checked in QEMU.
- Hold does not always stop a program: in 2 of 12 test runs one went on running.
- The clock shows the time of the computer's clock as it is; there is no time zone setting.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- Iris has no forms, logins, images, videos or downloads. Video sites such as YouTube do not work.
- USB sticks cannot be opened as storage. The built-in Realtek Wi-Fi and the touchpad of the N97 laptop do not work yet.
