HermOS V11.22 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 53019962919 from commit f81b2e9.

**This is a version to try out.** It was released on 31 December 2026 without the usual long tests. It started in a virtual machine and answered questions there; the endurance test, the film test and a test on a real computer were not done with this build.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. Files and settings stay. If the new version does not start, the computer goes back to the old one by itself.

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI (in legacy BIOS mode the screen stays black) and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**New**
- Louder: the sound chip runs at its full level for headphones and line out, and Lyra starts at 100 %. **Turn the volume down before the first song.** The built-in speakers of a laptop get only the small part of it.
- System > AI: DeepSeek, and one line that says which country each company comes from.
- System > AI: Tab shows a key while it is typed. A refused key can be corrected instead of typed again.
- When another AI answers, somebody comes to greet you: Monsieur, Madame or Shiro, ten costumes each. A click sends them away.

**Repaired**
- An open key or password field in System took all letters, so Notes and other programs got none.

**Changed**
- Lyra collects 0.7 seconds of sound before it begins, reads ahead, and prepares its memory first. It writes down how often the sound ran dry in the first 12 seconds.
- The file system goes before the programs that wait for it.

**Known problems**
- Cuts in the sound during the first seconds of a first play were heard on a real laptop with V11.21. The cause is not proven, so they may still be there.
- "Hermes Agent" answers questions; it cannot act, remember or be taught yet.
- There is no copy and paste between programs.
- Updates are protected by HTTPS and a checksum, but not signed yet, and still contain the whole system (about 570 MB).
- Iris has no forms, logins, images or videos in pages. USB sticks cannot be opened as storage. The touchpad of the N97 laptop does not work yet.
