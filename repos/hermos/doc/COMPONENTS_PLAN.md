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
2. **Loaded from disk, not boot modules.** The boot image must stay well under ~1 GB (V10.7 did not
   boot at ~1 GB: Bender relocation). The browser's files go into the system partition's filesystem
   (`/depot/...`), served at runtime by `fs_rom` on top of the system filesystem; the live ISO gets
   them from the ISO filesystem the same way. This is Sculpt's own mechanism.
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
6. **Bluetooth.** No Genode Bluetooth stack exists (not in genodelabs, cproc, cnuke, jschlatow, nfeske,
   alex-ab depots). Deferred.

## Order
browser (fs_rom + depot + Cell) -> audio -> camera; then one build, tested, handed out.
