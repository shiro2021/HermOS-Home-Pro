QUICKJS_DIR := $(REP_DIR)/src/lib/quickjs/contrib

SRC_C    = quickjs.c cutils.c dtoa.c libregexp.c libunicode.c

# Intl (dates, numbers, plurals for web apps) and the Temporal calendars it needs
QUICKJS_INTL     = intl locale locale-data numberformat collator datetimeformat pluralrules \
                   listformat relativetimeformat displaynames segmenter durationformat
QUICKJS_TEMPORAL = temporal instant duration plaintime now plaindate plaindatetime plainyearmonth \
                   plainmonthday zoneddatetime calendar timezone tzdata_generated
SRC_C   += $(addprefix intl/,$(addsuffix .c,$(QUICKJS_INTL))) \
           $(addprefix temporal/,$(addsuffix .c,$(QUICKJS_TEMPORAL)))
INC_DIR += $(QUICKJS_DIR)
CC_DEF  += -DHERMOS_GENODE -D_GNU_SOURCE -DCONFIG_VERSION=\"2026-06-04\" -DCONFIG_TEMPORAL_INTL
CC_OPT  += -Wno-unused -Wno-sign-compare -Wno-implicit-fallthrough -Wno-cast-function-type \
           -Wno-maybe-uninitialized -Wno-array-bounds -Wno-format-truncation -fwrapv
CC_WARN  =
LIBS    += libc libm

vpath %.c $(QUICKJS_DIR)
