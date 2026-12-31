HermOS V11.23 on Genode 26.11 (NOVA, x86_64), built by GitHub Actions run 53042305632 from commit 99f7183.

**You have V11.15 or newer?** No USB stick needed: System > Updates, then Update, then Restart. Files and settings stay. If the new version does not start, the computer goes back to the old one by itself. This is the last update that loads the whole system (about 560 MB).

**New installation:** write the ISO to a USB stick (this erases the stick). It needs UEFI and Secure Boot off. The live system changes no disk unless you start the installer and confirm it. "Whole disk" erases everything on the disk.

**New**
- **Agents** (System > Agents, or a click on the Hermes card): write in one sentence what an agent should do and when. Hermes writes a plan with the AI you chose; he exists only after your yes, and may do exactly the steps of the plan. Work now, pause, delete, diary. Steps so far: read a web page, search the internet, ask the AI, read and write notes, remember something, show a message. It needs the key of an AI (System > AI), and each question is billed to that key.
- **Small updates:** from the next version on, HermOS loads only what changed, puts the new system together from the one that runs, and checks it before it is used. System > Updates shows the size before the click.
- **Bottom bar:** a button for each open or minimised window; display, sound, network, and clock open their pages.
- **HermOS menu:** a click on HermOS, or the Windows key: programs, places, restart, switch off (with a second click).
- **Look:** nine colours, five wallpapers, glow, and frame line, seen at once and kept.

**Changed**
- The built-in speakers of a laptop get nearly the full level of the sound chip; the deep bass still stays out.
- The answer window names the AI that answered. The second row of icons and the small buttons on the desktop are gone. Windows with invented content were removed.

**Tested** in virtual machines: installation, update between two different builds with the plug pulled while writing, a broken version that goes back by itself, bar, menu, look, and an agent from the sentence to his note (with a stand-in for the AI). **Not tested:** this build on a real computer, and the agents with a real AI.

**Known problems**
- The first agents with a real AI may write plans that Hermes refuses, or misunderstand a sentence.
- There is no copy and paste between programs. The colour does not reach the inside of programs yet; no own wallpaper picture, no text size.
- Updates are protected by HTTPS and a checksum, but not signed yet.
- Iris has no forms, logins, images or videos in pages. USB sticks cannot be opened as storage. The touchpad of the N97 laptop does not work yet.
