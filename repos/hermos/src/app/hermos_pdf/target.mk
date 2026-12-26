TARGET   = hermos_pdf
SRC_CC   = main.cc
LIBS     = base libc libm mupdf_hermos
MUPDF_DIR := $(call select_from_ports,mupdf_hermos)/src/lib/mupdf
INC_DIR += $(PRG_DIR) $(REP_DIR)/include $(MUPDF_DIR)/include

# libc's headers trigger -Wconversion (see page_fetch)
CC_CXX_WARN_STRICT =
