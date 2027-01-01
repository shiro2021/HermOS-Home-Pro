TARGET = update_writer
LIBS   = base libc
SRC_CC = main.cc

# the start menu that new installations get, too
SRC_BIN = esp-grub.cfg
vpath esp-grub.cfg $(REP_DIR)/tools/disk

# grub_env.h, shared with the installer and the desktop
INC_DIR += $(REP_DIR)/src/app/desktop_builder

# libc's <sys/types.h> triggers -Wconversion (see mykee_router)
CC_CXX_WARN_STRICT =
