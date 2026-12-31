TARGET = test-speaker
SRC_CC = main.cc
LIBS   = base
INC_DIR += $(REP_DIR)/include
INC_DIR += $(call select_from_repositories,src/driver/audio)
