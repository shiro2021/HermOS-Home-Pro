HermOS V11 on Genode 26.11 (NOVA, x86_64). Built from commit be870e3 on branch V11 by GitHub Actions run 51674866294. That run also boot-tested this ISO in QEMU with KVM; the published file is that run's ISO, unchanged.

Tested in QEMU (PASS):
- Boots to the HermOS desktop, with network (DHCP, real internet through QEMU).
- W1 web reader: a web address and a question typed into the ask bar are answered word for word from the page (example.com, 1 fact). The page was fetched by page_fetch and read in a W1 cell of its own.
- NetSurf (built in, NetSurf Cell): loads http://example.com/; mouse and keyboard reach the address bar (separate test, run 51666465802).
- Falkon (Browser entry in the Agents panel): downloaded from depot.genode.org (signatures checked), started in its own Cell; keyboard and mouse work and it navigates.

Not working / not tested:
- Falkon does not draw web page content yet (a placeholder icon stays, also after 7 minutes in QEMU).
- Audio: NOT TESTED. In QEMU the HD Audio driver finds no codec, and the other QEMU sound cards stop the network.
- Not tested on real hardware by a person yet. Wi-Fi, NVMe/USB, installation to a real disk and the installed system are NOT TESTED with this ISO.

Write it to a USB stick or boot it in a VM. The live system changes no disk unless you start the installer and confirm it.
