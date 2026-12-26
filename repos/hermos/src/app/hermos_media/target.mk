TARGET   = hermos_media
SRC_CC   = main.cc
LIBS     = base libc libm ffmpeg_hermos
FFMPEG_DIR := $(call select_from_ports,ffmpeg_hermos)/src/lib/ffmpeg
INC_DIR += $(PRG_DIR) $(REP_DIR)/include $(REP_DIR)/src/lib/ffmpeg_hermos $(FFMPEG_DIR)
CC_OPT  += -D__STDC_CONSTANT_MACROS -Wno-volatile

# libc's headers trigger -Wconversion (see page_fetch)
CC_CXX_WARN_STRICT =
