/*
 * \brief  Genode's URB handling, reporting the length of OUT transfers
 * \author HermOS
 * \date   2026-12-26
 */

/*
 * This file is distributed under the terms of the GNU General Public License version 2 or later.
 */

#define usb_hcd_submit_urb genode_usb_hcd_submit_urb
#include <lx_emul/virt/shadow/drivers/usb/core/hcd.c>
#undef usb_hcd_submit_urb

int usb_hcd_submit_urb(struct urb *urb, gfp_t mem_flags);

/*
 * Genode's USB client sets 'actual_length' for IN transfers only. usb_control_msg() returns this length, and
 * rtl8xxxu compares it when it writes the firmware. Errors reach the driver by the status.
 */
int usb_hcd_submit_urb(struct urb *urb, gfp_t mem_flags)
{
	if (usb_pipeout(urb->pipe))
		urb->actual_length = urb->transfer_buffer_length;
	return genode_usb_hcd_submit_urb(urb, mem_flags);
}
