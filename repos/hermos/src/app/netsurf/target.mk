# NetSurf 3.11 (framebuffer frontend) as a native Genode component.
# The NetSurf sources are produced by tools/netsurf/harvest.sh (pinned commits, native generation
# step) into $(GENODE_DIR)/contrib/hermos-netsurf; lib/mk/netsurf_*.mk are generated from the
# native build's compile commands by tools/netsurf/gen_mk.py.
TARGET   = netsurf
SRC_C    = genode_surface.c
SRC_CC   = gui_glue.cc
NS_DIR  ?= $(GENODE_DIR)/contrib/hermos-netsurf
INC_DIR += $(NS_DIR)/libnsfb/include $(NS_DIR)/libnsfb/src
LIBS    += netsurf_netsurf netsurf_libnsfb netsurf_libsvgtiny netsurf_libnsgif netsurf_libnsbmp \
           netsurf_libutf8proc netsurf_libnspsl netsurf_libnslog netsurf_libnsutils netsurf_libcss \
           netsurf_libdom netsurf_libhubbub netsurf_libparserutils netsurf_libwapcaplet \
           libc libm libiconv curl libssl libcrypto zlib libpng jpeg freetype expat
