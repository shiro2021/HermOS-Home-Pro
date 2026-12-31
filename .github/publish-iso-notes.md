HermOS V11.20 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 52885486592 from commit 0bc4529. This is the unchanged ISO of that run, which was also boot-tested in QEMU.

**This version came out early.** The freeze test passed on 12 virtual machines (same source, before the version number was set). The live test was still running when it was published; the test of the online update itself has not run for this version. V11.19 stays on the disk next to it.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. Files and settings stay. If the new version does not start, the computer goes back to the old one by itself.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**New**
- Iris offers files for download and puts them into Videos, Music or Downloads. Its own page `w1:free` has a film and two pieces of music that may be copied and shared.
- Files is new: folders with icons, right click, new folder and text, rename, copy, move, trash. A double click opens films and music in Lyra and PDFs in Notes.
- Time zones with summer time (Settings > Time zone), also for Clock, Calendar and Notes. The first setting is Berlin.
- Protection of small laptop speakers from deep bass, off while something is plugged into the headphone socket. `hermos audio` in the Terminal shows what the sound chip reports.

**Repaired**
- Hold really stops a program. Before, a program that was just running on another processor went on (NOVA asks to try again, Genode took it for a failure).
- Reading the clock no longer holds a program for up to a second.
- The driver of the Realtek RTL8821CE Wi-Fi chip no longer dies at its start. Whether the chip then finds networks is not known yet.
- Less noise beside high tones: the mixer uses the exact time of every sample.

**Changed**
- The cut corners of the Cells are shorter. The buttons sit on them: hold and stop on the left, minimise, maximise and close on the right.
- The volume goes in steps of 10, with the volume keys in steps of 5.

**Known problems**
- Not tried on a real computer yet: the new sound chain, the built-in Wi-Fi, downloads, the new Files. Make a copy of important files before you move or delete them in Files.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- Iris has no forms, logins, images or videos in pages. Video sites such as YouTube do not work.
- USB sticks cannot be opened as storage yet. The touchpad of the N97 laptop does not work yet.
