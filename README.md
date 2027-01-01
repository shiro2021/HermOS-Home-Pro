# HermOS

**A More Human Computer**

HermOS is an operating system of its own. It is not Linux and not Windows. You say what you want, HermOS shows you a way, and **you always decide**.

> **HermOS V11.20 is an early version for testing.** Please don't use it as your only system yet.

![The HermOS desktop: the W1 web reader answers a question about example.com](https://raw.githubusercontent.com/shiro2021/HermOS-Home-Pro/V11/dist/screens/hermos-v11.03-qemu-2026-12-25.jpg)

**Download:** [Releases](https://github.com/shiro2021/HermOS-Home-Pro/releases)

- [How HermOS works](#how-hermos-works)
- [Try it from a USB stick](#try-it-from-a-usb-stick)
- [Use it](#use-it)
- [Install it](#install-it)
- [What doesn't work yet](#what-doesnt-work-yet)
- [Test it and report](#test-it-and-report)
- [For developers](#for-developers)

## How HermOS works

### Everything lives in its own room

On most computers, a program can reach far more than it needs: your files, the network, other programs. HermOS turns this around. Every part runs in its own closed room, a **Cell**, and gets only what it needs for its job.

- The keyboard driver can't reach the internet.
- The part that reads a web page has no network, no files and no screen.
- If one Cell crashes, the others keep running.

There are no pop-ups asking for permission. A Cell that was never given the network has no way to reach it.

### The layers

```
  You
   |
  Desktop         ask bar, Agents panel, Cells
   |
  Shiro           answers and suggests, cannot change the system
   |
  Programs        Files, Notes, Calendar, Clock, Calculator, Lira (films and
                  music), Iris (web browser), Terminal, web reader, NetSurf
   |
  Services        network router, reports, sound mixer
   |
  Drivers         USB, disk, network, Wi-Fi, sound: each one on its own
   |
  Genode 26.11    gives every part its rights and its share of memory
   |
  NOVA            the kernel: very small, it only separates and connects
   |
  Your computer
```

[Genode](https://genode.org) and NOVA are open source. The desktop, the W1 web engine and Shiro's knowledge are HermOS's own.

### What happens when you read a web page

Type `example.com what can i use this domain for` into the ask bar:

1. **page_fetch** downloads the page. It has the network, but doesn't understand the page.
2. **W1**, HermOS's own web engine, reads it in a new Cell. It understands the page, but has no network.
3. You see the sentences that answer your question, **word for word from the page**.
4. The Cell is destroyed.

So a harmful page is stuck in a room without a door, and that room is gone as soon as the answer is there.

### What happens when you ask Shiro

1. **Is it about HermOS?** Shiro answers from built-in knowledge, offline and at once. No AI model is involved. If your question is unclear, Shiro offers the closest topics instead of guessing.
2. **Anything else?** On the installed system, a small AI on your own computer answers. It can be wrong, and HermOS says so below the answer. The live USB does not include this AI.
3. **With your own Claude key**, entered in System > Security, such questions go to Claude over the internet. Without a key, they never leave your computer.

## Try it from a USB stick

**You need**

- a 64-bit PC with UEFI and at least 4 GB of memory
- an empty USB stick
- a USB mouse, because many touchpads have no driver yet

**Steps**

1. Download the ISO file from the [releases page](https://github.com/shiro2021/HermOS-Home-Pro/releases).
2. Write it to the USB stick, for example with balenaEtcher. **This erases the stick.**
3. In the firmware settings of the computer, choose UEFI start and turn off Secure Boot. In legacy BIOS mode the screen stays black.
4. Plug in the USB mouse and start the computer from the stick.

HermOS now runs from the stick. **It changes nothing on your disk** unless you start the installer and confirm its plan. When you switch the computer off, everything you did in the live system is gone.

## Use it

**The ask bar** is in the middle of the screen. Click it, type, press Enter:

| Type this | What happens |
|---|---|
| `help` | shows what Shiro can do |
| `what is a cell` | Shiro explains it |
| `list all components` | shows what HermOS is made of |
| `example.com what can i use this domain for` | reads the page and answers from it |

**The icon row** at the top starts the programs. A small orange line marks a running one; one more click brings it to the front.

| Program | What it does |
|---|---|
| Files | shows your folders |
| Notes | writes notes and saves them as PDF; reads PDFs, highlights, writes and draws on them |
| Calendar | days and appointments, without reminders |
| Clock | clock, stopwatch, timer (without a sound) |
| Calculator | brackets, percent, roots, last results |
| Lira | plays films (MP4, MKV, WebM, AVI) and music (MP3, FLAC, OGG, Opus, M4A, WAV) |
| Iris | the web browser |
| Terminal | a shell for your files |

Every program runs in a Cell of its own. PDFs, films and music are opened by another, locked Cell without network and window, because such files are often used for attacks.

**The Agents panel** on the right shows what is running.

**The left dock** appears when you move the mouse to the left edge. NetSurf is there too, a second browser for simple pages with images.

**Keyboard:** English (US), French (AZERTY) or German (QWERTZ). Open System > Users and click the Keyboard row, or choose it in the installer. NetSurf still uses the US layout.

**The System Cell** shows your hardware, storage, network and more.

**Internet:** plug in a network cable, or open System > Network, click your Wi-Fi and type its password. USB Wi-Fi sticks with common Realtek chips (RTL8188, 8192, 8723) work the same way; with a stick and a built-in chip, you choose which one to use.

**Iris**, the HermOS web browser (W1 engine), shows web pages as clean text with links. Type an address, or words to search for. Pages that need JavaScript get their scripts run in a cell of their own; what the scripts load is downloaded for them.

| Keys | Action |
|---|---|
| Meta + K | close the front Cell at once, even if it hangs |
| Ctrl + Alt + Del | restart the computer, also when the desktop hangs |
| Meta + D | hide or show all Cells |
| Meta + A | Agents panel |
| Meta + L | left dock |
| Meta + B | bottom bar |
| Meta + arrow keys | snap a Cell to half of the screen |
| Ctrl + L, Alt + Left, F5 | Iris: address, back, reload |

Meta is the key with the Windows logo.

## Install it

**The installer was tested in the QEMU simulator, and V11.15 also on one real laptop (Intel N97, whole disk).** Only use a computer whose disk you can afford to lose. You need 8 GB of memory and a disk of at least 16 GB.

1. **Back up your data.**
2. Start **Install HermOS**.
3. Choose the disk, and then the whole disk, free space, or one partition to replace. **The whole disk means everything on it is erased.**
4. Read the plan. Nothing is written before you confirm it.

### Start, hold, stop

Below every running program at the top are two small buttons. **Hold** freezes the program: it uses no processor time, keeps its memory and its window, and goes on exactly where it was when you click the button again. **Stop** ends it and gives its memory back. Save your work before you stop a program.

The second row shows the components behind the programs: **MyKee** (passes questions to Claude or to the local AI), **Hermes** (the agent that answers you), **Local AI** (only on an installed HermOS), and the **Web reader**. You can start, hold and stop them the same way. They all start again with the computer. The parts HermOS stands on, such as disk, screen, keyboard and network, have no icon: without them you could not click "start" again.

### Test everything

Open the Terminal and type `hermos test`. HermOS then opens every program, puts it on hold, lets it continue, and closes it again. It also restarts the components, asks a question, reads a web page, looks for an update, and lists your hardware. Every line says PASS, FAIL, or why something was not tested. `hermos test > /home/report.txt` keeps the list on an installed HermOS. `hermos` alone shows the other commands: `status`, `start`, `hold` and `stop`.

### Updates

An installed HermOS (V11.15 or newer) looks for a new version when you click it on **System > Updates**. If there is one, you see its size and what is new. **Update** downloads it, checks it and writes it next to the running version; **Restart** starts it. Your files and settings stay. If the new version does not start, switch the computer off and on: the old one comes back. If a version breaks later, the third start takes the other one by itself. Older installations need one new installation first. The live USB cannot update itself.

Your files are not encrypted, and there is no login. Anyone with access to the computer can read them.

## What doesn't work yet

- **Web:** YouTube, online banking, webmail and other sites that need forms or logins. JavaScript is a first version: some pages work, others stay empty. Iris shows no images.
- **Input:** many laptop touchpads. Some built-in keyboards may not work.
- **Programs:** Linux and Windows programs don't run on HermOS.
- **Getting files in:** Iris can't download files yet and USB sticks can't be opened, so Notes and Lira mostly have only what you made in HermOS, and a welcome film.
- **Devices:** Bluetooth, camera, printers, USB sticks as storage, graphics acceleration. Films are decoded by the processor, so large ones may stutter.
- **System:** sleep, and switching off from the menu. To switch off, hold the power button.
- **Not confirmed on real computers with V11:** Wi-Fi and sound. Both have drivers.

## Test it and report

These photos help the most:

1. the desktop after the start
2. System > Hardware
3. System > Network
4. the panel with driver messages, which appears by itself if no input arrives for a while

Please add the model of the computer, and whether the USB mouse, the built-in keyboard, the touchpad and the network worked. You can report it under [Issues](https://github.com/shiro2021/HermOS-Home-Pro/issues).

## For developers

| Path | Contents |
|---|---|
| `repos/hermos/src/` | the HermOS components: desktop, Shiro, W1, web reader, Iris (w1_browser), installer |
| `repos/hermos/run/` | Genode run scripts, `hermos_monolith.run` builds the whole system |
| `repos/hermos/doc/` | design documents, for example `W1.md` and `SECURITY.md` |
| `tools/` | build and release scripts |
| `.github/workflows/build-v10.yml` | the complete build and the boot tests in QEMU |

Development happens on the branch `V11`. The workflow file shows every build step, from the Genode sources and tool chain to the finished ISO. Each release says which run built and tested it.
