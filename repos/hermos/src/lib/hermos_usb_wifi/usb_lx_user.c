/*
 * \brief  Post kernel activity: Genode's Wi-Fi tasks and the USB client
 * \author HermOS
 * \date   2026-12-26
 */

/*
 * This file is distributed under the terms of the GNU General Public License version 2 or later.
 */

#include <linux/usb.h>
#include <lx_user/io.h>
#include <lx_emul/usb_client.h>

#include "lx_user.h"


extern void hermos_usb_root_hub_init(void);

void lx_user_init(void)
{
	hermos_usb_root_hub_init();
	lx_emul_usb_client_init();
	uplink_init();
	rfkill_init();
	socketcall_init();
}


void lx_user_handle_io(void) { }


void lx_emul_usb_client_device_unregister_callback(struct usb_device *udev)
{
	printk("Wi-Fi stick removed\n");
}
