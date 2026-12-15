# C17 Developer Report

```text
source (.cm/.c) ─▶ cm_lex ─▶ cm_parse ─▶ cm_analyze ─▶ cm_ir_generate ─▶ cm_ir_validate
                      │          │           │                │
                    tokens      AST       symbols         student IR
                                                              │
                                                        cm_llvm_emit
                                                              │
                              executable ◀─ gcc -no-pie ◀─ gcc -c ◀─ llc (output.s)
```

## Architecture & Module Summary

`cminorcc` (`C/src/main.c` -> `cm_driver_main` in `C/src/driver.c`) is written in strict ISO C17 (`-std=c17 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror`) with zero Python runtime dependency (`ldd C/build/cminorcc` links only `libc.so.6`).

1. **Foundation (`arena.c`, `strbuf.c`, `source.c`, `diagnostics.c`):**
   - `CmArena` allocates 16-byte-aligned blocks in chunks (`>= 4096` bytes) with overflow-checked `cm_checked_add`/`cm_checked_mul`.
   - `CmStrBuf` provides sticky-error growable string formatting.
   - `cm_source_load_file` opens with `O_RDONLY | O_NONBLOCK`, enforces `S_ISREG` (rejecting FIFOs/directories/devices), and caps input at `1,048,576` bytes.
   - `CmDiagList` deep-copies diagnostic spans and messages across all 15 SRS `CmDiagCode` categories.
2. **Frontend (`tokens.c`, `lexer.c`, `ast.c`, `parser.c`, `symbols.c`, `semantics.c`):**
   - `cm_lex` tracks physical 1-based line/column spans, handles LF/CRLF and non-nested comments, rejects preprocessing directives and line splices, and recognizes excluded operators/nondecimal literals cleanly.
   - `cm_parse` uses recursive descent for declarations/statements and precedence climbing for expressions, bounding recursion at `CM_MAX_NESTING = 128`, assigning dense sequential AST `node->id` values, and recovering at function boundaries for up to `CM_MAX_SYNTAX_ERRORS = 8` errors.
   - `cm_analyze` builds lexical scopes (`CM_SCOPE_FILE`, `PROTOTYPE`, `FUNCTION`, `BLOCK`), assigns unique `CmSymbol->identity` integers, validates prototypes/definitions/arity (`<= 6` params)/lvalues/`main` signature/top-level returns/loop jumps, and populates `O(1)` lookup tables (`expr_info`, `decl_symbol`, `ref_by_node`, `jump_target`) indexed by `node->id`.
3. **Middle End (`ir.c`, `ir_generator.c`, `ir_validator.c`):**
   - `cm_ir_generate` lowers the semantic model into an explicit CFG of three-address instructions (`READ`, `WRITE`, `UNARY`, `BINARY`, `CALL`) and terminators (`JUMP`, `BRANCH`, `RETURN`), preserving left-to-right operand capture and short-circuit `merge` slots.
   - `cm_ir_validate` verifies CFG reachability, single-def SSA temporaries, iterative dominator-tree dominance on every temporary use, merge-slot path initialization, and call signatures.
4. **Backend & Toolchain (`llvm_backend.c`, `toolchain.c`, `driver.c`):**
   - `cm_llvm_emit` lowers validated IR to deterministic textual LLVM IR (`x86_64-pc-linux-gnu`).
   - `cm_emit_assembly` runs `llc -O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm` and `as --64` via `fork`/`execvp` with `15`-second timeouts and atomic destination replacement.
5. **Optional Studio Bridge (`studio_bridge.c`):**
   - Standalone C17 binary `C/build/cminor-studio-inspect` emits structured JSON for tokens, AST, scopes/symbols/references, student IR/CFG, LLVM IR, and diagnostics without duplicating compiler logic in Python.

See [ARCHITECTURE.md](ARCHITECTURE.md), [INTERFACE_CONTRACT.md](INTERFACE_CONTRACT.md), [MEMORY_OWNERSHIP.md](MEMORY_OWNERSHIP.md), and [AI_ASSISTANCE.md](AI_ASSISTANCE.md) for full details.
