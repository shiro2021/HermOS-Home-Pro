# REA targets: programs Windows users expect

**Status: TARGET LIST v1 (2026-12-03). Not locked; expected to change.**
Nothing listed here is implemented unless the "Base" column names an existing component, and even then
only that base exists, not the finished HermOS cell.

Goal: a normal user who switches from Windows finds the everyday programs they rely on, so HermOS is
usable from the first boot.

"REA" is the Clean Room flow of ROADMAP_V7 (A4): the Observer agent writes a behaviour spec of a program,
the Builder agent writes a native HermOS cell from that spec only.

## Approach

| Tag | Meaning |
|---|---|
| **Clone** | REA work: Observer spec, Builder writes a native HermOS cell |
| **Port** | Bring an existing open-source program to Genode; not REA work |
| **Exists** | Genode or HermOS already has a base component; wrap it as a HermOS cell |
| **No** | Deliberately not cloned (see the note) |

## Tier 1: day one

| Windows program | Approach | Base / notes |
|---|---|---|
| File Explorer | Clone | Extend `hermos_files`: copy/paste, drag and drop, thumbnails, search, USB sticks, zip (libarchive port) |
| Settings / Control Panel | Clone | Display, Wi-Fi, sound, date/time, users, updates, default apps |
| Task Manager | Clone | Per-cell RAM/CPU/caps from Genode `top` / trace; "End task" = Kill Mode |
| Notepad | Clone | Base: Genode `text_area`; tabs, find/replace, encodings |
| Calculator | Clone | Standard, scientific, unit converter |
| Photos (viewer) | Clone | jpeg/png/stb ports; zoom, rotate, slideshow |
| Snipping Tool | Clone | Base: `screenshot_trigger`; region capture, save, copy |
| Tray: Wi-Fi, volume, battery, clock, notifications | Clone | System cells |
| Lock screen / sign-in / user accounts | Clone | |
| Web browser (Edge) | Port | Qt WebEngine (Falkon/Morph); depot ABI blocker, ROADMAP_V7 A2 |
| PDF reader | Exists | `pdf_view` (MuPDF) |
| Media player | Port | mpv or VLC; needs an ffmpeg port (genode-world) |
| Terminal / PowerShell | Exists | bash; add tabs in the Windows Terminal style |

## Tier 2: first week

| Windows program | Approach | Base / notes |
|---|---|---|
| Word / Excel / PowerPoint | No (clone a WordPad-level editor) | Office in the browser short term; LibreOffice port long term |
| Paint | Clone | |
| Mail and Calendar | Clone | Simple IMAP/SMTP/CalDAV client (openssl, curl ports) |
| Clock/Alarms, Sticky Notes, Weather | Clone | |
| Camera | Exists | `usb_webcam`; needs a UI cell |
| Volume mixer | Exists | `mixer_gui_qt`; restyle |
| Disk Management | Clone | Reuse installer disk code (`installer_disk.h`) |
| Backup / File History | Clone | Base: `file_vault` / tresor |
| Printers and scanners | Port | CUPS / SANE; hard, not day one |

## Tier 3: compatibility

| Need | Approach |
|---|---|
| A Windows-only program | Exists: VirtualBox on Genode/NOVA. Ship a Windows VM cell with shared folders. (Wine is not possible: it needs Linux and X11.) |
| Teams, Zoom, WhatsApp, Spotify | Web versions in the browser |
| OneDrive / Dropbox sync | Clone a sync client against the public APIs |
| Games / Steam | No: not realistic natively |
| Start menu | No: the Hermes command bar and launcher fill this role |

## Priority

1. Browser port. 2. VirtualBox Windows VM cell. 3. Explorer, Settings and Task Manager clones.
Then the rest of Tier 1, then Tier 2.

## Rules for REA (EU / Germany; not legal advice)

- Observe behaviour, do not decompile. Directive 2009/24/EC Art. 6 allows decompilation only for
  interoperability; feature clones come from black-box observation and public documentation. The Builder
  never receives decompiled code (Clean Room rule, ROADMAP_V7).
- Use published file-format standards (OOXML / ECMA-376, PDF, PNG, ...) instead of analysing binaries.
- Copy no Microsoft names, icons, sounds or layouts. Every clone uses the HermOS design (DESIGN.md:
  octagon cells, carbon frame, Solar Orange focus).
- A clone is a REA Cell until reviewed: no network, no disk write, approval before it becomes a System
  Cell (ROADMAP_V7 B6b, still TO DO).
