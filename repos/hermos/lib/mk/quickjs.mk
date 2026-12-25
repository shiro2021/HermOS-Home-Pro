QUICKJS_DIR := $(REP_DIR)/src/lib/quickjs/contrib

SRC_C    = quickjs.c cutils.c dtoa.c libregexp.c libunicode.c
INC_DIR += $(QUICKJS_DIR)
CC_DEF  += -DHERMOS_GENODE -D_GNU_SOURCE -DCONFIG_VERSION=\"2026-06-04\"
CC_OPT  += -Wno-unused -Wno-sign-compare -Wno-implicit-fallthrough -Wno-cast-function-type \
           -Wno-maybe-uninitialized -Wno-array-bounds -Wno-format-truncation -fwrapv
CC_WARN  =
LIBS    += libc libm

vpath %.c $(QUICKJS_DIR)
