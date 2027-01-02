HermOS V11.32 on Genode 26.11 (NOVA, x86_64), built on 2 January 2027.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. From V11.23 to V11.31 only what changed is loaded (from V11.31: 5.7 MB). Files and settings stay. If the new version does not start, the computer goes back to the old one by itself. Silvi does not have to be fetched again.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**Lira, the player, is new**
- Home, albums, artists, songs, films, series by season, music videos, recently added, most played, and as many playlists as you want. Playlists are normal .m3u8 files in Music/Playlists.
- She looks through Music, Videos and Downloads with all their folders, reads the details of every file once and remembers them. Covers from the files or from cover.jpg, pictures for films.
- Songs follow each other without a gap, or lie over each other for some seconds. Every song equally loud, if you like.
- Lyrics that run along, from a .lrc file beside the song. A queue, favourites, and falling asleep.
- Films: small pictures at the time bar.

**Copy and paste**
- Between Silvi, Lira and Notes, with Ctrl+C and Ctrl+V. An address of YouTube that is put into Lira opens in Silvi.

**Tried:** in a virtual machine: the library, albums, the change from one song to the next, and a text copied in Silvi and put into Lira. Not tried: everything on a real computer, and large collections in HermOS itself.

**Known problems**
- USB sticks cannot be opened yet.
- Silvi: YouTube often stops sending after one minute of a video; why it does not trust her is not known yet. On a small processor pictures of a film are lost. Only free video formats (WebM, VP9, AV1, Opus, Ogg); MP4 videos with H.264 do not play. No downloads to the disk.
- Silvi needs an installed HermOS; 8 GB of memory are recommended.
- This update takes the place of HermOS 12. Put it there again: System > Updates > HermOS 12. The menu at the start (11 or 12) has not been started once.
- Radio and films that come as .m3u8 do not play in Lira yet.
- HermOS 12 may write to the disk; that it does so without damage is not proven.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- The touchpad of the N97 laptop does not work yet.
