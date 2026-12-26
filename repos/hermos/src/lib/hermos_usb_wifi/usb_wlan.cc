/*
 * \brief  Genode's Wi-Fi start-up code plus a USB client session for Wi-Fi sticks
 * \author HermOS
 * \date   2026-12-26
 */

/*
 * This file is distributed under the terms of the GNU General Public License version 2 or later.
 */

/* the USB client must exist before the Linux kernel code starts */
#define lx_emul_start_kernel hermos_start_kernel
#include <wlan.cc>
#undef lx_emul_start_kernel

#include <genode_c_api/usb_client.h>
#include <lx_emul/usb_client.h>

extern "C" void lx_emul_start_kernel(void *dtb);


namespace {

	struct Usb_wifi
	{
		Env &_env;

		Signal_handler<Usb_wifi> _io_handler  { _env.ep(), *this, &Usb_wifi::_handle_io  };
		Signal_handler<Usb_wifi> _rom_handler { _env.ep(), *this, &Usb_wifi::_handle_rom };

		void _handle_io()
		{
			lx_emul_usb_client_ticker();
			Lx_kit::env().scheduler.execute();
			genode_uplink_notify_peers();
		}

		void _handle_rom()
		{
			lx_emul_usb_client_rom_update();
			Lx_kit::env().scheduler.execute();
		}

		Usb_wifi(Env &env) : _env(env)
		{
			Genode_c_api::initialize_usb_client(env, Lx_kit::env().heap, _io_handler, _rom_handler);
		}
	};
}


extern "C" void hermos_start_kernel(void *dtb)
{
	static Usb_wifi usb_wifi { Lx_kit::env().env };
	lx_emul_start_kernel(dtb);
}


/* a stick has one configuration */
extern "C" unsigned lx_emul_handle_config(char const *, unsigned long, unsigned long) { return 0; }
