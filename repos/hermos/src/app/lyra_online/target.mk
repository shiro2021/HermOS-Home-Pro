TARGET = lyra_online
LIBS   = base libc stdcxx curl-minimal
SRC_CC = main.cc
INC_DIR += $(PRG_DIR) $(PRG_DIR)/../desktop_builder/vendor/stb

# libc's <sys/types.h> triggers -Wconversion (see mykee_router)
CC_CXX_WARN_STRICT =
