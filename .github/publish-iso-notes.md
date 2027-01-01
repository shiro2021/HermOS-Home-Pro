HermOS V11.30 on Genode 26.11 (NOVA, x86_64), built on 1 January 2027.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. From V11.23 to V11.29 only what changed is loaded (from V11.29: 5.4 MB). Files and settings stay. If the new version does not start, the computer goes back to the old one by itself. Silvi does not have to be fetched again.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**Speed**
- Newer Intel processors may choose their own speed now, up to the highest. Until now they stayed at what the firmware had set. System shows how fast the processor works.
- The desktop has a processor of its own beside the drivers, programs have the others.

**Silvi, the big browser**
- Pages and what websites store stay on your disk (400 MB at most), not encrypted, so they do not have to be fetched again. "Forget everything" deletes them at her next start. She keeps no history.
- She waits for the network before the first page and tries again by herself.
- TCP instead of QUIC, against lost packets. She searches with Google.
- When a film stops, she says why on the screen.

**Lira**
- Radio keeps some seconds in reserve, against cuts. Of several streams of a station she takes the best one and shows its quality.

**Tried:** in a virtual machine: pages before and after a new start, films in 720p and 1080p. Not tried: the speed of the processor (no Intel processor there), the radio, and everything on a real computer.

**Known problems**
- Silvi: on YouTube a video can stop with an error after a minute; whether this version cures it is not known. Only free video formats (WebM, VP9, AV1, Opus, Ogg); MP4 videos with H.264 do not play. No downloads to the disk.
- Silvi needs an installed HermOS; 8 GB of memory are recommended.
- This update takes the place of HermOS 12. Put it there again: System > Updates > HermOS 12. The menu at the start (11 or 12) has not been started once.
- Radio and films that come as .m3u8 do not play in Lira yet.
- HermOS 12 may write to the disk; that it does so without damage is not proven.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- The touchpad of the N97 laptop does not work yet.
