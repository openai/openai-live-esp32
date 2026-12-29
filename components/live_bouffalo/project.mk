SDK_DEMO_PATH := $(abspath .)
BL_SDK_BASE ?=
ifeq ($(wildcard $(BL_SDK_BASE)/project.build),)
$(error Set BL_SDK_BASE to a Bouffalo SDK checkout)
endif
BOARD ?= bl618dg_sirius
ifeq ($(BOARD),bl616cl_ave_v10)
CHIP ?= bl616cl
else
CHIP ?= bl618dg
endif
BUILD_DIR ?= build-$(BOARD)

export BL_SDK_BASE
export LIVE_BOUFFALO_API_KEY_FILE LIVE_BOUFFALO_CA_FILE
export LIVE_BOUFFALO_SIGNAL_HOST LIVE_BOUFFALO_SIGNAL_PORT
include $(BL_SDK_BASE)/project.build
