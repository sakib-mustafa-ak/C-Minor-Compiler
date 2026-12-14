# C Minor Compiler — C17 Architecture

## 1. Overview
`C/` implements the primary academic **C17** compiler (`cminorcc`) for the course-defined C Minor language (SRS v1.0), targeting **Linux x86-64 (System V AMD64 ABI, ELF)** via **LLVM `llc` 18.1.3**.

- **Behavioral Reference:** `Python/` holds the preserved v1.0 Python 3.12 reference implementation (`v1.0` / `49f9be3`). The C17 compiler is completely standalone and **never** invokes Python or delegates to `Python/`.
- **Build & Standards:** Compiled with `-std=c17 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror -Iinclude`.

## 2. Pipeline & Module Ownership

Each compiler stage is independently inspectable and owns a focused header/source pair:

| Stage | Header(s) (`C/include/`) | Implementation (`C/src/`) | Phase | Status |
|---|---|---|---|---|
| Foundation & Limits | `common.h`, `arena.h`, `strbuf.h` | `arena.c`, `strbuf.c` | C1 | **Implemented & Tested** |
| Source & Diagnostics | `source.h`, `diagnostics.h` | `source.c`, `diagnostics.c` | C1 | **Implemented & Tested** |
| Lexical Analysis | `tokens.h`, `lexer.h` | `tokens.c`, `lexer.c` | C2 | Planned (`NOT_STARTED`) |
| Syntax Analysis & AST | `ast.h`, `parser.h` | `ast.c`, `parser.c` | C3 | Planned (`NOT_STARTED`) |
| Semantic Analysis & Symbols | `symbols.h`, `semantics.h` | `symbols.c`, `semantics.c` | C4 | Planned (`NOT_STARTED`) |
| Independent Three-Address IR | `ir.h`, `ir_generator.h`, `ir_validator.h` | `ir.c`, `ir_generator.c`, `ir_validator.c` | C5 | Planned (`NOT_STARTED`) |
| LLVM IR Lowering | `llvm_backend.h` | `llvm_backend.c` | C6 | Planned (`NOT_STARTED`) |
| Toolchain & CLI Driver | `toolchain.h`, `driver.h` | `toolchain.c`, `driver.c`, `main.c` | C7 | Planned (`NOT_STARTED`) |

## 3. Core Architectural Invariants
- **No Preprocessing / No C Frontend:** `cminorcc` reads one `.cm` or `.c` regular file (bounded at `CM_MAX_SOURCE_BYTES = 1 MiB` using `O_RDONLY | O_NONBLOCK` + `fstat` `S_ISREG`), rejects preprocessing directives and line splices, and passes only generated LLVM IR (`.ll`) to `llc` and generated assembly (`.s`) to `as`/`gcc`.
- **Bounded Complexity & Overflow Safety:** Parser nesting is bounded by `CM_MAX_NESTING = 128`, parameter count by `CM_MAX_PARAMS = 6`, and all size calculations use `cm_checked_add` / `cm_checked_mul`.
- **O(1) Semantic Lookup:** AST nodes carry dense sequential `uint32_t id` values; `CmSemanticModel` indexes expression info, declaration symbols, identifier references, and loop jump targets in `O(1)` arrays of length `node_count`.
- **Independent Student IR & Dominance Validation:** The three-address IR uses explicit basic blocks, temporaries (`tN`), positive symbol-ID slots (`vN`), negative merge slots (`mergeN`) for short-circuiting, and explicit `truth` normalization before LLVM `i32`/`i1` lowering.
- **Safe Subprocess Execution & Atomic Output:** External tools (`llc`, `as`) are launched via `fork`/`execvp` argument arrays (never shell strings) with `CM_TOOL_TIMEOUT_SEC = 15`. Generated `.s`/`.ll` outputs are staged in the destination directory and atomically renamed only after verification succeeds.
