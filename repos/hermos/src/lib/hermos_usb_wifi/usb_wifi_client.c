/*
 * \brief  Genode's USB client, with a root hub for the power management of the PC kernel configuration
 * \author HermOS
 * \date   2026-12-26
 */

/*
 * This file is distributed under the terms of the GNU General Public License version 2 or later.
 */

#include <lx_emul/virt/usb_client.c>

/*
 * With CONFIG_PM, usb_enable_ltm() and usb_disable_ltm() look at the root hub. Genode's virtual host
 * controller has none, because its own USB drivers are built without power management.
 */
void hermos_usb_root_hub_init(void)
{
	static struct usb_device root_hub;
	root_hub.speed = USB_SPEED_HIGH;
	root_hub.state = USB_STATE_CONFIGURED;
	root_hub.bus   = &dummy_hc_device()->self;
	device_initialize(&root_hub.dev);
	dummy_hc_device()->self.root_hub = &root_hub;
}
