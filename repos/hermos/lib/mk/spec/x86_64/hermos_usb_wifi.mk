#
# Wi-Fi sticks (Realtek rtl8xxxu family) as a replacement of 'wifi.lib.so' for Genode's wifi driver
#
# Linux' cfg80211, mac80211, and rtl8xxxu on Genode's USB client session. Built-in (PCI) chips stay with
# pc_wifi, so a problem with a stick cannot take the built-in Wi-Fi down.
#
REQUIRES := x86_64

include $(call select_from_repositories,lib/mk/wifi.inc)

TARGET_LIB_DIR := $(REP_DIR)/src/lib/hermos_usb_wifi
PC_WIFI_DIR    := $(call select_from_repositories,src/lib/pc_wifi)
DDE_LIB_DIR    := $(dir $(call select_from_repositories,src/lib/lx_emul))

#
# Linux configuration of Genode's PC drivers, but no platform session: like usb_net and usb_hid, the driver
# has no access to any hardware besides its USB device (hence 'virt' variants of lx_kit and lx_emul)
#
LIBS    += pc_linux_generated

LX_SRC_DIR := $(call select_from_ports,linux)/src/linux
ifeq ($(wildcard $(LX_SRC_DIR)),)
LX_SRC_DIR := $(call select_from_repositories,src/linux)
endif
LX_GEN_DIR         := $(LIB_CACHE_DIR)/pc_linux_generated
LINUX_VERSION_CODE := 61819

INC_DIR += $(TARGET_LIB_DIR) $(PC_WIFI_DIR)
INC_DIR += $(call select_from_repositories,src/include/virt_linux)

include $(call select_from_repositories,lib/import/import-lx_emul_common.inc)

CC_DEF   += -DARCH_DMA_MINALIGN=16 -DARCH_SLAB_MINALIGN=16
CC_C_OPT += -mno-sse -mno-mmx -mno-sse2 -mno-3dnow -mno-avx

SRC_CC  += lx_emul/virt/irq.cc lx_kit/memory_non_dma.cc
SRC_C   += lx_emul/shadow/drivers/char/random.c
SRC_C   += lx_emul/shadow/fs/libfs.c
SRC_C   += lx_emul/shadow/fs/sysfs/dir.c lx_emul/shadow/fs/sysfs/file.c
SRC_C   += lx_emul/shadow/fs/sysfs/group.c lx_emul/shadow/fs/sysfs/symlink.c
SRC_C   += lx_emul/shadow/kernel/irq/spurious.c
SRC_C   += lx_emul/shadow/lib/devres.c lx_emul/shadow/lib/smp_processor_id.c
SRC_C   += lx_emul/shadow/mm/page_alloc.c lx_emul/shadow/mm/vmalloc.c
SRC_C   += lx_emul/shadow/drivers/acpi/bus.c lx_emul/shadow/drivers/acpi/device_sysfs.c
SRC_C   += lx_emul/shadow/drivers/acpi/glue.c lx_emul/shadow/drivers/acpi/property.c
SRC_C   += lx_emul/shadow/drivers/acpi/scan.c lx_emul/shadow/drivers/acpi/utils.c

INC_DIR += $(dir $(call select_from_repositories,src/include/lx_emul/initcall_order.h))..

# USB variants of Genode's start-up files
SRC_CC  := $(filter-out wlan.cc,$(SRC_CC))    usb_wlan.cc
SRC_C   := $(filter-out lx_user.c,$(SRC_C))   usb_lx_user.c

SRC_CC  += dtb_helper_no_dtb.cc
SRC_CC  += lx_emul/random.cc

SRC_C   += $(notdir $(wildcard $(PC_WIFI_DIR)/generated_dummies.c))
SRC_C   += hermos_usb_dummies.c
SRC_C   += lx_emul/common_dummies.c
SRC_C   += lx_emul/shadow/lib/kobject_uevent.c

# USB client
SRC_C   += lx_emul/virt/shadow/drivers/usb/core/buffer.c
SRC_C   += usb_wifi_hcd.c
SRC_C   += usb_wifi_client.c
INC_DIR += $(DDE_LIB_DIR)
SRC_CC  += genode_c_api/usb_client.cc
vpath genode_c_api/usb_client.cc $(dir $(call select_from_repositories,src/lib/genode_c_api))

CC_C_OPT += -I$(LX_SRC_DIR)/lib/crypto/x86
CC_C_OPT += -I$(LX_SRC_DIR)/drivers/net/wireless/realtek/rtl8xxxu
# Genode's dummies.c for pc_wifi covers the Intel driver too
CC_C_OPT += -I$(LX_SRC_DIR)/drivers/net/wireless/intel/iwlwifi
CC_C_OPT += -I$(LX_SRC_DIR)/include/linux

CC_OPT_usb_wifi_client         += -I$(LX_SRC_DIR)/drivers/usb/core -DKBUILD_MODNAME='"usb_client"'
CC_OPT_usb_wifi_hcd            += -DKBUILD_MODNAME='"usb_hcd"'
CC_OPT_hermos_usb_dummies      += -DKBUILD_MODNAME='"hermos_usb_dummies"'

KBUILD_MODNAME_drivers/net/wireless/realtek/rtl8xxxu/core := rtl8xxxu

vpath %.c  $(TARGET_LIB_DIR)
vpath %.cc $(TARGET_LIB_DIR)
vpath %.c  $(PC_WIFI_DIR)
vpath %.c  $(dir $(PC_WIFI_DIR))pc
vpath %.cc $(dir $(PC_WIFI_DIR))pc
vpath %.c  $(DDE_LIB_DIR)
