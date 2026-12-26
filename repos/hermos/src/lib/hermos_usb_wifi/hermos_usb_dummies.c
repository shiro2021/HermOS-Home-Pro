/*
 * \brief  Kernel functions that Linux' USB core refers to and a USB client does not need
 * \author HermOS
 * \date   2026-12-26
 *
 * Modelled after Genode's usb_net driver (repos/dde_linux/src/driver/usb_net/dummies.c): the USB host
 * driver, a separate component, owns the bus, the bandwidth, and the ports.
 */

/*
 * This file is distributed under the terms of the GNU General Public License version 2 or later.
 */

#include <lx_emul.h>
#include <linux/usb.h>
#include <linux/usb/hcd.h>
#include <linux/usb/phy.h>
#include <linux/moduleparam.h>
#include <../drivers/usb/core/usb.h>
#include <../drivers/usb/core/phy.h>

const struct class usbmisc_class = { .name = "usbmisc" };

const struct attribute_group *usb_device_groups[]    = { NULL };
const struct attribute_group *usb_interface_groups[] = { NULL };

struct usb_driver usbfs_driver = { .name = "usbfs" };

/* bus, bandwidth, and endpoints: the USB host driver's job */
void __init usb_init_pool_max(void) { }
void usb_hcd_synchronize_unlinks(struct usb_device *udev) { }
struct usb_hcd *usb_get_hcd(struct usb_hcd *hcd) { return hcd; }
void usb_put_hcd(struct usb_hcd *hcd) { }
void usb_hcd_disable_endpoint(struct usb_device *udev, struct usb_host_endpoint *ep) { }
void usb_hcd_reset_endpoint(struct usb_device *udev, struct usb_host_endpoint *ep) { }
void usb_hcd_flush_endpoint(struct usb_device *udev, struct usb_host_endpoint *ep) { }
int  usb_hcd_find_raw_port_number(struct usb_hcd *hcd, int port1) { return port1; }
int  usb_free_streams(struct usb_interface *i, struct usb_host_endpoint **eps, unsigned n, gfp_t f) { return 0; }
int  usb_hcd_alloc_bandwidth(struct usb_device *udev, struct usb_host_config *new_config,
                             struct usb_host_interface *cur_alt, struct usb_host_interface *new_alt) { return 0; }
int  hcd_bus_suspend(struct usb_device *rhdev, pm_message_t msg) { return 0; }
int  hcd_bus_resume (struct usb_device *rhdev, pm_message_t msg) { return 0; }

/* hub ports */
int  usb_hub_create_port_device(struct usb_hub *hub, int port1) { return 0; }
void usb_hub_remove_port_device(struct usb_hub *hub, int port1) { }
int  usb_phy_roothub_notify_connect   (struct usb_phy_roothub *r, int port) { return 0; }
int  usb_phy_roothub_notify_disconnect(struct usb_phy_roothub *r, int port) { return 0; }
#ifdef CONFIG_ACPI
int  usb_acpi_register(void) { return 0; }
void usb_acpi_unregister(void) { }
#endif

/* sysfs and device files */
int  __init usb_major_init(void) { return 0; }
void usb_major_cleanup(void) { }
int  __init usb_devio_init(void) { return 0; }
void usb_devio_cleanup(void) { }
int  usb_create_sysfs_dev_files(struct usb_device *udev) { return 0; }
void usb_remove_sysfs_dev_files(struct usb_device *udev) { }
void usb_create_sysfs_intf_files(struct usb_interface *intf) { }
void usb_remove_sysfs_intf_files(struct usb_interface *intf) { }
int  usb_update_wireless_status_attr(struct usb_interface *intf) { return 0; }
int  usb_create_ep_devs(struct device *parent, struct usb_host_endpoint *ep, struct usb_device *udev) { return 0; }
void usb_remove_ep_devs(struct usb_host_endpoint *ep) { }
void usb_notify_add_device(struct usb_device *udev) { }
void usb_notify_remove_device(struct usb_device *udev) { }
void usbfs_notify_suspend(struct usb_device *udev) { }
void usbfs_notify_resume(struct usb_device *udev) { }

int param_set_copystring(const char *val, const struct kernel_param *kp) { return 0; }

/* let every message through: they end up on HermOS' Network page */
int __printk_ratelimit(const char *func) { return 1; }

#include <linux/kernfs.h>
void kernfs_notify(struct kernfs_node *kn) { }

struct ieee80211_hw; struct cfg80211_wowlan;
int __ieee80211_suspend(struct ieee80211_hw *hw, struct cfg80211_wowlan *wowlan);
int __ieee80211_suspend(struct ieee80211_hw *hw, struct cfg80211_wowlan *wowlan) { return 0; }

/* no platform session: neither PCI, nor ACPI, nor DMA */
#include <linux/pci.h>
#include <linux/dma-mapping.h>
#include <linux/clk-provider.h>
#include <linux/property.h>
#include <lx_emul/acpi.h>

struct kobject *firmware_kobj;

const struct attribute_group *pci_bus_groups[] = { NULL };
const struct attribute_group *pci_dev_groups[] = { NULL };

void pci_assign_irq(struct pci_dev *dev) { lx_emul_trace_and_stop(__func__); }
struct device *pci_get_host_bridge_device(struct pci_dev *dev) { lx_emul_trace_and_stop(__func__); }
void pci_put_host_bridge_device(struct device *dev) { lx_emul_trace_and_stop(__func__); }

const char *__clk_get_name(const struct clk *clk) { return "none"; }

dma_addr_t dma_map_page_attrs(struct device *dev, struct page *page, size_t offset, size_t size,
                              enum dma_data_direction dir, unsigned long attrs) { lx_emul_trace_and_stop(__func__); }
void dma_unmap_page_attrs(struct device *dev, dma_addr_t addr, size_t size,
                          enum dma_data_direction dir, unsigned long attrs) { lx_emul_trace_and_stop(__func__); }
#ifdef CONFIG_DMA_NEED_SYNC
void __dma_sync_single_for_device(struct device *dev, dma_addr_t addr, size_t size,
                                  enum dma_data_direction dir) { lx_emul_trace_and_stop(__func__); }
#endif

int device_create_managed_software_node(struct device *dev, const struct property_entry *properties,
                                        const struct software_node *parent) { return -ENODEV; }

void lx_emul_acpi_init(void) { }
void lx_emul_acpi_for_each_device(lx_emul_acpi_device_callback cb, void *context) { }
void lx_emul_acpi_set_device(void *handle, void *device) { }
