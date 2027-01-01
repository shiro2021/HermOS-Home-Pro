HermOS V11.31 on Genode 26.11 (NOVA, x86_64), built on 1 January 2027.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. From V11.23 to V11.30 only what changed is loaded (from V11.30: 2.2 MB). Files and settings stay. If the new version does not start, the computer goes back to the old one by itself. Silvi does not have to be fetched again.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**Sound and films**
- A program that had a new picture waited until the desktop had finished painting, and its sound waited with it. Programs now hand over their pictures at a door of their own and do not wait.

**Silvi, the big browser**
- When a film stops, the reason stays on the screen until you click it: what the player said, how much was still loaded and what the website answered last.

**Memory**
- Programs on computers with 4 to 8 GB get more of the memory when they need it. HermOS had counted too little.

**Tried:** in a virtual machine: a tone and a film in 1080p while the desktop painted. The tone had no gaps, but it had none with V11.30 either, and the film was not clearly better. So whether this cures the cuts seen on a real N97 laptop is not known yet. Not tried: the equaliser, Silvi's message about a stopped film, the memory on a small computer, and everything on a real computer.

**Known problems**
- Silvi: on YouTube a video can stop with an error after a minute; the cause is not known yet. Only free video formats (WebM, VP9, AV1, Opus, Ogg); MP4 videos with H.264 do not play. No downloads to the disk.
- Silvi needs an installed HermOS; 8 GB of memory are recommended.
- This update takes the place of HermOS 12. Put it there again: System > Updates > HermOS 12. The menu at the start (11 or 12) has not been started once.
- Radio and films that come as .m3u8 do not play in Lira yet.
- HermOS 12 may write to the disk; that it does so without damage is not proven.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- The touchpad of the N97 laptop does not work yet.
