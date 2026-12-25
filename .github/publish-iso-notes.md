HermOS V11 on Genode 26.11 (NOVA, x86_64). This is the corrected V11 release. It was built from commit 60db8eb on branch V11 by GitHub Actions run 51697162444. That run also boot-tested this ISO in QEMU with KVM. The published file is that run's ISO, unchanged.

Changes from the first V11 ISO (after it was tried on a real laptop):
- No test tone. The first ISO played a 440 Hz audio self-test at every boot; on real HD Audio it was audible.
- No automatic Falkon download at boot. Falkon now starts only when you press Browser in the Agents panel.
- If no keyboard or mouse input reaches HermOS within about a minute, a panel shows the input drivers' messages (PS/2, USB, ACPI, platform). Take a photo of it; it shows why input fails on that computer.

Tested in QEMU (PASS):
- Boots to the HermOS desktop with network. No tone; Falkon does not start by itself. The input panel appears when no input is sent.
- From the previous V11 runs on the same code: W1 web reader answers from example.com (run 51674866294); NetSurf loads example.com, and mouse and keyboard reach its address bar (run 51666465802).

Not working / not tested:
- Keyboard and touchpad on the ACEMAGIC laptop did not work with the first V11 ISO. The cause is not known yet; the new panel is there to find it. NOT FIXED.
- Falkon does not draw web page content yet.
- Audio playback: NOT TESTED.
- Wi-Fi, installation to a real disk and the installed system: NOT TESTED with this ISO.

Write it to a USB stick or boot it in a VM. The live system changes no disk unless you start the installer and confirm it.
