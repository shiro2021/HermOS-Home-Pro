/*
 * Host test of the hardware inventory core (include/hermos_hw/inventory.h).
 *
 *   g++ -std=c++17 -Wall -Wextra -I repos/hermos/include \
 *       repos/hermos/tools/hardware_test/hardware_test.cc -o hardware_test && ./hardware_test
 *
 * The device records are the values the platform driver and usb_host report
 * for a QEMU q35 machine and for typical laptop parts (class codes and USB
 * classes from the PCI and USB specifications).
 */
#include <stdio.h>
#include <string.h>
#include <hermos_hw/inventory.h>

using namespace Hermos::Hw;

static int fails = 0;

static void expect(char const *what, char const *got, char const *want)
{
	bool const ok = strcmp(got, want) == 0;
	if (!ok) ++fails;
	printf("%s %-46s %s%s%s\n", ok ? "PASS" : "FAIL", what, got, ok ? "" : "  (want ", ok ? "" : want);
	if (!ok) printf(")\n");
}

static void pci(char const *what, char const *vendor, char const *cls, bool used,
                char const *want_cat, char const *want_state, char const *want_name)
{
	Kind const k = pci_kind(parse_hex(cls));
	char name[64]; display_name(name, sizeof(name), (unsigned)parse_hex(vendor), k, nullptr);
	char buf[128];
	snprintf(buf, sizeof(buf), "%s/%s/%s", category_label(k.category), state_label(state_of(k, used)), name);
	char want[128]; snprintf(want, sizeof(want), "%s/%s/%s", want_cat, want_state, want_name);
	expect(what, buf, want);
}

static void usb(char const *what, char const *vendor, char const *dev_cls,
                Usb_iface const *ifs, unsigned n, bool acquired, char const *product,
                char const *want_cat, char const *want_state, char const *want_name)
{
	Kind const k = usb_kind((unsigned)parse_hex(dev_cls), ifs, n);
	char name[64]; display_name(name, sizeof(name), (unsigned)parse_hex(vendor), k, product);
	char buf[128];
	snprintf(buf, sizeof(buf), "%s/%s/%s", category_label(k.category), state_label(state_of(k, acquired)), name);
	char want[128]; snprintf(want, sizeof(want), "%s/%s/%s", want_cat, want_state, want_name);
	expect(what, buf, want);
}

int main()
{
	/* parse_hex */
	expect("parse_hex 0x8086", parse_hex("0x8086") == 0x8086 ? "ok" : "bad", "ok");
	expect("parse_hex 0c0330", parse_hex("0c0330") == 0x0c0330 ? "ok" : "bad", "ok");
	expect("parse_hex garbage", parse_hex("0xzz") == ~0ul ? "ok" : "bad", "ok");
	expect("parse_hex too long", parse_hex("0x123456789") == ~0ul ? "ok" : "bad", "ok");
	expect("parse_hex empty", parse_hex("0x") == ~0ul ? "ok" : "bad", "ok");

	/* QEMU q35 */
	pci("q35 host bridge (ignored)",  "0x8086", "0x060000", false, "ignored", "no_driver", "Intel bridge");
	pci("QEMU std VGA, held",         "0x1234", "0x030000", true,  "display", "working",   "QEMU graphics");
	pci("ICH9 AHCI, held",            "0x8086", "0x010601", true,  "storage", "working",   "Intel SATA controller");
	pci("e1000e, held",               "0x8086", "0x020000", true,  "network", "working",   "Intel Ethernet");
	pci("qemu-xhci, held",            "0x1b36", "0x0c0330", true,  "usb",     "working",   "QEMU USB 3 controller");
	pci("NVMe not held",              "0x144d", "0x010802", false, "storage", "found",     "Samsung NVMe SSD");

	/* laptop parts */
	pci("Intel Wi-Fi (no driver in build)", "0x8086", "0x028000", false, "wifi",  "no_driver", "Intel Wi-Fi");
	pci("Intel HDA audio",            "0x8086", "0x040300", false, "audio",   "no_driver", "Intel audio");
	pci("Realtek Ethernet not held",  "0x10ec", "0x020000", false, "network", "found",     "Realtek Ethernet");
	pci("unknown vendor GPU",         "0xabcd", "0x030000", false, "display", "found",     "graphics (vendor 0xabcd)");

	/* USB */
	Usb_iface const bt[]  = { { 0xe0, 0x01, 0x01 }, { 0xe0, 0x01, 0x01 } };
	Usb_iface const hid[] = { { 0x03, 0x00, 0x00 } };
	Usb_iface const ms[]  = { { 0x08, 0x06, 0x50 } };
	Usb_iface const cam[] = { { 0x0e, 0x01, 0x00 }, { 0x0e, 0x02, 0x00 } };
	Usb_iface const hub[] = { { 0x09, 0x00, 0x00 } };
	usb("Intel Bluetooth (class in iface)", "0x8087", "0xe0", bt, 2, false, nullptr,
	    "bluetooth", "no_driver", "Intel Bluetooth");
	usb("Bluetooth, device class only", "0x0bda", "0xe0", nullptr, 0, false, nullptr,
	    "bluetooth", "no_driver", "Realtek Bluetooth");
	usb("QEMU tablet, acquired",      "0x0627", "0x00", hid, 1, true, "QEMU USB Tablet",
	    "input", "working", "QEMU USB Tablet");
	usb("USB stick, not acquired",    "0x0781", "0x00", ms, 1, false, "Cruzer Blade",
	    "storage", "no_driver", "Cruzer Blade");
	usb("webcam",                     "0x04f2", "0xef", cam, 2, false, nullptr,
	    "camera", "no_driver", "camera (vendor 0x04f2)");
	usb("root hub (ignored)",         "0x1d6b", "0x09", hub, 1, false, nullptr,
	    "ignored", "no_driver", "Linux Foundation USB hub");

	/* name never overflows */
	char tiny[8]; Kind const k = pci_kind(0x028000);
	display_name(tiny, sizeof(tiny), 0x8086, k, nullptr);
	expect("display_name truncates", tiny, "Intel W");

	printf("%s: %d failure(s)\n", fails ? "FAILED" : "ALL PASSED", fails);
	return fails ? 1 : 0;
}
