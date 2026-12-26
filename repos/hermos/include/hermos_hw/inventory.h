/*
 * HermOS hardware inventory: classification core of the hardware & network
 * cell (doc/HARDWARE.md, D-025).
 *
 * Self-contained (no libc, no Genode), like hermos_manifest/manifest.h, so the
 * same code runs inside the Genode component and in the host test
 * (tools/hardware_test).
 *
 * Input: device records taken from the reports Genode already produces
 *   - the platform driver's "devices" report: <device name type used> with a
 *     <pci-config vendor_id device_id class> sub node (hex strings "0x8086")
 *   - usb_host's "devices" report: <device name class vendor_id product_id
 *     [manufacturer] [product] [acquired]> with <config><interface class
 *     subclass protocol> sub nodes
 * Output: one entry per device: category, display name, state, driver.
 *
 * The state is derived only from evidence in those reports:
 *   PCI "used" = a driver holds the device; USB "acquired" = a client driver
 *   holds it. Nothing is guessed: a device nobody holds is "found", and if
 *   HermOS has no driver for its kind at all it is "found, no driver yet".
 */

#ifndef _HERMOS_HW_INVENTORY_H_
#define _HERMOS_HW_INVENTORY_H_

namespace Hermos { namespace Hw {

	enum class Category {
		DISPLAY, STORAGE, NETWORK, WIFI, BLUETOOTH, AUDIO, CAMERA, INPUT,
		USB_CONTROLLER, OTHER, IGNORED
	};

	enum class State {
		WORKING,        /* a driver holds the device */
		NOT_STARTED,    /* HermOS has a driver for this kind; none holds it */
		NO_DRIVER,      /* HermOS has no driver for this kind yet */
		OFF,            /* switched off by the user (set by policy, not by reports) */
		FAILED          /* driver failed (set by the monitor, not by reports) */
	};

	static inline char const *category_label(Category c)
	{
		switch (c) {
		case Category::DISPLAY:        return "display";
		case Category::STORAGE:        return "storage";
		case Category::NETWORK:        return "network";
		case Category::WIFI:           return "wifi";
		case Category::BLUETOOTH:      return "bluetooth";
		case Category::AUDIO:          return "audio";
		case Category::CAMERA:         return "camera";
		case Category::INPUT:          return "input";
		case Category::USB_CONTROLLER: return "usb";
		case Category::OTHER:          return "other";
		case Category::IGNORED:        return "ignored";
		}
		return "other";
	}

	static inline char const *state_label(State s)
	{
		switch (s) {
		case State::WORKING:     return "working";
		case State::NOT_STARTED: return "found";
		case State::NO_DRIVER:   return "no_driver";
		case State::OFF:         return "off";
		case State::FAILED:      return "failed";
		}
		return "found";
	}

	/* "0x8086", "8086", "0x0c0330" -> value; invalid -> ~0u */
	static inline unsigned long parse_hex(char const *s)
	{
		if (!s) return ~0ul;
		if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
		if (!*s) return ~0ul;
		unsigned long v = 0;
		for (unsigned n = 0; *s; ++s, ++n) {
			if (n >= 8) return ~0ul;
			char const c = *s;
			unsigned d;
			if      (c >= '0' && c <= '9') d = (unsigned)(c - '0');
			else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
			else return ~0ul;
			v = v * 16 + d;
		}
		return v;
	}

	/* vendor names for display only; unknown vendors are shown by number */
	static inline char const *vendor_name(unsigned vendor)
	{
		switch (vendor) {
		case 0x8086: case 0x8087: return "Intel";
		case 0x10ec: case 0x0bda: return "Realtek";
		case 0x2357: return "TP-Link";
		case 0x14e4: case 0x0a5c: return "Broadcom";
		case 0x1022:              return "AMD";
		case 0x1002:              return "AMD/ATI";
		case 0x10de:              return "NVIDIA";
		case 0x168c: case 0x0cf3: return "Qualcomm Atheros";
		case 0x17cb:              return "Qualcomm";
		case 0x14c3: case 0x0e8d: return "MediaTek";
		case 0x1b4b:              return "Marvell";
		case 0x144d: case 0x04e8: return "Samsung";
		case 0x15b7:              return "SanDisk/WD";
		case 0x1e0f:              return "KIOXIA";
		case 0x1c5c:              return "SK hynix";
		case 0x1af4:              return "Virtio";
		case 0x1234: case 0x1b36: return "QEMU";
		case 0x046d:              return "Logitech";
		case 0x0627:              return "QEMU";
		case 0x1d6b:              return "Linux Foundation";
		default:                  return nullptr;
		}
	}

	struct Kind { Category category; char const *label; char const *driver; };

	/*
	 * PCI class code (24 bit: class, subclass, prog-if) -> kind and the HermOS
	 * driver for it (nullptr = HermOS has none yet). Drivers listed here are the
	 * ones a HermOS build can start (run/hermos_monolith.run).
	 */
	static inline Kind pci_kind(unsigned long cls)
	{
		unsigned const c = (unsigned)(cls >> 16) & 0xff, s = (unsigned)(cls >> 8) & 0xff,
		               p = (unsigned)cls & 0xff;
		switch (c) {
		case 0x01:
			if (s == 0x06) return { Category::STORAGE, "SATA controller", "ahci" };
			if (s == 0x08) return { Category::STORAGE, "NVMe SSD",        "nvme" };
			return { Category::STORAGE, "storage controller", nullptr };
		case 0x02:
			if (s == 0x80) return { Category::WIFI,    "Wi-Fi",            "wifi" };   /* Intel, Atheros, rtlwifi */
			return               { Category::NETWORK, "Ethernet",         "nic" };
		case 0x03: return { Category::DISPLAY, "graphics", "framebuffer" };
		case 0x04:
			if (s == 0x03 || s == 0x01) return { Category::AUDIO, "audio", nullptr };
			return { Category::AUDIO, "multimedia device", nullptr };
		case 0x06: return { Category::IGNORED, "bridge", nullptr };
		case 0x05: return { Category::IGNORED, "memory controller", nullptr };
		case 0x08: return { Category::IGNORED, "system peripheral", nullptr };
		case 0x0c:
			if (s == 0x03) {
				if (p == 0x30) return { Category::USB_CONTROLLER, "USB 3 controller", "usb_host" };
				if (p == 0x20) return { Category::USB_CONTROLLER, "USB 2 controller", "usb_host" };
				return { Category::USB_CONTROLLER, "USB controller", "usb_host" };
			}
			if (s == 0x05) return { Category::IGNORED, "SMBus", nullptr };
			return { Category::OTHER, "serial bus controller", nullptr };
		case 0x0d:
			if (s == 0x11) return { Category::BLUETOOTH, "Bluetooth", nullptr };
			return { Category::WIFI, "wireless controller", nullptr };
		case 0x11: return { Category::IGNORED, "signal processing", nullptr };
		default:   return { Category::OTHER, "device", nullptr };
		}
	}

	struct Usb_iface { unsigned cls, sub, proto; };

	/*
	 * USB device -> kind, from the device class and its interface classes.
	 * Bluetooth: class E0 / subclass 01 / protocol 01 (device or interface).
	 */
	static inline Kind usb_kind(unsigned dev_class, Usb_iface const *ifaces, unsigned n)
	{
		auto is_bt = [] (unsigned c, unsigned s, unsigned p) {
			return c == 0xe0 && s == 0x01 && p == 0x01; };

		if (dev_class == 0x09) return { Category::IGNORED, "USB hub", nullptr };
		if (dev_class == 0xe0 && n == 0) return { Category::BLUETOOTH, "Bluetooth", nullptr };

		for (unsigned i = 0; i < n; ++i)
			if (is_bt(ifaces[i].cls, ifaces[i].sub, ifaces[i].proto))
				return { Category::BLUETOOTH, "Bluetooth", nullptr };

		for (unsigned i = 0; i < n; ++i) {
			switch (ifaces[i].cls) {
			case 0x03: return { Category::INPUT,   "input device",  "usb_hid" };
			case 0x08: return { Category::STORAGE, "USB storage",   nullptr };
			case 0x0e: return { Category::CAMERA,  "camera",        nullptr };
			case 0x01: return { Category::AUDIO,   "USB audio",     nullptr };
			case 0x02: case 0x0a:
			           return { Category::NETWORK, "USB network",   nullptr };
			case 0x09: return { Category::IGNORED, "USB hub",       nullptr };
			default: break;
			}
		}
		if (dev_class == 0xe0) return { Category::WIFI, "wireless device", nullptr };
		return { Category::OTHER, "USB device", nullptr };
	}

	/* a driver holds it -> working; else: driver exists -> found; none -> no driver */
	static inline State state_of(Kind const &k, bool held)
	{
		if (held)     return State::WORKING;
		if (k.driver) return State::NOT_STARTED;
		return State::NO_DRIVER;
	}

	/*
	 * Display name: "Intel Wi-Fi", or "Wi-Fi (vendor 0x1234)" when the vendor
	 * is unknown, or the USB product string when the device reports one.
	 * Writes at most cap-1 characters plus the terminating zero.
	 */
	static inline void display_name(char *out, unsigned cap, unsigned vendor,
	                                Kind const &k, char const *product)
	{
		unsigned n = 0;
		auto put = [&] (char const *s) { while (s && *s && n + 1 < cap) out[n++] = *s++; };
		auto hex = [&] (unsigned v) {
			char b[5]; static char const d[] = "0123456789abcdef";
			for (int i = 3; i >= 0; --i) { b[i] = d[v & 0xf]; v >>= 4; }
			b[4] = 0; put("0x"); put(b); };

		if (product && *product) {
			put(product);
		} else if (char const *v = vendor_name(vendor)) {
			put(v); put(" "); put(k.label);
		} else {
			put(k.label); put(" (vendor "); hex(vendor); put(")");
		}
		if (cap) out[n] = 0;
	}

} }

#endif /* _HERMOS_HW_INVENTORY_H_ */
