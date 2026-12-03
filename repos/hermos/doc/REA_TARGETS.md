# REA targets: making the move from Windows a no-brainer

**Status: TARGET LIST v2 (2026-12-03). Not locked; expected to change.**
Nothing listed here is implemented unless the "Base" column names an existing component, and even then
only that base exists, not the finished HermOS cell.

## Principle

HermOS is **not a Windows clone**. Windows is the old way of using a computer: the human finds the
program, learns its menus and manages files, windows and settings by hand. HermOS levels that up: the
human states the intent, and HermOS picks the simplest reliable mechanism (master prompt, section 2).

Most people are used to Windows, though. So the goal of this list is a **transition with nothing to
miss**:

1. Every everyday **task** a Windows user does has a HermOS way to do it from the first boot.
2. The HermOS way is **intent first** ("show me last week's photos", "free up space", "connect to the
   hotel Wi-Fi") and is handled by Hermes through scoped capabilities.
3. A **familiar entry point** exists next to it (a files cell, a settings cell, a task view), so a new
   user is never stuck. It uses the HermOS design, not the Windows look.
4. Whatever cannot be replaced runs in a **Windows VM cell** (VirtualBox on Genode) until it can.

REA ("Clean Room" flow, ROADMAP_V7 A4: the Observer writes a behaviour spec, the Builder writes a native
cell from it only) studies **what users get done** with Windows programs, not how those programs look.
The output is a HermOS cell for the task, not a copy of the program.

## Approach tags

| Tag | Meaning |
|---|---|
| **Cell** | New native HermOS cell; REA supplies the task/behaviour spec |
| **Port** | Bring an existing open-source program to Genode; not REA work |
| **Exists** | Genode or HermOS already has a base component; wrap it as a HermOS cell |
| **VM** | Runs in the Windows VM cell |
| **No** | Deliberately not provided (see the note) |

## Tier 1: day one

| Task (Windows program people know) | HermOS way (intent) | Familiar entry point | Approach / base |
|---|---|---|---|
| Find, open, copy, move files (Explorer) | "Find the contract from March", "put these on my USB stick" | Files cell | Cell; extend `hermos_files`; zip via libarchive port |
| Change settings (Settings, Control Panel) | "Make the screen brighter", "connect to Wi-Fi X" | Settings cell | Cell |
| See what is running, stop it (Task Manager) | "Why is it slow?", "stop that" | Cells view: RAM/CPU/caps per cell | Cell; Genode `top`/trace; stop = Kill Mode |
| Write a note (Notepad) | "Note this down" | Text cell | Cell; base Genode `text_area` |
| Calculate (Calculator) | Ask Hermes / command bar | Calculator cell | Cell |
| Look at photos (Photos) | "Show the photos from the holiday" | Photo cell | Cell; jpeg/png/stb ports |
| Capture the screen (Snipping Tool) | "Capture this" | Shortcut + capture cell | Cell; base `screenshot_trigger` |
| Wi-Fi, volume, battery, clock, notifications (tray) | Spoken or typed intent | Status cells | Cell |
| Sign in, lock, user accounts | | Lock/sign-in cell | Cell |
| Browse the web (Edge) | "Open my bank", "find X" | Browser cell | Port: Qt WebEngine (Falkon/Morph); depot ABI blocker, ROADMAP_V7 A2 |
| Read PDFs | "Open the invoice" | PDF cell | Exists: `pdf_view` (MuPDF) |
| Play music and video | "Play my playlist" | Media cell | Port: mpv or VLC; needs an ffmpeg port (genode-world) |
| Command line (Terminal, PowerShell) | | Terminal cell with tabs | Exists: bash |

## Tier 2: first week

| Task (Windows program people know) | HermOS way (intent) | Familiar entry point | Approach / base |
|---|---|---|---|
| Documents, spreadsheets, slides (Office) | "Draft a letter to …" | Office in the browser; simple writer cell | No full clone; LibreOffice port long term; VM for files that need real Office |
| Draw, edit images (Paint) | "Crop this", "make it smaller" | Image editor cell | Cell |
| Mail and calendar (Outlook) | "What's on tomorrow?", "answer Anna" | Mail/calendar cell | Cell: IMAP/SMTP/CalDAV (openssl, curl ports) |
| Alarms, sticky notes, weather | "Remind me at 8" | Small cells | Cell; Hermes procedures (deterministic, no AI call each time) |
| Camera | | Camera cell | Exists: `usb_webcam` |
| Sound mixer | "Quieter" | Mixer cell | Exists: `mixer_gui_qt`, restyle |
| Disks (Disk Management) | "How full is my disk?" | Disk cell | Cell; reuse `installer_disk.h` |
| Backup (File History) | "Back up my documents every night" | Backup cell; rollback | Cell; base `file_vault` / tresor |
| Print and scan | "Print this" | Print dialog | Port: CUPS / SANE; hard, not day one |

## Tier 3: compatibility

| Need | Approach |
|---|---|
| A Windows-only program | **VM**: Windows VM cell (VirtualBox on Genode/NOVA) with shared folders, started like any cell. Wine is not possible (needs Linux and X11). |
| **Games** | **PARKED** (2026-12-03): not worked on for now. Direction when resumed: VM. Limits to test before promising anything: the VM's 3D/GPU acceleration on Genode, and anti-cheat software that refuses to run in VMs. Expect older and lighter games to work first; GPU passthrough would be a separate, later project. NOT TESTED. |
| Games, long-term idea (2026-12-03) | **Browser** route, "one day": cloud gaming (e.g. GeForce Now, Xbox Cloud Gaming) streams native games into a browser tab, plus WebGL/WebGPU browser games. Needs a browser engine on Genode with fast (ideally hardware) video decode, WebRTC and low-latency input, WebGL/WebGPU over Genode GPU drivers (Mesa), and possibly licensed DRM (Widevine), likely the hardest part. Builds on the browser port (priority 1). Idea only. |
| Teams, Zoom, WhatsApp, Spotify | Web versions in the browser cell |
| OneDrive / Dropbox sync | Cell: sync client against the public APIs |
| Start menu | **No**: the Hermes command bar and launcher replace it |
| Taskbar, window juggling | **No** copy: octagon cells, rail and dock are the HermOS way |

## First-run "Coming from Windows" guide (to build)

A short, skippable guide on the first boot: "On Windows you did X. In HermOS, say it or press Y."
Covers the ten most common tasks above and offers to import the user's files from the old Windows disk
(read-only, with approval).

## Priority

1. Browser port. 2. Windows VM cell (for Windows-only programs; gaming is parked). 3. Files, Settings and Cells-view cells.
4. "Coming from Windows" guide. Then the rest of Tier 1, then Tier 2.

## Rules for REA (EU / Germany; not legal advice)

- Observe behaviour and user tasks, do not decompile. Directive 2009/24/EC Art. 6 allows decompilation
  only for interoperability. The Builder never receives decompiled code (Clean Room rule, ROADMAP_V7).
- Use published file-format standards (OOXML / ECMA-376, PDF, PNG, ...) instead of analysing binaries.
- Copy no Microsoft names, icons, sounds or layouts. Every cell uses the HermOS design (DESIGN.md:
  octagon cells, carbon frame, Solar Orange focus).
- A new cell is a REA Cell until reviewed: no network, no disk write, approval before it becomes a
  System Cell (ROADMAP_V7 B6b, still TO DO).
