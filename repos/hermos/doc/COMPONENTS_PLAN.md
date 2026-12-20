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

## Order
1. package subsystem (download + verify + extract + fs_rom + deploy), QEMU-tested with a small package
2. NetSurf ported and as a Cell (built in, no download)
3. browser Cell (falkon) on the package subsystem
4. audio (bsd_audio_drv, mixer, System > Audio)
5. camera (usb_webcam, Camera Cell)
6. Bluetooth (BTstack)
then one build, tested, handed out.
