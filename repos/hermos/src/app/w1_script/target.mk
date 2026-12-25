TARGET   = w1_script
SRC_CC   = main.cc
SRC_BIN  = dom.js
LIBS     = base libc libm stdcxx quickjs
INC_DIR += $(PRG_DIR) $(REP_DIR)/src/lib/quickjs/contrib

# libc's headers trigger -Wconversion (see page_fetch)
CC_CXX_WARN_STRICT =
