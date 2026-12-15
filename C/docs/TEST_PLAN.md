# C Minor Compiler — C17 Test Plan

## 1. Phase C1: Foundation Verification (Active)
- **Target:** `make -C C test` (`BUILD=release`), `make -C C sanitize` (`BUILD=asan`, `ASAN_OPTIONS=detect_leaks=1`), and `make -C C BUILD=debug test-foundation`.
- **Suite:** `C/tests/foundation/test_foundation.c`
  - Header compilation gate: includes all 17 `C/include/*.h` headers under `-std=c17 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror`.
  - `common.h`: limit constants, target/version strings, `cm_checked_add` and `cm_checked_mul` normal and overflow boundaries.
  - `arena.c`: 16-byte alignment across varied sizes, multi-chunk growth, oversized allocations, zero-byte allocation, `calloc` zeroing, `alloc_array` overflow rejection, `strndup`/`strdup`, idempotent destroy, zero-init safety.
  - `strbuf.c`: empty `take`, `append`, `append_n`, `append_char`, `appendf` multi-doubling growth, `take` ownership reset, idempotent destroy.
  - `diagnostics.c`: `cm_span_through`, all 15 diagnostic code strings, all 3 formatting modes (`has_span`, `path`-only, tool-level), string lifetime independence after caller `free()`.
  - `source.c`: memory loading with embedded NUL, `CM_MAX_SOURCE_BYTES` exact accept, `CM_MAX_SOURCE_BYTES + 1` rejection (`LIMIT_ERROR` at `1:1`), file loading, missing file (`IO_ERROR`), directory rejection (`IO_ERROR`), FIFO non-blocking rejection (`IO_ERROR`).
- **Honest Migration Gate:** Unimplemented targets (`build`, `acceptance`, `robustness`, `demo`, `verify`, `studio`) must exit non-zero until their respective phases are implemented.

## 2. Planned Downstream Verification (Phases C2–C8)
- **C2–C7 Unit & Regression Suites:** Stage-specific tests for lexer, parser, semantics, IR/validator, LLVM emitter, and toolchain/driver, plus ASan/UBSan checks on every phase.
- **C8 Compulsory Verification Gate:**
  - >= 50 distinct functional acceptance cases compiled end-to-end via `cminorcc` -> `llc` -> `as`/`gcc` and executed natively (`CM-VER-002`, `CM-VER-003`).
  - >= 100 distinct malformed/mutated inputs with 5-second per-case compiler timeout (`CM-NFR-003`).
  - Minimum input bounds verification: 32 KiB / 4,000 tokens, 16 block/expr nesting, 32 functions, 6 params, 64 locals/block, 2,048-char lines (`CM-NFR-002`).
  - Clean offline reproduction on Linux x86-64 (`CM-NFR-001`, `CM-VER-006`).
