"""
What every component of HermOS does: name -> (other names " | ", description).

build_kb.py adds memory and network access from the run script, so they are never out of date, and
kb_test.py fails if a component of the run script or of src/app is missing here.
"""
COMPONENTS = {
 # desktop
 "desktop_builder": ("desktop | what draws the screen | what draws the desktop | desktop component",
   "It is the desktop: it draws the whole screen, places the Cells, handles mouse and keyboard, shows the ask bar and the panels, and contains the installer."),
 "theme_engine": ("theme component", "It reads theme.hid, turns the percentages in it into pixels for your screen and hands them to the desktop."),
 "bottom_dock": ("dock component", "It notices when the pointer reaches the bottom edge and tells the desktop to show the dock."),
 "agents_sidebar": ("sidebar component", "It is an early sidebar as a cell of its own. The desktop now draws the Agents panel itself."),
 "hermos_fb": ("framebuffer driver | graphics driver", "It is the graphics driver: it hands the screen memory set up by UEFI directly to the desktop, without any copying."),
 "event_to_input": ("input bridge | input distributor", "It takes the events of keyboard, mouse and touchpad from the drivers and hands them to the desktop."),
 "hermos_shell": ("old shell", "It is the shell of an early HermOS version. desktop_builder has replaced it."),
 "hermos_installer_ui": ("old installer screen", "It is the installer screen of an early HermOS version. The installer is now part of desktop_builder."),
 "hermos_installer_executor": ("old installer executor", "It is the part that wrote to the disk in an early HermOS version. The installer is now part of desktop_builder."),
 # AI
 "hermes_agent": ("hermes_agent_cpp | agent component", "It takes your question from the desktop, answers from the built-in knowledge about HermOS, or passes the question to mykee_router."),
 "mykee_router": ("mykee component | router component", "It connects HermOS with AI models: it holds the API key and sends a question to the chosen AI or to the local model."),
 "shiro_brain": ("brain component", "It runs the small local AI model. It gets questions from mykee_router and returns the answers. It exists only on the installed system."),
 "hermes_director": ("director component", "It is the first version of the Dirigent, which is meant to start workers with limited rights and watch over them."),
 "hermes_worker": ("worker component", "It is an example of a worker: a component without hardware and files that does one task for the director."),
 # web
 "w1": ("w1 component | page parser", "It reads one web page and reports its text and facts with the exact place of each. It has neither files nor a screen. A fresh one is started for every page."),
 "web_reader": ("web reader component", "It leads the reading of a web page: it lets page_fetch download it, starts a W1 cell for it, turns the result into the answer and destroys the cell."),
 "page_fetch": ("which component downloads web pages | page downloader | web page download component", "It downloads one web page at a time and checks the server's certificate. It never looks into the page, sends no cookies, and refuses addresses in your home network."),
 "web_cell": ("which cell reads the web page", "It is the empty shell in which web_reader starts the W1 cell of a page. After each page, everything in it is destroyed."),
 "web_rom": ("report_rom of the web reader", "It carries pages, questions and answers between the parts of the web reader. It is separate from report_rom so that nothing of this reaches the log."),
 "w1_browser": ("w1 browser component | iris component", "It is Iris, the web browser of HermOS: it draws pages the way W1 reads them and follows links. It never gets to see the original page."),
 "w1_script": ("which component runs javascript | javascript cell | quickjs", "It runs the scripts of a web page that needs JavaScript, in a cell without network, files or screen. Then W1 reads the result. This is a first version."),
 "search_agent": ("search agent component", "It is the prototype that lets several W1 cells read pages and compares their answers."),
 "netsurf": ("netsurf component", "It is the NetSurf web browser in a cell of its own."),
 "browser_rom": ("hermos browser files", "It holds the program files of the earlier HermOS Browser, which is not part of this image."),
 "app2": ("hermos browser | old hermos browser", "It is the cell of the earlier HermOS Browser, which is not part of this image."),
 # packages
 "depot_download": ("package download | which component downloads packages", "It downloads Genode packages and checks their signatures."),
 "depot_fs": ("package storage", "It stores downloaded packages in memory. They are downloaded again after a restart."),
 # apps
 "apps": ("app sandbox | where do apps run", "It is the sandbox for the programs you start, such as Files, Terminal and Iris. The desktop decides what runs in it."),
 "hermos_files": ("files component", "It is the Files program: it shows the folders of your data partition and opens text files."),
 "hermos_app": ("small apps component | which component runs the small apps", "It is the program file of Notes, Calendar, Clock and Calculator. Each of them runs as a component of its own and gets only what it needs."),
 "notes": ("notes component", "It is the Notes program. It sees only the folders Notes, Documents, Downloads and Trash of your data partition. PDF files are opened by hermos_pdf."),
 "hermos_pdf": ("pdf component | pdf cell | which component opens pdf files", "It opens a PDF file for Notes and hands back pictures and text of the pages. It has no network, no files and no window. A fresh one is started for every PDF and destroyed afterwards, so a malicious PDF gets nowhere."),
 "lyra": ("lyra component", "It is the program Lyra for films and music. It owns the window and plays the sound. The files are decoded by hermos_media."),
 "hermos_media": ("media component | media cell | which component decodes videos", "It decodes a film or a piece of music for Lyra with FFmpeg. It reads only the folders Videos, Music and Downloads and has no network, no window and no sound output. Lyra destroys it when it hangs."),
 "calendar": ("calendar component", "It is the Calendar program. It sees only the folder Calendar of your data partition."),
 "clock": ("clock component", "It is the Clock program with stopwatch and timer. It sees no files."),
 "calculator": ("calculator component", "It is the Calculator program. It sees no files."),
 "hermos_folders": ("folders component", "It creates the folders of the programs on the data partition before a program starts, and then has nothing more to do."),
 # system services
 "timer": ("timer component", "It gives the other components their time and timeouts."),
 "report_rom": ("report rom component | what passes messages between components", "It passes messages between components: one writes a report, another one reads it as a ROM. Its rules say who may read what."),
 "secret_rom": ("where do secrets go", "It passes secrets, namely the AI key and the Wi-Fi passphrase, to the one component that needs them. Unlike report_rom it writes nothing to the log."),
 "nic_router": ("network router | which component shares the network", "It is the network router inside HermOS: it connects the components that may use the network with the network card and keeps them apart from each other."),
 "log_tap": ("driver log component", "It passes on log lines and keeps the last ones, so System > Network can show what the Wi-Fi driver says."),
 "mixer": ("audio mixer | sound mixer", "It mixes the sound of several programs for the sound card."),
 "audio_test_tone": ("test tone", "It plays a test tone. It is only in test images."),
 "waveform_player": ("waveform player", "It produces the test tone for sound tests. It is only in test images."),
 # drivers
 "drivers": ("driver subsystem | where do the drivers run | sandbox of the drivers", "It is the sandbox of all hardware drivers. Each driver in it is a component of its own."),
 "platform": ("platform driver", "It gives each driver access to exactly its own device and nothing else."),
 "acpi": ("acpi component", "It reads the hardware description of the firmware (ACPI) for the other drivers."),
 "acpica": ("which component restarts the computer | reboot component", "It restarts the computer through ACPI."),
 "pci_decode": ("pci decode | pci component", "It lists the devices on the PCI bus for the platform driver."),
 "pc_rtc": ("clock driver | real-time clock | rtc", "It reads the clock of the computer."),
 "usb": ("usb driver | usb server", "It shares the connected USB devices among the drivers that need them, such as usb_hid and usb_net. The USB controller itself is driven by usb_host."),
 "usb_host": ("usb host driver | usb controller driver", "It is the driver of the USB controller. It hands the connected devices to usb, which shares them among the other drivers."),
 "usb_hid": ("usb keyboard driver | usb mouse driver", "It is the driver for keyboards, mice and other input devices connected by USB."),
 "ps2": ("ps2 driver | laptop keyboard driver", "It is the driver for built-in laptop keyboards and touchpads that use PS/2."),
 "event_filter": ("event filter | key layout component | what handles the keyboard", "It merges the input of all keyboards and pointers into one stream."),
 "nic": ("network card driver | ethernet driver | wired network driver", "It is the driver for wired network cards."),
 "usb_net": ("usb network driver | usb ethernet driver | tethering", "It is the driver for USB network adapters and for phones that share their connection by USB."),
 "usb_wifi": ("usb wifi stick driver component | wifi stick driver", "It is the driver for USB Wi-Fi sticks with Realtek chips. It runs isolated and reaches only the stick, no other hardware."),
 "wifi": ("wifi driver component | wireless driver", "It is the Wi-Fi driver. The code comes from Linux and runs isolated here."),
 "mac_report_rom": ("mac address component", "It passes the hardware address of the network card on to the drivers."),
 "audio": ("sound driver | sound card driver", "It is the driver for the sound card."),
 "ahci": ("sata driver | sata disk driver", "It is the driver for SATA disks."),
 "nvme": ("nvme driver | ssd driver", "It is the driver for NVMe SSDs."),
 "hermos_hardware": ("hardware cell | hardware list component", "It collects which devices were found and whether they have a driver, for the page System > Hardware."),
}

# components with a way to the internet: name -> what for; checked against the run script by kb_test.py
NETWORK = {
 "page_fetch": "web pages", "mykee_router": "the chosen AI", 
 "netsurf": "NetSurf", "nic_router": "the router itself",
}

# in the source, but not in the image
NOT_IN_IMAGE = { "hermos_shell", "hermos_installer_ui", "hermos_installer_executor", "hermes_director", "hermes_worker",
                 "agents_sidebar", "search_agent", "browser_rom", "app2", "audio_test_tone", "waveform_player",
                 "depot_download", "depot_fs" }
