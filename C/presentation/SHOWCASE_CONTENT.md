# C Minor Compiler (C17) Showcase Presentation · 15 Slides

> **Academic Honesty Note:** All technical metrics below come from recorded C17 verification runs (`C/evidence/`). **11** of 98 SRS requirements remain `REVIEW_REQUIRED` pending personal student walkthroughs, Shahedul Islam Bijoy's Git attribution confirmation, and course staff acceptance. Do not present this provisional release candidate as completed personal-authorship sign-off.

## Team & Presenters
- **Sakib Mustafa** (`232-115-234`) — Assigned: Foundation (`C1`), Lexer (`C2`), Parser/AST (`C3`), Semantics/Symbols (`C4`), Frontend/ASan Verification (`C8`), CMinor Studio (`C9`), Frontend Docs & Presentation (`C10`)
- **Shahedul Islam Bijoy** (`232-115-239`, Git attribution **PENDING**) — Assigned: Student IR & Validator (`C5`), LLVM Backend (`C6`), Driver & POSIX Toolchain (`C7`), Backend/Robustness/Native Verification (`C8`), Backend Docs & Release Verification (`C10`)

---

## Slide Deck & Two-Person Script

| Slide | Presenter | On-Screen Content | Source / Evidence Reference | Spoken Script & Likely Examiner Questions |
|---|---|---|---|---|
| **1. Title & Scope** | Sakib | **C Minor Compiler v2.0 (C17)** · Standalone `cminorcc 2.0.0-c17`, Linux x86-64 ELF, LLVM `llc` 18.1.3, optional CMinor Studio | `C/README.md`, `C/include/common.h` | **Sakib:** "We migrated the C Minor compiler from Python v1.0 to standalone ISO C17 with zero Python runtime dependency." **Q:** *Which parts are compulsory vs optional?* CLI `cminorcc` is compulsory; Studio is optional. |
| **2. Problem & Objectives** | Bijoy | Course-defined C Minor profile; handwritten front end, independent 3-address IR, LLVM IR lowering; strict System V AMD64 ABI & diagnostic fidelity | `C/docs/DEVELOPER_REPORT.md`, `C/evidence/showcase/` | **Bijoy:** "LLVM handles x86-64 register allocation and instruction selection after our student IR already captures source evaluation order and control flow." **Q:** *What does GCC touch?* Only `.s` assembly and `.o` object files. |
| **3. Language Profile** | Sakib | Signed 32-bit `int`, `void`, blocks, `if/else`, `while`, `for`, `break/continue`, recursion, left-to-right operand capture; exclusions (`#include`, pointers, arrays, globals) | `C/docs/LANGUAGE.md`, `C/src/lexer.c`, `C/src/semantics.c` | **Sakib:** "Unlike ISO C, C Minor requires `int main(void)`, explicit prototypes before calls, and a top-level return at the end of every `int` function." **Q:** *Why reject `#include`?* No preprocessor is allowed. |
| **4. C17 Architecture & Memory Policy** | Sakib | Stage pipeline diagram; `CmArena` (16-byte aligned, `4096`B chunks), `CmStrBuf` (sticky error), `cm_checked_add/mul`, `O_NONBLOCK` + `S_ISREG` source loader | `C/docs/ARCHITECTURE.md`, `C/docs/MEMORY_OWNERSHIP.md`, `C/src/{arena,strbuf,source}.c` | **Sakib:** "Each stage owns an arena so cleanup is one `cm_*_destroy` call, and overflow-checked helpers prevent wraparound bugs." **Q:** *What if a user passes a FIFO?* `O_NONBLOCK` + `S_ISREG` rejects it immediately without hanging. |
| **5. Lexical Analysis** | Sakib | 9 keywords, 21 punctuators, decimal literals `0..2147483647`, 1-based spans across LF/CRLF & comments, line-splice & directive rejection | `C/src/{tokens,lexer}.c`, `C/evidence/showcase/tokens.txt` | **Sakib:** "Multi-line `/* ... */` comments advance physical line/column state so subsequent tokens and directives report exact coordinates." **Q:** *How are excluded literals like `0x10` handled?* Lexed as one token and flagged `UNSUPPORTED_FEATURE`. |
| **6. Recursive-Descent Parser & AST** | Sakib | Precedence climbing (`=` right-assoc), `CmAstNode` tagged union, dense `uint32_t id`, `CM_MAX_NESTING=128`, function-boundary recovery (`<= 8` errors) | `C/include/ast.h`, `C/src/{ast,parser}.c`, `C/evidence/showcase/ast.txt` | **Sakib:** "Parentheses keep lvalues assignable (`(x) = 4`), and an explicit stack in `cm_ast_dump` prevents dump recursion overflow." **Q:** *How does `else` bind?* Greedily to the nearest unmatched `if`. |
| **7. Semantic Analysis & `O(1)` Tables** | Sakib | `CmScope` parent chain (`S0..S7`), unique `CmSymbol->identity`, shadowing (`sum` `#10` vs `#13`), `O(1)` arrays (`expr_info`, `decl_symbol`, `ref_by_node`, `jump_target`) | `C/include/symbols.h`, `C/src/{symbols,semantics}.c`, `C/evidence/showcase/symbols.txt` | **Sakib:** "Indexing semantic annotations by AST `node->id` avoids hash lookups in IR generation and clearly separates shadowed locals by ID." **Q:** *Can a local shadow a function?* Yes, in inner scopes. |
| **8. Independent Student IR** | Bijoy | `CmIrModule`: `tN = read vM`, `write`, unary/binary/`truth`, `call #id`; strict left-to-right snapshot in `x + (x = 4)` (`1 + 4 = 5`) and `combine(x, x = 3)` (`13`) | `C/include/ir.h`, `C/src/{ir,ir_generator}.c`, `C/evidence/showcase/student-ir.txt` | **Bijoy:** "`t1 = read v7` snapshots `x` before `write v7, 4` runs, preserving left-to-right evaluation." **Q:** *Why not emit LLVM IR directly from AST?* Student IR decouples evaluation/CFG rules from backend syntax. |
| **9. CFG Lowering & Dominance Validator** | Bijoy | Short-circuit `merge1` negative slots (`logic.rhs`/`logic.skip`/`logic.join`), `for` `continue -> update` vs `while` `continue -> cond`, Cooper-Harvey-Kennedy dominators | `C/src/ir_validator.c`, `C/docs/IR_REFERENCE.md` | **Bijoy:** "Before LLVM sees anything, `cm_ir_validate` proves every temporary is single-def and dominates all uses, and every `merge` slot is written on all incoming paths." **Q:** *How are `merge` slots named?* Negative IDs (`-1`, `-2` -> `merge1`, `merge2`). |
| **10. LLVM Lowering & Native ELF** | Bijoy | `define i32 @main()`, `define internal @cm.fn.<id>`, entry `alloca i32, align 4`, `sdiv`/`srem`/`icmp`+`zext i1 to i32`, `llc` 18.1.3 -> `.s` -> `.o` -> ELF exit `0` | `C/src/llvm_backend.c`, `C/evidence/showcase/{backend.ll,output.s,executable-inspection.txt}` | **Bijoy:** "Fixed `source_filename = "cminor"` guarantees identical assembly across paths, and `main` exports cleanly while helpers stay `internal`." **Q:** *Why `zext`?* Comparisons return `i32` `0`/`1`, whereas `br` needs `i1`. |
| **11. Safe Subprocess Driver & Diagnostics** | Bijoy | `fork()` + `execvp()` argv arrays (no shell), `FD_CLOEXEC` exec pipe, `poll()` `15s` timeout, `as --64` preflight, atomic `rename()` preserving prior `.s` on error | `C/src/{toolchain,driver}.c`, `C/docs/CLI.md`, `C/evidence/showcase/diagnostics.txt` | **Bijoy:** "A failing `llc` or missing file never clobbers an existing `.s` output because assembly is staged in the destination directory and renamed last." **Q:** *How do you catch `execvp` `ENOENT`?* Via the `FD_CLOEXEC` pipe. |
| **12. Comprehensive Verification** | Bijoy | **8/8** C suites, **ASan+UBSan+LSan 0/0**, **118/118** acceptance (59 native + 59 negative), **163/163+17/17** robustness, **146/146** differential vs Python, **32 KiB** boundary, offline seccomp `EPERM` | `C/docs/TESTING.md`, `C/evidence/verification/` | **Bijoy:** "Every number is from real C17 binary executions—not Python v1.0 counts—including 146/146 differential parity against `Python/cminorcc`." **Q:** *How is `cminorcc` proven Python-free?* `ldd` shows only `libc.so.6`. |
| **13. CMinor Studio Live Demo** | Sakib | `cminor-studio-inspect` C17 JSON bridge (`0` `Python/compiler` imports); **8/8** `test_studio`; trusted SHA256 execution guardrail; live Check/Compile/Run/Diagnostics walkthrough | `C/src/studio_bridge.c`, `C/studio/`, `C/evidence/studio/integration.txt` | **Sakib:** "Studio calls our C17 binaries over subprocesses—it never implements compiler logic in Python and refuses to execute modified examples." **Q:** *What if someone edits `showcase.cm`?* `Run Example` disables immediately. |
| **14. Honest AI & Attribution Disclosure** | Sakib & Bijoy | Swarm AI (`gemini-4-hydrogen-high`, `carbon`, `neon`) built/verified migration; Sakib (`232-115-234`) & Bijoy (`232-115-239`, Git attribution **PENDING**) | `C/docs/AI_ASSISTANCE.md`, `CONTRIBUTIONS.md`, `docs/COMMIT_RESPONSIBILITY_MAP.md` | **Both:** "We disclose AI assistance transparently, never impersonated Bijoy's Git identity, and keep 11 human/ownership items `REVIEW_REQUIRED`." **Q:** *Why `REVIEW_REQUIRED`?* Technical passes don't prove personal walkthroughs. |
| **15. Limitations & Conclusion** | Bijoy | Linux x86-64 + LLVM 18.1.3 scope; 8-error parser cap; 1 MiB / 128-depth bounds; 11 open walkthrough items; clean C-only release candidate `C-Minor-Compiler-C-v2.0.zip` | `C/docs/KNOWN_LIMITATIONS.md`, `C/docs/FINAL_HANDOVER.md` | **Bijoy:** "The C17 compiler achieves 100% technical parity and memory safety; we are ready for our code walkthrough and final course review." |

---

## Live Demo Commands (C17 Native Path)

```sh
# 1. Build standalone C17 binaries and inspect capabilities + zero-Python linkage
make build
ldd C/build/cminorcc
ldd C/build/cminor-studio-inspect

# 2. Run the end-to-end C17 showcase (tokens -> AST -> symbols -> IR -> LLVM -> .s -> .o -> ELF -> exit 0)
make demo
cat C/evidence/showcase/execution-result.txt

# 3. Demonstrate negative diagnostic (exit 1, NAME_ERROR) and untouched Python reference parity
./C/build/cminorcc --check C/examples/invalid-forward-call.cm
python3 C/tests/differential/run_differential.py

# 4. Run full verification suite (build + 8 C test suites + 118 acceptance + 163/17 robustness + ASan/LSan + demo)
make verify

# 5. Launch optional CMinor Studio (100% C17 backend via cminor-studio-inspect)
make studio
# Open http://127.0.0.1:8765/ -> Complete showcase -> Check -> Compile -> Run Example -> Undeclared function
```
