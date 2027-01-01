HermOS V11.29 on Genode 26.11 (NOVA, x86_64), built on 1 January 2027.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. From V11.23 to V11.28 only what changed is loaded (from V11.28: 3 MB). Files and settings stay. If the new version does not start, the computer goes back to the old one by itself. Silvi does not have to be fetched again.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**Silvi, the big browser**
- Her sound is clean. In V11.28 it was distorted and full of gaps: a mistake in HermOS, not in your computer.
- Programs may use three processors instead of two, and the desktop copies their picture faster.
- Her tabs stand in the title, the black bar above them is gone. To move the window, pull the free place at the right end of the tabs.
- She keeps your sign-ins (cookies that are meant to stay) in a file on your disk, not encrypted. "Forget everything" in her menu deletes them. She keeps no history.

**Lira**
- The button YouTube opens what you look for in Silvi.

**Tried:** in a virtual machine: a test tone without a gap, a film in 1080p, the cookies after a new start, YouTube's results from Lira. Not yet tried on a real computer: this version.

**Known problems**
- Silvi: on YouTube a video can stop with an error; the reason is not known yet. Only free video formats (WebM, VP9, AV1, Opus, Ogg); MP4 videos do not play. No downloads to the disk.
- Silvi needs an installed HermOS; 8 GB of memory are recommended.
- This update takes the place of HermOS 12. Put it there again: System > Updates > HermOS 12. The menu at the start (11 or 12) has not been started once.
- Radio and films that come as .m3u8 do not play in Lira yet.
- HermOS 12 may write to the disk; that it does so without damage is not proven.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- The touchpad of the N97 laptop does not work yet.
