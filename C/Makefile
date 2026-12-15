.PHONY: build test test-foundation test-lexer test-parser test-semantics test-ir test-backend test-cli test-stress test-studio-inspect sanitize acceptance robustness demo verify studio clean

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
COMPILER_SRCS := $(FOUNDATION_SRCS) src/tokens.c src/lexer.c src/ast.c src/parser.c src/symbols.c src/semantics.c src/ir.c src/ir_generator.c src/ir_validator.c src/llvm_backend.c src/toolchain.c src/driver.c

FOUNDATION_OBJS := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(FOUNDATION_SRCS))
COMPILER_OBJS := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(COMPILER_SRCS))
LEXER_OBJS := $(FOUNDATION_OBJS) $(OBJ_DIR)/tokens.o $(OBJ_DIR)/lexer.o
PARSER_OBJS := $(LEXER_OBJS) $(OBJ_DIR)/ast.o $(OBJ_DIR)/parser.o
SEMANTICS_OBJS := $(PARSER_OBJS) $(OBJ_DIR)/symbols.o $(OBJ_DIR)/semantics.o
IR_OBJS := $(SEMANTICS_OBJS) $(OBJ_DIR)/ir.o $(OBJ_DIR)/ir_generator.o $(OBJ_DIR)/ir_validator.o $(OBJ_DIR)/llvm_backend.o
BACKEND_OBJS := $(OBJ_DIR)/arena.o $(OBJ_DIR)/strbuf.o $(OBJ_DIR)/diagnostics.o $(OBJ_DIR)/llvm_backend.o

CMINORCC_BIN := $(BIN_DIR)/cminorcc
INSPECT_BIN := $(BIN_DIR)/cminor-studio-inspect
FOUNDATION_BIN := $(BIN_DIR)/test_foundation
LEXER_BIN := $(BIN_DIR)/test_lexer
PARSER_BIN := $(BIN_DIR)/test_parser
SEMANTICS_BIN := $(BIN_DIR)/test_semantics
IR_BIN := $(BIN_DIR)/test_ir
BACKEND_BIN := $(BIN_DIR)/test_backend
CLI_BIN := $(BIN_DIR)/test_cli
STRESS_BIN := $(BIN_DIR)/test_stress

$(OBJ_DIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/main.o: src/main.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/test_foundation.o: tests/foundation/test_foundation.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/test_lexer.o: tests/lexer/test_lexer.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/test_parser.o: tests/parser/test_parser.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/test_semantics.o: tests/semantics/test_semantics.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/test_ir.o: tests/ir/test_ir.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/test_backend.o: tests/backend/test_backend.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/test_cli.o: tests/cli/test_cli.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/test_stress.o: tests/stress/test_stress.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(CMINORCC_BIN): $(COMPILER_OBJS) $(OBJ_DIR)/main.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(INSPECT_BIN): $(IR_OBJS) $(OBJ_DIR)/studio_bridge.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

build/cminorcc: $(CMINORCC_BIN)
	@mkdir -p build
	cp $(CMINORCC_BIN) build/cminorcc

build/cminor-studio-inspect: $(INSPECT_BIN)
	@mkdir -p build
	cp $(INSPECT_BIN) build/cminor-studio-inspect

build: build/cminorcc build/cminor-studio-inspect
	./build/cminorcc --capabilities

$(FOUNDATION_BIN): $(FOUNDATION_OBJS) $(OBJ_DIR)/test_foundation.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(LEXER_BIN): $(LEXER_OBJS) $(OBJ_DIR)/test_lexer.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(PARSER_BIN): $(PARSER_OBJS) $(OBJ_DIR)/test_parser.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(SEMANTICS_BIN): $(SEMANTICS_OBJS) $(OBJ_DIR)/test_semantics.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(IR_BIN): $(IR_OBJS) $(OBJ_DIR)/test_ir.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(BACKEND_BIN): $(BACKEND_OBJS) $(OBJ_DIR)/test_backend.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(CLI_BIN): $(COMPILER_OBJS) $(OBJ_DIR)/test_cli.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(STRESS_BIN): $(COMPILER_OBJS) $(OBJ_DIR)/test_stress.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

test-foundation: $(FOUNDATION_BIN)
	$(FOUNDATION_BIN)

test-lexer: $(LEXER_BIN)
	$(LEXER_BIN)

test-parser: $(PARSER_BIN)
	$(PARSER_BIN)

test-semantics: $(SEMANTICS_BIN)
	$(SEMANTICS_BIN)

test-ir: $(IR_BIN)
	$(IR_BIN)

test-backend: $(BACKEND_BIN)
	$(BACKEND_BIN)

test-cli: $(CMINORCC_BIN) $(CLI_BIN)
	CMINORCC_BIN=$(CMINORCC_BIN) $(CLI_BIN)

test-stress: $(CMINORCC_BIN) $(STRESS_BIN)
	CMINORCC_BIN=$(CMINORCC_BIN) $(STRESS_BIN)

test-studio-inspect: $(INSPECT_BIN)
	@set -e; \
	tmp_err=$$(mktemp); \
	trap 'rm -f "$$tmp_err"' EXIT; \
	"$(INSPECT_BIN)" examples/showcase.cm >/dev/null 2>"$$tmp_err"; test ! -s "$$tmp_err"; \
	"$(INSPECT_BIN)" --check examples/showcase.cm >/dev/null 2>"$$tmp_err"; test ! -s "$$tmp_err"; \
	set +e; "$(INSPECT_BIN)" examples/invalid-forward-call.cm >/dev/null 2>"$$tmp_err"; rc=$$?; set -e; \
	test $$rc -eq 1; test ! -s "$$tmp_err"; \
	set +e; "$(INSPECT_BIN)" examples/invalid-directive.cm >/dev/null 2>"$$tmp_err"; rc=$$?; set -e; \
	test $$rc -eq 1; test ! -s "$$tmp_err"; \
	echo "studio-inspect tests: ALL PASSED"

test: test-foundation test-lexer test-parser test-semantics test-ir test-backend test-cli test-studio-inspect

sanitize:
	ASAN_OPTIONS=detect_leaks=1 $(MAKE) BUILD=asan test test-stress

acceptance: build
	python3 tests/acceptance/run_acceptance.py --bin ./build/cminorcc --json-out evidence/verification/acceptance.json

robustness: build
	python3 tests/robustness/run_robustness.py --bin ./build/cminorcc --json-out evidence/verification/robustness.json

demo: build
	python3 scripts/capture_showcase.py --bin ./build/cminorcc
	@cat evidence/showcase/execution-result.txt

verify: build test acceptance robustness sanitize demo

studio:
	$(MAKE) build && python3 -m studio.server

clean:
	rm -rf build
