# C Minor Compiler — C17 Migration Status

## Overview
- **Integration branch:** `migration/c17-compiler`
- **Canonical repository:** `/home/sakib/projects/C-Minor-Compiler` (WSL Ubuntu 24.04)
- **Preserved Python baseline:** `Python/` (frozen reference at tag `v1.0`, commit `49f9be3601113af0e7038b9af2312a98d2374dff`)
- **Primary academic C17 implementation:** `C/` (in progress; Phase C0 skeleton only)
- **Target:** Linux x86-64, System V AMD64 ABI, ELF, LLVM `llc` 18.1.3 (`-O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm`)

## Verified Toolchain & Swarm Configuration
- **C compiler:** `gcc` 13.3.0 (`-std=c17 -Wall -Wextra -Wpedantic -Werror`, `-fsanitize=address,undefined` verified)
- **LLVM backend:** Ubuntu LLVM 18.1.3 (`llc`)
- **Reference runtime:** Python 3.12.3, GNU Make 4.3
- **Swarm worker model:** `gemini-4-hydrogen-high` (Gemini 4 Hydrogen (High))
- **Swarm verifier model:** `gemini-4-carbon-high` (Gemini 4 Carbon (High))
- **Worktree root:** `/home/sakib/projects/c-minor-worktrees/` (external to repository)

## Milestone Roadmap

| Phase | Milestone | Status | Branch / Worktree | Verifier Verdict | Notes |
|---|---|---|---|---|---|
| C0 | Repository audit & separation | **COMPLETE** | `agent/c-repository` -> `migration/c17-compiler` | **PASS** (`9f5f1b3`) | `Python/` preserved; `C/` skeleton added; all Python checks passed |
| C1 | Architecture & interface contracts | **COMPLETE** | `agent/c-foundation` -> `migration/c17-compiler` | **PASS** (`488af5e`) | 17 frozen headers, foundation modules, ASan+UBSan+LSan passed, 98-row C traceability ledger |
| C2 | Lexical analysis | **COMPLETE** | `agent/c-lexer` -> `migration/c17-compiler` | **PASS** (`7d28a46`) | Sakib-assigned; 100% differential parity vs Python, ASan+UBSan+LSan passed |
| C3 | Parser & AST | **COMPLETE** | `agent/c-parser` -> `migration/c17-compiler` | **PASS** (`ef565a6`) | Sakib-assigned; 20/20 + 21/21 differential AST parity, ASan+UBSan+LSan passed |
| C4 | Semantic analysis & symbols | **COMPLETE** | `agent/c-semantics` -> `migration/c17-compiler` | **PASS** (`2cfac5e`) | Sakib-assigned; 32 KiB Frontend Gate & 22+36 differential checks passed |
| C5 | Independent IR & validator | **AWAITING_VERIFIER** | `agent/c-ir` (`4fb6f95`, `ffabc54`) | **BLOCKED (Quota 0%)** | Implementation committed & self-tested; paused at `@verifier` gate due to 0% Gemini quota (resets `2026-12-15T02:34:12Z`) |
| C6 | LLVM backend | **COMPLETE** | `agent/c-backend` -> `migration/c17-compiler` | **PASS** (`1736336`) | Bijoy-assigned (Git attribution PENDING); native `llc`+`gcc` ELF execution & ASan passed |
| C7 | Driver & native toolchain | NOT_STARTED | `agent/c-driver` | — | Depends on C2–C6 |
| C8 | Integration & full verification | NOT_STARTED | `migration/c17-compiler` | — | Depends on C7 |
| C9 | CMinor Studio integration | NOT_STARTED | `agent/c-studio` | — | Depends on C7–C8 |
| C10 | Documentation & release packaging | NOT_STARTED | `agent/c-documentation` | — | Depends on C8–C9 |

## Phase C0 Verification Summary
- `make python-build`: exit 0 (`Python syntax checked: 15 files`)
- `make python-test`: exit 0 (`Ran 42 tests`, `OK`)
- `make python-robustness`: exit 0 (`163/163 passed, 0 failures, 0 crashes, 0 timeouts`)
- `cd Python && python3 -m unittest studio.test_studio -v`: exit 0 (`Ran 6 tests`, `OK`)
- `cd Python && python3 scripts/clean_verify.py`: exit 0 (44 allowlisted files, offline `EPERM` seccomp filter, `42` tests + `163` robustness + native showcase)
- `cd Python && python3 scripts/audit_ledger.py --srs /home/sakib/projects/C-Minor-Compiler/docs/SRS.txt`: exit 0 (`98 compulsory IDs, exact match`)
- `make c-build`, `make c-test`, `make c-verify`, `make build`, `make test`, `make verify`, `make demo`: all fail honestly (non-zero exit) until C stages are implemented.

## Active Blocker (Paused at Phase C5 Verification Gate)
- **Cause:** Both `@verifier` models authorized by the mission (`gemini-4-carbon-high` -> 429 third-party 5h limit; `gemini-4-neon-high` -> 429 individual quota 0%) and all `gemini-4-hydrogen-*` worker models reached **0% quota** (`resets: 2026-12-15T02:34:12Z`). Per mission rules, unavailable models were NOT silently substituted and unverified Phase C5 commits were NOT merged.
- **Preserved work:** Phase C5 commits `4fb6f95` (`feat(c-ir): implement independent three-address IR and generator`) and `ffabc54` (`feat(c-ir-validator): implement independent IR validator and IR test suite`) remain safely preserved on branch `agent/c-ir` in `/home/sakib/projects/c-minor-worktrees/agent-c-ir`.
- **How to resume:** After quota resets (`2026-12-15T02:34:12Z`), wake `@verifier` to audit `agent/c-ir` (`4fb6f95`, `ffabc54`), merge C5 into `migration/c17-compiler`, and continue autonomously through C7, C8, C9, and C10.
