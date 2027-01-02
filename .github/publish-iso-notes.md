HermOS V11.33 on Genode 26.11 (NOVA, x86_64), built on 2 January 2027.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. From V11.23 to V11.32 only what changed is loaded (from V11.32: 3 MB). Files and settings stay. If the new version does not start, the computer goes back to the old one by itself. Silvi does not have to be fetched again.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**USB sticks and disks**
- Plug one in: after a few seconds it is a folder of its own in Files, under "USB". Its music and films are in Lira beside your own, with covers and albums.
- FAT32 and exFAT, which is what most sticks have. Up to four at the same time.
- It can be pulled out at any time. Nothing can be damaged, because HermOS only reads sticks so far: copy from a stick to Home works, the other way not yet.
- Files opens music and films from folders inside folders too.

**Tried:** in a virtual machine, with a FAT32 stick, an exFAT stick and a card reader without a card: found, read, played, pulled out in the middle of a song, plugged in again. Not tried: a real stick on a real computer.

**Known problems**
- USB sticks: no writing yet, and no sticks in the Windows format NTFS. HermOS says so when one is plugged in.
- Silvi: YouTube often stops sending after one minute of a video; why it does not trust her is not known yet. On a small processor pictures of a film are lost. Only free video formats (WebM, VP9, AV1, Opus, Ogg); MP4 videos with H.264 do not play. No downloads to the disk.
- Silvi needs an installed HermOS; 8 GB of memory are recommended.
- This update takes the place of HermOS 12. Put it there again: System > Updates > HermOS 12. The menu at the start (11 or 12) has not been started once.
- Radio and films that come as .m3u8 do not play in Lira yet.
- HermOS 12 may write to the disk; that it does so without damage is not proven.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- The touchpad of the N97 laptop does not work yet.
