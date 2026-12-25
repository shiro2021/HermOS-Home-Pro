HermOS V11.01 on Genode 26.11 (NOVA, x86_64). Built from commit d12eb35 on branch V11 by GitHub Actions run 51755518803. That run also boot-tested this ISO in QEMU with KVM. The published file is that run's ISO, unchanged.

New: W1 Browser (Agents panel, "W1 Browser"). A web browser built around HermOS's own W1 engine: address bar, search (DuckDuckGo's page without scripts), back, forward, reload, home, links, scrolling, keyboard shortcuts. It shows the text of pages (headings, paragraphs, lists, tables, links), runs no scripts, and loads no images. Each window has its own downloader (the only part with network access) and its own W1 reader cell; the browser itself never sees the page.

Also in V11.01 (since the first V11 ISO, after it was tried on a real laptop):
- No test tone. The first ISO played a 440 Hz audio self-test at every boot; on real HD Audio it was audible.
- No automatic Falkon download at boot. Falkon now starts only when you press Browser in the Agents panel.
- If no keyboard or mouse input reaches HermOS within about a minute, a panel shows the input drivers' messages (PS/2, USB, ACPI, platform). Take a photo of it; it shows why input fails on that computer.

Tested in QEMU (PASS):
- This ISO boots to the desktop; W1 Browser is in the Agents panel (run 51755518803).
- W1 Browser (test run 51749523016): opens Wikipedia's Genode page (111 blocks, 98 links), a search typed into the address bar shows DuckDuckGo results, Alt+Left goes back, Page Down scrolls. Opening maximized was fixed after that run: NOT TESTED.
- Boots to the HermOS desktop with network. No tone; Falkon does not start by itself. The input panel appears when no input is sent.
- From the earlier V11 runs: W1 web reader answers from example.com (run 51674866294); NetSurf loads example.com, and mouse and keyboard reach its address bar (run 51666465802).

Not working / not tested:
- Keyboard and touchpad on the ACEMAGIC laptop did not work with the first V11 ISO. The cause is not known yet; the new panel is there to find it. NOT FIXED.
- Falkon does not draw web page content yet.
- Audio playback: NOT TESTED.
- Wi-Fi, installation to a real disk and the installed system: NOT TESTED with this ISO.

Write it to a USB stick or boot it in a VM. The live system changes no disk unless you start the installer and confirm it.
