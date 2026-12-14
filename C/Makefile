.PHONY: build test test-foundation sanitize acceptance robustness demo verify studio clean

.DEFAULT_GOAL := build

BUILD ?= release
CC ?= gcc

BASE_CFLAGS := -std=c17 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror -Iinclude
ifeq ($(BUILD),release)
MODE_CFLAGS := -O2
MODE_LDFLAGS :=
else ifeq ($(BUILD),debug)
MODE_CFLAGS := -O0 -g
MODE_LDFLAGS :=
else ifeq ($(BUILD),asan)
MODE_CFLAGS := -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined
MODE_LDFLAGS := -fsanitize=address,undefined
else
$(error Unsupported BUILD=$(BUILD); expected release, debug, or asan)
endif

CFLAGS := $(BASE_CFLAGS) $(MODE_CFLAGS)
LDFLAGS := $(MODE_LDFLAGS)

BUILD_DIR := build/$(BUILD)
OBJ_DIR := $(BUILD_DIR)/obj
BIN_DIR := $(BUILD_DIR)/bin

FOUNDATION_SRCS := src/arena.c src/strbuf.c src/diagnostics.c src/source.c
FOUNDATION_OBJS := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(FOUNDATION_SRCS))
FOUNDATION_TEST_OBJ := $(OBJ_DIR)/test_foundation.o
FOUNDATION_BIN := $(BIN_DIR)/test_foundation

$(OBJ_DIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(FOUNDATION_TEST_OBJ): tests/foundation/test_foundation.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(FOUNDATION_BIN): $(FOUNDATION_OBJS) $(FOUNDATION_TEST_OBJ)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

test-foundation: $(FOUNDATION_BIN)
	$(FOUNDATION_BIN)

test: test-foundation

sanitize:
	ASAN_OPTIONS=detect_leaks=1 $(MAKE) BUILD=asan test-foundation

build acceptance robustness demo verify studio:
	@echo "error: C/$@ is not yet implemented (Phase C1 foundation only; full compiler stages not yet built)." >&2
	@echo "Run 'make -C C test' or 'make -C C sanitize' for Phase C1 foundation verification." >&2
	@exit 1

clean:
	rm -rf build
