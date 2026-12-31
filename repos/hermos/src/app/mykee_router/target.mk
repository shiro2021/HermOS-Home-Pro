TARGET = mykee_router
LIBS   = base libc stdcxx curl-minimal
SRC_CC = main.cc

# vendored single-header nlohmann/json (json.hpp)
INC_DIR += $(PRG_DIR)/vendor $(REP_DIR)/include

# libc's <sys/types.h> (pulled in by <unistd.h>/<string>) triggers
# -Wconversion on the __major/__minor helpers; disable strict warnings like gcov.
CC_CXX_WARN_STRICT =

# test images only: the CI puts this file there when .github/hermes-test exists
ifneq ($(wildcard $(PRG_DIR)/TEST_IMAGE),)
CC_OPT += -DHERMOS_HERMES_TEST
endif
