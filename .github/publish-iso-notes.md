HermOS V11.24 on Genode 26.11 (NOVA, x86_64), built from commit 823a9f9.

**This is a version to try out.** It was built on 1 January 2027 without any test run: not in a virtual machine, not on a real computer.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. From V11.23 only what changed is loaded. Files and settings stay. If the new version does not start, the computer goes back to the old one by itself.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**New**
- HermOS 12 beside HermOS 11: System > Updates puts it on the disk, and you choose which one starts. HermOS 11 stays what starts by itself. Both use the same files and settings, and the next update of HermOS 11 takes the place of HermOS 12.
- Ctrl+S in Iris downloads a file.
- The film and music player is called Lira.

**Known problems**
- HermOS 12 may write to the disk for the first time; that it does so without damage is not proven.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- The touchpad of the N97 laptop does not work yet.
