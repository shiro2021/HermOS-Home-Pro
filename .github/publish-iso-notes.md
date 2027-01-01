HermOS V11.26 on Genode 26.11 (NOVA, x86_64), built on 1 January 2027.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. From V11.25 that is 2 MB; from V11.23 and V11.24 also only what changed is loaded. Files and settings stay. If the new version does not start, the computer goes back to the old one by itself.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**Repaired**
- The disk could get stuck while Lira played something from the internet. Lira, Files and other windows then stayed empty until a restart.
- The message "No keyboard or mouse input" after one minute without touching anything.

**New**
- Programs share 70 percent of the free memory. One that needs more gets more, and it goes back when the program is closed.

**Tried:** in a virtual machine, six online films one after the other in Lira, the biggest 691 MB; the disk answered after each one. Not yet tried on a real computer.

**Good to know**
- This update takes the place of HermOS 12. Put it there again: System > Updates > HermOS 12. That also brings the menu at the start.

**Known problems**
- The menu at the start (HermOS 11 or 12) has not been started once.
- What happens when programs use up the whole 70 percent is not tried. The repair of the keyboard message is not tried on its own either.
- From an album of the Internet Archive only the first piece plays.
- HermOS 12 may write to the disk; that it does so without damage is not proven.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- The touchpad of the N97 laptop does not work yet.
