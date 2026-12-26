TARGET = update_fetch
LIBS   = base libc stdcxx curl-minimal
SRC_CC = main.cc

# libc's <sys/types.h> triggers -Wconversion (see mykee_router)
CC_CXX_WARN_STRICT =
