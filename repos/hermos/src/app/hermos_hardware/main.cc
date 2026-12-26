/*
 * HermOS hardware & network cell, step 1: the inventory (doc/HARDWARE.md, D-025).
 *
 * Reads the device reports Genode already produces and publishes one
 * "hardware" report. It has no hardware access, no network and no storage:
 * its only sessions are two ROMs, one Report and the log.
 *
 *   ROM "pci_devices"  <- the platform driver's "devices" report (+ report | devices: yes)
 *   ROM "usb_devices"  <- usb_host's "devices" report            (+ report | devices: yes)
 *   Report "hardware"  -> one <device> per recognised device:
 *       bus, id, category, name, state (working | found | no_driver), driver
 *
 * Classification and naming live in include/hermos_hw/inventory.h (host-tested
 * in tools/hardware_test). Starting driver cells from this inventory is a
 * later step.
 */

#include <base/attached_rom_dataspace.h>
#include <base/component.h>
#include <base/log.h>
#include <os/reporter.h>
#include <util/string.h>

#include <hermos_hw/usb_ids.h>
#include <hermos_hw/inventory.h>

namespace Hermos_hardware {
	using namespace Genode;
	using namespace Hermos::Hw;
	struct Main;
}


struct Hermos_hardware::Main
{
	Env &_env;

	Attached_rom_dataspace _pci_rom { _env, "pci_devices" };
	Attached_rom_dataspace _usb_rom { _env, "usb_devices" };

	Expanding_reporter _reporter { _env, "hardware", "hardware" };

	Signal_handler<Main> _handler { _env.ep(), *this, &Main::_update };

	using Value = String<64>;

	struct Counts { unsigned working = 0, found = 0, no_driver = 0; };

	static void _count(Counts &c, State s)
	{
		if (s == State::WORKING)     c.working++;
		if (s == State::NOT_STARTED) c.found++;
		if (s == State::NO_DRIVER)   c.no_driver++;
	}

	static void _entry(Generator &g, char const *bus, Value const &id,
	                   Kind const &k, State s, char const *name, Value const &source)
	{
		g.node("device", [&] {
			g.attribute("bus",      bus);
			g.attribute("id",       id.string());
			g.attribute("category", category_label(k.category));
			g.attribute("name",     name);
			g.attribute("state",    state_label(s));
			g.attribute("driver",   k.driver ? k.driver : "none");
			g.attribute("source",   source.string());
		});
	}

	void _gen_pci(Generator &g, Counts &counts)
	{
		_pci_rom.node().for_each_sub_node("device", [&] (Node const &dev) {

			bool  const used   = dev.attribute_value("used", false);
			Value const source = dev.attribute_value("name", Value());

			dev.with_sub_node("pci-config", [&] (Node const &cfg) {

				Value const vendor = cfg.attribute_value("vendor_id", Value());
				Value const device = cfg.attribute_value("device_id", Value());
				Value const cls    = cfg.attribute_value("class",     Value());

				Kind const k = pci_kind(parse_hex(cls.string()));
				if (k.category == Category::IGNORED) return;

				State const s = state_of(k, used);
				_count(counts, s);

				char name[64];
				display_name(name, sizeof(name), (unsigned)parse_hex(vendor.string()), k, nullptr);
				_entry(g, "pci", Value(vendor, ":", device), k, s, name, source);
			}, [&] { });
		});
	}

	void _gen_usb(Generator &g, Counts &counts)
	{
		_usb_rom.node().for_each_sub_node("device", [&] (Node const &dev) {

			enum { MAX_IFACES = 16 };
			Usb_iface ifaces[MAX_IFACES] { };
			unsigned  n = 0;

			dev.for_each_sub_node("config", [&] (Node const &config) {
				config.for_each_sub_node("interface", [&] (Node const &iface) {
					if (n >= MAX_IFACES) return;
					ifaces[n++] = {
						(unsigned)parse_hex(iface.attribute_value("class",    Value()).string()),
						(unsigned)parse_hex(iface.attribute_value("subclass", Value()).string()),
						(unsigned)parse_hex(iface.attribute_value("protocol", Value()).string()) };
				});
			});

			Value const vendor  = dev.attribute_value("vendor_id",  Value());
			Value const product = dev.attribute_value("product_id", Value());
			Value const label   = dev.attribute_value("name",       Value());
			Value const pname   = dev.attribute_value("product",    Value());
			bool  const held    = dev.attribute_value("acquired",   false);

			bool const stick = is_wifi_stick((unsigned)parse_hex(vendor.string()), (unsigned)parse_hex(product.string()));
			Kind const k = stick ? Kind { Category::WIFI, "USB Wi-Fi stick", "usb_wifi" }
			                     : usb_kind((unsigned)parse_hex(dev.attribute_value("class", Value()).string()),
			                                ifaces, n);
			if (k.category == Category::IGNORED) return;

			State const s = state_of(k, held);
			_count(counts, s);

			char name[64];
			display_name(name, sizeof(name), (unsigned)parse_hex(vendor.string()), k,
			             stick ? nullptr : pname.string());
			_entry(g, "usb", Value(vendor, ":", product), k, s, name, label);
		});
	}

	void _update()
	{
		_pci_rom.update();
		_usb_rom.update();

		Counts counts { };
		_reporter.generate([&] (Generator &g) {
			_gen_pci(g, counts);
			_gen_usb(g, counts);
			g.attribute("working",   counts.working);
			g.attribute("found",     counts.found);
			g.attribute("no_driver", counts.no_driver);
		});

		log("hardware: ", counts.working, " working, ", counts.found, " found, ",
		    counts.no_driver, " without a HermOS driver");
	}

	Main(Env &env) : _env(env)
	{
		_pci_rom.sigh(_handler);
		_usb_rom.sigh(_handler);
		_update();
	}
};


void Component::construct(Genode::Env &env) { static Hermos_hardware::Main main(env); }
