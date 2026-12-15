# Implementation Comparison — Python Reference vs. C17 Implementation

This document tracks architectural and behavioral parity between the preserved Python v1.0 reference implementation (`Python/`) and the new C17 implementation (`C/`).

> **Honesty Note:** All historical v1.0 verification counts (42 regression methods, 118 functional acceptance cases, 163 robustness cases, 6 Studio tests) belong exclusively to `Python/`. The `C/` implementation is at Phase C0 (skeleton only) and has no compiled compiler stages yet.

## High-Level Pipeline Comparison

| Stage | Python Reference (`Python/`) | C17 Implementation (`C/`) | Status |
|---|---|---|---|
| Source & Diagnostics | `Python/compiler/diagnostics.py` | `C/include/{common,arena,strbuf,source,diagnostics}.h`, `C/src/{arena,strbuf,source,diagnostics}.c` | C17 C1 PASS (`488af5e`) |
| Lexer & Tokens | `Python/compiler/lexer.py`, `tokens.py` | `C/src/lexer.c`, `C/src/tokens.c` | C17 C2 PASS (`7d28a46`) |
| Parser & AST | `Python/compiler/parser.py`, `ast_nodes.py` | `C/src/parser.c`, `C/src/ast.c` | C17 C3 PASS (`ef565a6`) |
| Semantics & Symbols | `Python/compiler/semantics.py`, `symbols.py` | `C/src/semantics.c`, `C/src/symbols.c` | C17 C4 PASS (`2cfac5e`) |
| Independent IR & Validator | `Python/compiler/ir.py`, `ir_generator.py`, `ir_validator.py` | `C/src/ir.c`, `C/src/ir_generator.c`, `C/src/ir_validator.c` | C17 C5 PASS (`4fb6f95`, `ffabc54`) |
| LLVM Backend | `Python/compiler/llvm_backend.py` | `C/src/llvm_backend.c` | C17 C6 PASS (`1736336`) |
| CLI Driver & Toolchain | `Python/compiler/driver.py`, `toolchain.py`, `Python/cminorcc` | `C/src/main.c`, `C/src/driver.c`, `C/src/toolchain.c` -> `C/build/cminorcc` | C17 C7 PASS (`1448bd2`) |
| Optional Studio | `Python/studio/` | `C/src/studio_bridge.c` (`cminor-studio-inspect`) + `C/studio/` | C17 C9 PASS (`8d22a6f`) |

## Key Engineering Differences (Planned)
- **Memory & Ownership:** Python relies on garbage collection and frozen dataclasses; C17 will use explicit arena/owner-scoped allocations verified with AddressSanitizer and UndefinedBehaviorSanitizer (`-fsanitize=address,undefined`).
- **Process Execution:** Python uses `subprocess.run(argv, ...)`; C17 will use `fork`/`execvp` (or `posix_spawnp`) with explicit argument arrays, pipe capture, and timeouts — never `system()` or shell interpolation.
- **No Python Delegation:** `C/build/cminorcc` will be a standalone native ELF executable with zero runtime dependency on Python.
