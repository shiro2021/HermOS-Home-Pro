TARGET = hermes
LIBS   = base libc stdcxx
SRC_CC = main.cc

# nlohmann/json, the copy of hermes_agent_cpp
INC_DIR += $(REP_DIR)/include $(REP_DIR)/src/app/hermes_agent_cpp/vendor

CC_CXX_WARN_STRICT =
