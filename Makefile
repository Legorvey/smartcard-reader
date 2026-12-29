# Smart Card Reader Monitor (v0.8)

# Optional cross-compilation configuration (required only for arm / check-arm / sha256 targets).
SDK ?=
EXT_CXX ?= $(if $(SDK),$(SDK)/opt/ext-toolchain/bin/arm-none-linux-gnueabihf-g++,)
EXT_READELF ?= $(if $(SDK),$(SDK)/opt/ext-toolchain/bin/arm-none-linux-gnueabihf-readelf,)
SYSROOT ?= $(if $(SDK),$(SDK)/arm-buildroot-linux-gnueabihf/sysroot,)

CXX ?= g++
BASE_CXXFLAGS := -std=c++17 -Wall -Wextra -Wpedantic -fdebug-prefix-map="$(CURDIR)"=.
CXXFLAGS ?= -O2

NATIVE_DIR := build-native
ARM_DIR := build-arm

APP_NAME := smartcard-reader
NATIVE_BIN := $(NATIVE_DIR)/$(APP_NAME)-native
ARM_BIN := $(ARM_DIR)/$(APP_NAME)-arm
ARM_SHA := $(ARM_BIN).sha256

TEST_FILTER_BIN := $(NATIVE_DIR)/test_card_filter
TEST_MONITOR_BIN := $(NATIVE_DIR)/test_monitor_recovery

APP_SRCS := \
	src/atr_profile.cpp \
	src/card_filter.cpp \
	src/pcsc_backend.cpp \
	src/reader_monitor.cpp \
	src/main.cpp

NATIVE_PCSC_CFLAGS := $(shell pkg-config --cflags libpcsclite 2>/dev/null || echo "-I/usr/include/PCSC")
NATIVE_PCSC_LIBS := $(shell pkg-config --libs libpcsclite 2>/dev/null || echo "-lpcsclite")

.PHONY: all all-arm info native arm test check-arm sha256 clean

# Default builds and tests natively with no cross-toolchain required.
all: native test

all-arm: native test arm check-arm sha256

info:
	@echo "=== Build Environment ==="
	@echo "Native CXX  : $(shell $(CXX) --version 2>/dev/null | head -n 1 || echo missing)"
	@echo "PC/SC (host): $(shell pkg-config --modversion libpcsclite 2>/dev/null || echo unknown)"
	@echo "ARM SDK     : $(if $(SDK),$(SDK),not set)"
	@echo "ARM CXX     : $(if $(EXT_CXX),$(shell $(EXT_CXX) --version 2>/dev/null | head -n 1 || echo missing),not set)"
	@echo "ARM Sysroot : $(if $(SYSROOT),$(SYSROOT),not set)"
	@echo "QEMU ARM    : $(shell command -v qemu-arm 2>/dev/null || echo missing)"

$(NATIVE_DIR) $(ARM_DIR):
	mkdir -p $@

native: $(NATIVE_BIN)

$(NATIVE_BIN): $(APP_SRCS) src/atr_profile.hpp src/card_filter.hpp src/pcsc_interface.hpp src/reader_monitor.hpp | $(NATIVE_DIR)
	$(CXX) $(BASE_CXXFLAGS) $(CXXFLAGS) $(NATIVE_PCSC_CFLAGS) $(APP_SRCS) $(NATIVE_PCSC_LIBS) -pthread -o $@

arm: | $(ARM_DIR)
	@test -n "$(SDK)" || { echo "[ERROR] SDK is not set. Run: SDK=/path/to/arm-sdk make arm"; exit 1; }
	@test -x "$(EXT_CXX)" || { echo "[ERROR] ARM cross-compiler not found at $(EXT_CXX)."; exit 1; }
	@test -d "$(SYSROOT)" || { echo "[ERROR] ARM sysroot not found at $(SYSROOT)."; exit 1; }
	"$(EXT_CXX)" --sysroot="$(SYSROOT)" $(BASE_CXXFLAGS) $(CXXFLAGS) -fdebug-prefix-map="$(SDK)"=/sdk -I"$(SYSROOT)/usr/include/PCSC" $(APP_SRCS) -L"$(SYSROOT)/usr/lib" -lpcsclite -pthread -o $(ARM_BIN)

test: $(TEST_FILTER_BIN) $(TEST_MONITOR_BIN) $(NATIVE_BIN)
	./$(TEST_FILTER_BIN)
	./$(TEST_MONITOR_BIN)
	@echo "=== CLI smoke checks ==="
	./$(NATIVE_BIN) --version
	./$(NATIVE_BIN) --help >/dev/null
	@if ./$(NATIVE_BIN) --present-ms -5 >/dev/null 2>&1; then \
		echo "[FAIL] Expected non-zero exit for --present-ms -5"; exit 1; \
	else \
		rc=$$?; echo "[PASS] Invalid flag exited with code $$rc"; test $$rc -eq 2; \
	fi
	bash tests/test_cli_signals.sh ./$(NATIVE_BIN)
	bash tests/test_build_script.sh
	@if [ -f tests/test_summarize_log.py ]; then python3 tests/test_summarize_log.py; fi

$(TEST_FILTER_BIN): tests/test_card_filter.cpp src/atr_profile.cpp src/card_filter.cpp src/atr_profile.hpp src/card_filter.hpp | $(NATIVE_DIR)
	$(CXX) $(BASE_CXXFLAGS) $(CXXFLAGS) tests/test_card_filter.cpp src/atr_profile.cpp src/card_filter.cpp -o $@

$(TEST_MONITOR_BIN): tests/test_monitor_recovery.cpp src/atr_profile.cpp src/card_filter.cpp src/reader_monitor.cpp src/atr_profile.hpp src/card_filter.hpp src/pcsc_interface.hpp src/reader_monitor.hpp | $(NATIVE_DIR)
	$(CXX) $(BASE_CXXFLAGS) $(CXXFLAGS) tests/test_monitor_recovery.cpp src/atr_profile.cpp src/card_filter.cpp src/reader_monitor.cpp -o $@

check-arm: arm
	@echo "=== ARM Binary Inspection ==="
	file $(ARM_BIN)
	@if [ -n "$(EXT_READELF)" ] && [ -x "$(EXT_READELF)" ]; then "$(EXT_READELF)" -d $(ARM_BIN) | grep -E 'NEEDED|RUNPATH|RPATH' || true; fi
	@command -v qemu-arm >/dev/null 2>&1 || { echo "[ERROR] qemu-arm not found; install qemu-user."; exit 1; }
	@echo "=== QEMU Loader Dependency Check ==="
	qemu-arm -L "$(SYSROOT)" "$(SYSROOT)/lib/ld-linux-armhf.so.3" --list $(ARM_BIN)
	@echo "=== QEMU Runtime Version Check ==="
	qemu-arm -L "$(SYSROOT)" $(ARM_BIN) --version

sha256: arm
	sha256sum $(ARM_BIN) > $(ARM_SHA)
	sha256sum -c $(ARM_SHA)
	cat $(ARM_SHA)

clean:
	rm -rf $(NATIVE_DIR) $(ARM_DIR)
