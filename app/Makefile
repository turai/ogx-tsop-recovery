# The program on the TV: out/app/xbox/default.xbe. DEMO=1..14: simulated, one screen each, for xemu (main.cpp): out/app_demoN
XODK_TITLE := TSOP rescue
XODK_TITLE_ID := TR-002
XODK_SOURCES := main.cpp
XODK_BUILD_DIR := $(if $(DEMO),../out/app_demo$(DEMO),../out/app)
RESCUE_VERSION ?= dev
XODK_CXXFLAGS_EXTRA := $(if $(DEMO),-DDEMO=$(DEMO)) -DRESCUE_VERSION=$(RESCUE_VERSION)
include ../oxos/tools/xodk_version.mk
include ../oxos/third_party/$(XODK_PACKAGE)/xodk/xodk.mk
