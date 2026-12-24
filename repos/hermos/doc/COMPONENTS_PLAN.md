# Browser, audio, camera (and Bluetooth): plan (2026-12-20)

Rule from the user: no new HermOS version is handed out until all of these are done. Private CI test
builds are used to compile and QEMU-test, without publishing an ISO.

## Facts (CI inspection of depot.genode.org, branch ci/inspect-sculpt-log)

* Sculpt 26.10's own index (genodelabs) has no browser. It has `bsd_audio_drv` (OpenBSD audio driver,
  Intel HD Audio), `record_play_mixer`, `waveform_player`, `usb_webcam`, `test-capture`.
* Browsers come from depot user `cproc`: `falkon` (Qt5), `falkon_qt6`, `morph_browser`, each also
  as `-jemalloc`. Newest: 2026-10-27. jschlatow publishes `falkon_qt6-jemalloc` 2026-12-16.
* `cproc/pkg/falkon` runtime: ram 2G, caps 10000; requires nic, fs config (rw), fs downloads (rw), gui,
  report shape, report clipboard, rom clipboard, rom mesa_gpu.lib.so (-> mesa_gpu-softpipe.lib.so),
  gpu, rtc, record, play, capture, rm. Its config: lwip with DHCP, qtwebengine_shm, oss audio,
  capture, software rendering (QT_QUICK_BACKEND software, --disable-gpu-compositing, --single-process).
* Size: ~330 MB unpacked; libQt5WebEngineCore.lib.so alone 148 MB, qt5_declarative_qml.tar 30 MB,
  mesa-minimal.lib.so 28 MB.

## Design

1. **Packages from the depot, verified.** CI downloads the bin archives with Genode's
   `tool/depot/download` (signature check against the depot user's pubkey), not hand-built.
2. **Downloaded at runtime, the Sculpt way (decided 2026-12-20).** The installed system image is the live
   ISO's installer payload (a boot module), so anything put into it grows the live boot image too; +330 MB
   would pass the ~1 GB limit. Instead HermOS gets a package subsystem copied from Genode's
   `gems/run/depot_download.run`: `depot_download_manager` + `depot_query` + `fetchurl` (vfs_lxip/lwip) +
   `verify` (the depot user's pubkey from `sculpt/depot/<user>/pubkey`) + `extract`, writing into
   `/depot` on the data partition (RAM in the live session); `fs_rom` serves the archives' files as ROMs;
   `depot_deploy` turns a package's runtime into a start node. The same subsystem later fetches HermOS
   system updates. (Superseded idea: The boot image must stay well under ~1 GB (V10.7 did not
   boot at ~1 GB: Bender relocation). The browser's files go into the system partition's filesystem
   (`/depot/...`), served at runtime by `fs_rom` on top of the system filesystem; the live ISO gets
   them from the ISO filesystem the same way.)
3. **Browser Cell.** Launched from the Agents panel like Files and Terminal, in the apps subsystem;
   uplink: its own nic_router domain (NAT to uplink); gpu: a software-only Gpu path; clipboard and
   shape reports via report_rom; config and downloads on the data partition (/home/.browser,
   /home/Downloads).
4. **Audio.** `bsd_audio_drv` in the drivers subsystem (PCI class 04/03, Intel HDA), `record_play_mixer`,
   play/record sessions for apps (the browser's oss device), volume on System > Audio. Risk: N97-class
   chips may run audio through the SOF DSP, which the OpenBSD driver cannot drive.
   QEMU test: `-device intel-hda -device hda-output`.
5. **Camera.** `usb_webcam` (libuvc) with a capture session; a Camera Cell showing the picture; the
   browser's capture device. QEMU test: needs a USB video device (QEMU has none built in: verified
   on real hardware or with a virtual UVC source).
6. **Bluetooth: BlueKitchen BTstack** (user's choice, 2026-12-20). Its libusb port runs on Genode's libusb
   (the same library `usb_webcam` uses); Realtek USB Bluetooth (firmware + config upload) and Intel are
   supported chipsets. One component on a USB session, a System > Bluetooth page; first goals pairing and
   HID devices, audio after the audio work. Licence: free for non-commercial use, commercial use needs a
   BlueKitchen licence. HermOS change needed: usb_net must no longer get USB class 0xe0 wholesale
   (Bluetooth radios use 0xe0 too); RNDIS phones go by subclass/protocol or vendor ids.

## NetSurf (non-Chromium browser, built into HermOS; decided 2026-12-20)

* Why: small (~5-7 MB), own layout engine, GPL-2.0; works on the live USB without a download.
  Limits: partial JavaScript (duktape) -> big web apps (Gmail, YouTube, banking) need Falkon.
* No existing Genode port (genode-world 2026-05-20 has no NetSurf/Dillo/Links/FLTK; SDL2 only in
  its legacy section).
* Sources: github.com/netsurf-browser, tags netsurf release/3.11, libnsfb 0.2.2, libcss 0.9.2,
  libdom 0.4.2, libhubbub 0.3.8, libparserutils 0.2.5, libwapcaplet 0.4.3, libnsbmp 0.1.7,
  libnsgif 1.0.0, libnsutils 0.1.1, libutf8proc 1.3.1, libnslog 0.1.3, libnspsl 0.1.7,
  nsgenbind 0.9, buildsystem 1.10, libsvgtiny 0.1.8.
* Genode already has: curl, openssl, libpng, jpeg, freetype, expat, libiconv, zlib (libports).
* Approach: the framebuffer frontend (`frontends/framebuffer`) with a new libnsfb surface "genode"
  drawing into a Gui session (no SDL); built with NetSurf's own make system against the Genode SDK
  (Goa), host tools (nsgenbind, libcss property generator) built natively in CI; network through
  curl on lwip; fonts via freetype; certificates from ca-bundle.crt (already in HermOS).
* A "NetSurf" Cell in the Agents panel, like Files and Terminal.
* Pinned commits (github.com/netsurf-browser, 2026-12-21):
  netsurf 3.11 3709818641a6, buildsystem 1.10 8c51c256bd09, libnsfb 0.2.2 d5b4c96268df,
  libcss 0.9.2 fc8e3b2fd7d8, libdom 0.4.2 e89a7bc6b504, libhubbub 0.3.8 c06131aaf151,
  libparserutils 0.2.5 6b98215cc1a4, libwapcaplet 0.4.3 de3c6ddfcb70, libnsbmp 0.1.7 907786f5c596,
  libnsgif 1.0.0 e97bc7b86f19, libnsutils 0.1.1 490205e84fad, libutf8proc 2.4.0-1 47cbe0ef5228,
  libnslog 0.1.3 5198cc541ec8, libnspsl 0.1.7 a01df2a17079, nsgenbind 0.9 ca4452dbf35a,
  libsvgtiny 0.1.8 a041b0d9978f.
* Note: library builds see CONTRIB_DIR, not GENODE_DIR (first CI try compiled nothing).
* Build method: NetSurf generates sources at build time (libcss property parsers, hubbub entities,
  nsgenbind JavaScript bindings via bison/flex, messages and framebuffer resources via host tools).
  CI step 1 runs NetSurf's own native build (TARGET=framebuffer, NETSURF_FB_FRONTEND=ram) on the
  Ubuntu runner and records every compiled .c file and generated file (make V=1); step 2 compiles
  exactly that list with Genode's toolchain as a Genode program (target app/netsurf), with Genode's
  libc, curl, openssl, freetype, libpng, jpeg, expat, iconv; plus a new libnsfb surface 'genode'
  (Gui session: framebuffer, input) replacing the 'ram' surface.
* Status 2026-12-21: native generation PASS on the GitHub runner (all 16 components, nsfb built;
  821 compile commands harvested into tools/netsurf/compile-commands.tsv). tools/netsurf/harvest.sh
  regenerates the sources into contrib/hermos-netsurf; tools/netsurf/gen_mk.py wrote
  repos/hermos/lib/mk/netsurf_*.mk (13 libraries + netsurf itself); src/app/netsurf/target.mk links
  them. Genode build of app/netsurf: PASS 2026-12-21 (run 50860130279, 878 files, 21 MB binary;
  fixes: CONTRIB_DIR path, installed header layout, strings.h, inet_aton declaration, expat for libdom,
  base library). Quick workflow: .github/workflows/netsurf-build.yml (push V10-beta:ci/netsurf-build).
* NetSurf Cell: desktop_builder APP_NETSURF (registry entry 'NetSurf' with --hermos-netsurf yes),
  lwIP DHCP via the nic_router downlink domain, CA bundle, /etc/netsurf_start_url. Boot self-test
  (--hermos-netsurf-selftest yes) opens http://example.com/ in QEMU with screenshots.
  Run 50861719587 (2026-12-21): PASS NetSurf starts in its Cell, renders its own UI (error page) into
  the hexagonal Cell, lwIP DHCP 10.0.3.3 from the downlink domain. FAIL: "Couldn't resolve host name"
  (libc had no pipe: "failed to create pipe at /new"); Cell titled "App" (slot prefix). Fixed in the
  next commit. Screenshot: dist/screens/netsurf-cell-qemu-2026-12-21.png
  Run 50895909619 (commit a9b5808): PASS http://example.com/ loaded over the real internet (DNS via
  10.0.2.3, QEMU user net), Cell titled NetSurf, Agents list 'NetSurf Running'.
  Screenshot: dist/screens/netsurf-example-com-qemu-2026-12-21.png. Open: the page was drawn at 800x600
  and scaled into the Cell (tiny text): commit 8af748d draws at the Cell's content size and follows
  resizes. Run 50930485360: PASS toolbar drawn 1:1 and sharp in the Cell; FAIL page area black because
  the resize looped 422x165 <-> 422x200 (NetSurf keeps height >= 200, gui.c:2298). Fixed in efc8ce3.
  Screenshot: dist/screens/netsurf-cell-1to1-qemu-2026-12-22.png
  Input test (CI, QEMU monitor: pointer to the URL field, click, type neverssl.com), run 50959280765:
  PASS page drawn sharp 1:1 (dist/screens/netsurf-page-1to1-qemu-2026-12-22.png), pointer on the URL
  field, keys reach NetSurf (Ctrl+A selected the page text). FAIL the click did not focus the URL
  field: the desktop forwarded only relative motion for a relative mouse, NetSurf needs positions.
  Fixed: desktop_builder also forwards the pointer's position inside the Cell.
  Run 50986568587 (attempt 2): PASS click placed the caret in the URL field, typed text went in, Enter
  navigated, a real site loaded (the test's Ctrl+A is not "select all" in NetSurf, so the typed text was
  inserted into the old URL; the resulting host answered with an Apache page). Back button enabled.
  Screenshots 540/600/840 s: dist/screens/netsurf-input-test-qemu-2026-12-22.png
  **NetSurf step: DONE (2026-12-22)** — built in, Cell, network, TLS bundle, 1:1 drawing, resize, input.
  Resources and DejaVu fonts go to netsurf_res.tar (/netsurf/res, /netsurf/fonts).

## Order
1. package subsystem (download + verify + extract + fs_rom + deploy), QEMU-tested with a small package
   -> download/verify/stage/extract PASS 2026-12-21 (dist/V10_BETA_TEST_RESULTS.md); data-partition store,
      fs_rom and deploy follow with Falkon
2. NetSurf ported and as a Cell (built in, no download) -> DONE 2026-12-22
3. browser Cell (falkon) on the package subsystem
   -> first: download test of cproc/pkg/falkon/2026-10-27 in QEMU (KVM), depot_fs 1400M
      run 51055733020: PASS signatures + downloads of cproc bin archives (openssl, nss3, mesa, libdrm,
      libc, falkon ...); FAIL it also fetched every *source* archive (qt5_webengine src) because
      `source` defaults to yes (gen_depot_query.cc:70), and depot_fs ran out of caps. No KVM on the
      runner (/dev/kvm not writable). Fixed: `source: no`, depot_fs caps 1000, 1800 s under TCG.
   -> Falkon's runtime and archive list (CI, tool/depot/download): doc/falkon/runtime-cproc-2026-10-27,
      doc/falkon/archives-cproc-2026-10-27 (69 ROMs, 2 raw + 25 bin archives).
   -> design for starting it, the Sculpt way (gems): depot_query + depot_deploy turn the pkg runtime
      into a start node whose ROMs are routed by label to an fs_rom on depot_fs (cached_fs_rom); the
      session requirements map to: nic -> nic_router downlink, gui -> its Cell, fs config/downloads ->
      data partition (RAM in live), report/rom clipboard -> report_rom, rom mesa_gpu.lib.so ->
      mesa_gpu-softpipe.lib.so, gpu -> none needed for softpipe (route to a stub if asked), rtc,
      record/play -> mixer (step 4; until then a black hole), capture -> none, rm -> parent.
   -> run 51094333628 (KVM available after the udev rule): PASS all 27 Falkon archives downloaded,
      signature-checked and committed to the store within 180 s ("installation complete").
   -> start test (--hermos-falkon yes, commit after 4933815): falkon_query/falkon_deploy/falkon_rom/
      falkon_fs/falkon_runtime in the run script, deploy ROM falkon.deploy, desktop_builder reports
      the store version ('depot') on each depot_download state change.
      run 51139882571: FAIL before boot, init schema rejects 'binary:' as a start attribute (it is a
      '+ binary' sub-node). Fixed in 8fdf829.
      run 51178330991: PASS depot_deploy generated Falkon's start node with all content-ROM routes
      once the store was complete (cproc/bin/x86_64/falkon/2026-10-22/falkon ...), falkon_runtime
      started it. FAIL falkon_rom asked for 148 MB more RAM (fs_rom copies each ROM; QtWebEngine).
      Fixed: falkon_rom 1500M, QEMU 8G, 1300 s window, screenshots up to 1200 s.
      run 51216945377: Falkon's binary loads, then FAIL "LD: jump slot relocation failed for symbol
      Genode::Node::_search_by_type(char const*) const": cproc built Falkon 2026-10-27 against a newer
      Genode ABI than HermOS's 26.08 ld.lib.so. Next: CI ABI check (netsurf-build.yml) of every cproc
      Falkon version in the Sculpt indexes against ld 26.08's symbols; otherwise HermOS moves to the
      Genode release that matches the current depot (26.11), or Falkon is built here from cproc's
      recipes against 26.08.
DECISION 2026-12-23 (user): HermOS moves from Genode 26.08 to Genode 26.11 (released 2026-11-26), the
   release matching the current depot (Sculpt 26.10 packages, cproc Falkon 2026-10-27). NOVA stays the
   kernel. All work continues on 26.11; the 26.08 ABI checks are dropped.
   DECISION 2026-12-23 (user): all changes are committed to branch V11 (from V10-beta at 145f252);
   CI runs are started with: git push -f origin V11:ci/build-v10 (quick NetSurf test: V11:ci/netsurf-build).
   26.11 status: run 51360620447 (1098e65): build + ISO PASS, boots in QEMU (KVM) to the HermOS desktop
   PASS (dist/screens/hermos-genode-26.11-first-boot-qemu-2026-12-23.png). FAIL: platform driver binary
   is pc_platform in 26.11 (no devices -> no network, no storage), mixer needs a Report route (state),
   wifi driver needs libnl.lib.so. Fixed in the next commit.
   Run 51474334058 (d602990, 2026-12-24): network link up; Falkon downloaded (27 archives, signatures
   good), deployed by depot_deploy and RUNNING in a HermOS Cell, start page drawn
   (dist/screens/falkon-on-hermos-26.11-qemu-2026-12-24.png). Open: Cell titled "App" (fixed: titled
   from the label), a second empty Cell, cookie database (mmap on the File_system config dir fails),
   page load not tested yet. Audio: pci_audio finds azalia0 [8086:2668] but "No codecs found" with
   QEMU intel-hda; same with ich9-intel-hda (azalia0 [8086:293e], "No codecs found").
   Run 51528655378 (AC97): the audio driver failed ("IPC call to an invalid object") and the network
   stalled (fetchurl stuck, DHCP repeating), probably the shared legacy interrupt of AC97 and e1000;
   back to ich9-intel-hda. QGenodeScreen sessions no longer take a Cell. HD Audio codec: open.
   dde_bsd README: the HDA driver works on real hardware and VirtualBox, in QEMU the ES1370 driver is
   used -> next audio test with QEMU -device ES1370 (after the Falkon page-load run).
   Run 51557968535 (723dac3): Falkon input PASS (click focused the Cell, Ctrl+L focused the address bar,
   typing reached it, Enter navigated to https://duckduckgo.com); page content NOT shown 130 s later
   (placeholder icon, no error in the log; softpipe rendering may be slow). The address-bar completer
   opened as a second Cell -> 98c0017: further windows of a client are popups on its Cell.
   Screenshot: dist/screens/falkon-navigation-qemu-2026-12-24.png
   Run 51587740233 (ES1370): like AC97, the audio driver died right after "probe drivers" ("IPC call
   to an invalid object") and the network stalled (0 downloads). Both legacy-interrupt cards break
   the shared interrupt line in QEMU; HD Audio (MSI) does not, but QEMU's codec is not found. Audio
   stays NOT TESTED in QEMU; the CI test goes back to ich9-intel-hda so Falkon can be tested. Open:
   pci_audio with a shared legacy interrupt (investigate on 26.11's dde_bsd irq path).
4. audio (in progress 2026-12-23): --hermos-audio yes: pci_audio (dde_bsd, OpenBSD azalia/AC97) in the
   drivers subsystem (platform policy PCI class AUDIO/HDAUDIO), record_play_mixer at the top level
   (Play/Record for applications, left/right + mic_left/mic_right), Falkon's play/record routed to it.
   --hermos-audio-selftest yes: waveform_player plays 440 Hz; CI QEMU records intel-hda/hda-duplex
   output to audio.wav and measures level and frequency. Result pending.
4. audio (bsd_audio_drv, mixer, System > Audio)
5. camera (usb_webcam, Camera Cell)
6. Bluetooth (BTstack)
then one build, tested, handed out.
