HermOS V11.28 on Genode 26.11 (NOVA, x86_64), built on 1 January 2027.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. From V11.23 to V11.27 only what changed is loaded (from V11.27: 4 MB). Files and settings stay. If the new version does not start, the computer goes back to the old one by itself.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**New: Silvi, the big browser**
- Chromium in a window of HermOS's own: tabs, one field for addresses and questions, a shield against advertising and trackers, HTTPS only.
- Click the globe with the golden ring. The first time she comes from the internet: 134 MB, once. After that she starts from the disk, and updates of HermOS stay small.
- She runs in a sandbox of her own: no folder of yours, no disk, no microphone.
- She needs an installed HermOS and at least 8 GB of memory are recommended.

**New in Lira**
- Radio by country: write "bulgaria" or "spain".
- No station fits? Then she shows the ones that are liked most.

**Tried:** in a virtual machine: Silvi fetched from here, started, Wikipedia, Hacker News, the pages of YouTube, tabs, a WebM video, a piece of music. Not yet tried on a real computer.

**Known problems**
- Silvi: only free video formats (WebM, VP9, AV1, Opus, Ogg); MP4 videos do not play. A YouTube video has not been seen playing yet.
- Silvi: no downloads to the disk, and nothing is kept between two starts, so you sign in again each time. If the keyboard does nothing, click into the page or the address field once. She takes about 20 seconds to start.
- This update takes the place of HermOS 12. Put it there again: System > Updates > HermOS 12. The menu at the start (11 or 12) has not been started once.
- Radio and films that come as .m3u8 do not play in Lira yet.
- HermOS 12 may write to the disk; that it does so without damage is not proven.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- The touchpad of the N97 laptop does not work yet.
