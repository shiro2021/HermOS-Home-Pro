TARGET   = hermos_app
SRC_CC   = main.cc
INC_DIR += $(PRG_DIR) $(REP_DIR)/include $(REP_DIR)/src/app/desktop_builder $(REP_DIR)/src/app/desktop_builder/vendor/stb
LIBS     = base vfs libm sandbox
CC_CXX_WARN_STRICT =
