HermOS V11.21 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 52977369012 from commit b193f1d. This is the unchanged ISO of that run, which was also boot-tested in QEMU.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. Files and settings stay. If the new version does not start, the computer goes back to the old one by itself.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**Sound (the reason for this version)**
- V11.20 sounded bad on a real laptop. The time of every block of sound was guessed; now it is counted, and the clock follows the sound chip so slowly that nobody hears it.
- Films with surround sound were added up too loud and cut off. They are mixed properly now.
- The mixer no longer takes away treble.
- Lyra decodes sound first and keeps some in store. Full screen no longer interrupts the sound.
- The sound driver and the mixer go before the desktop, the desktop before the programs.

**Repaired**
- A double click in Files plays the film, the music or opens the PDF. In V11.20 it did nothing.
- Mouse and keys go only to the window in front. Before, a click in System could also hit a program hidden behind it.
- Wi-Fi tries the stored network again when the router answers late, instead of saying "wrong passphrase". Networks of an unplugged Wi-Fi stick disappear.

**New**
- System > AI: ChatGPT, Claude, Gemini, Mistral or OpenRouter, each with your own key. The provider bills you for the questions. The addresses were tested with a wrong key; real answers were not.
- Iris understands `free films` and opens the page with the film and the music.
- The desktop says when a download has ended.

**Kernel**
- A repair from Genode's NOVA (3 December 2026): with certain amounts of memory, two tables of the kernel could overlap by up to 24 bytes.

**Measured in QEMU:** a film of one minute, recorded at the virtual sound card. With nothing else to do: 1440 of 1440 pictures, no hole in the sound, no jump in the pitch. With three other programs busy all the time: one hole of 0.25 seconds, 49 pictures skipped. The endurance test passed on 12 of 12 virtual machines. The updater of V11.20, which installs this version, passed its test with a power cut, a destroyed system and a broken update.

**Known problems**
- This release replaces a first V11.21 that was online on 31 December 2026 from 14:36 to about 16:00, without the kernel repair. A computer that installed that one is not offered this one; everything else is the same.
- The new sound has not been heard on a real computer yet.
- On a very busy computer pictures of a film are skipped, and a short hole in the sound is possible.
- Updates are protected by HTTPS and a checksum, but not signed yet, and still contain the whole system (about 570 MB).
- Iris has no forms, logins, images or videos in pages. Video sites such as YouTube do not work.
- USB sticks cannot be opened as storage yet. The touchpad of the N97 laptop does not work yet.
