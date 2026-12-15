# C17 Compiler Viva Preparation Guide (45 Beginner-Friendly Q&As)

This guide helps Sakib Mustafa (`232-115-234`) and Shahedul Islam Bijoy (`232-115-239`) explain every C17 implementation mechanism in `C/include/` and `C/src/` clearly during viva and code walkthroughs.

---

## Section A: C Fundamentals — Pointers, Structs & Tagged Unions (Q1–Q10)

### Q1. Why does `cminorcc` pass pointers (`CmSource *`, `CmDiagList *`) to almost every function instead of returning large structs by value?
**Answer:** Structs like `CmAstProgram`, `CmSemanticModel`, and `CmIrModule` contain arenas, arrays, and counters that can grow as the program compiles. Passing a pointer (`*out`) avoids copying the whole struct on every call, lets functions mutate the caller's struct in place, and leaves the return value free for a `CmResult` status code (`CM_OK`, `CM_ERR_SOURCE`, `CM_ERR_OOM`, etc.).

### Q2. What is an `enum` + `union` "tagged union" in C, and where do we use it?
**Answer:** C does not have built-in variant types like Rust `enum` or Python dataclasses, so we pair a `kind` enum tag with a `union` inside a `struct`. You always inspect `node->kind` (or `inst->kind`, `term->kind`, `op.kind`) before reading the matching `union` member. We use tagged unions in:
- `CmAstNode` (`C/include/ast.h`): `kind` (`CM_AST_IF`, `CM_AST_BINARY`, `CM_AST_CALL`, ...) selects which field inside `union { ... } as;` is active.
- `CmIrInst` and `CmIrTerm` (`C/include/ir.h`): `kind` selects `read`, `write`, `unary`, `binary`, `call`, or `jump`, `branch`, `ret`.
- `CmIrOperand` (`C/include/ir.h`): `kind` (`CM_IR_OP_CONSTANT` vs `CM_IR_OP_TEMP`) selects `as.constant` vs `as.temp_id`.

### Q3. Why is reading the wrong `union` field dangerous, and how do we prevent it?
**Answer:** A `union` stores all its fields at the same memory offset. Reading `as.call` when `kind == CM_IR_INST_READ` misinterprets integers as pointers or garbage—undefined behavior. Every AST visitor, semantic pass, IR generator, validator, and LLVM emitter uses an exhaustive `switch (node->kind)` with no `default` fallthrough when possible, so `-Wall -Wextra -Werror` warns at compile time if any enum case is forgotten.

### Q4. Why do `C/include/ast.h` and `C/include/symbols.h` write `typedef struct CmAstNode CmAstNode;` before defining `struct CmAstNode`?
**Answer:** That is a **forward declaration** (incomplete type). `CmAstNode` contains `CmAstNode **items;` and `CmAstNode *cond;` inside itself. C requires knowing the name `CmAstNode` exists before you can declare pointers to it inside its own struct body. Similarly, `CmScope` and `CmSymbol` point to each other (`CmScope` holds `CmSymbol **bindings`, and `CmSymbol` holds `CmScope *scope`), so both must be forward-declared first.

### Q5. What does a double pointer like `CmAstNode **items` or `CmSymbol **symbols` mean in our code?
**Answer:** It represents a dynamically sized **array of pointers**. For example, `CmAstNode **functions` in `program` points to a contiguous array of `CmAstNode *` pointers allocated in the arena or on the heap, paired with `size_t function_count`. Indexing `functions[i]` gives the `i`-th function AST node pointer.

### Q6. Why do we use `const` pointers (e.g., `const CmSemanticModel *model`) on later compiler passes?
**Answer:** Marking input parameters `const` guarantees at compile time that the parser does not mutate `CmTokenList`, semantic analysis does not mutate `CmAstProgram`, IR generation does not mutate `CmSemanticModel`, and LLVM emission does not mutate `CmIrModule`. Each compiler stage treats the prior stage's output as read-only truth.

### Q7. Why does `C/include/common.h` define `cm_checked_add` and `cm_checked_mul`?
**Answer:** Unsigned `size_t` arithmetic wraps around silently on overflow in C. If a malicious or huge input computes `count * elem_size` and wraps around to a tiny number, `malloc(tiny)` succeeds and the next `memcpy` overflows the heap! `cm_checked_add` checks `a > SIZE_MAX - b` and `cm_checked_mul` checks `a != 0 && b > SIZE_MAX / a` *before* adding or multiplying, returning `false` cleanly so the caller reports `CM_ERR_OOM` or `CM_ERR_LIMIT`.

### Q8. Why is `-D_POSIX_C_SOURCE=200809L` (and `_XOPEN_SOURCE 700` in `driver.c`) passed alongside `-std=c17`?
**Answer:** Strict `-std=c17` disables non-ISO POSIX extensions like `open`, `fstat`, `fork`, `execvp`, `poll`, `mkdtemp`, `realpath`, and `clock_gettime`. Defining `_POSIX_C_SOURCE=200809L` in `C/Makefile` exposes standardized POSIX.1-2008 system APIs cleanly under `-Wall -Wextra -Wpedantic -Werror`.

### Q9. How do we safely handle embedded NUL bytes (`\0`) or exact source lengths in `CmSource`?
**Answer:** `CmSource` (`C/include/source.h`) stores both `char *data` and `size_t len`, and always appends one extra `'\0'` sentinel at `data[len]`. The lexer scans up to `src->len` using byte offsets (`offset < src->len`) rather than relying solely on `strlen`, so an unexpected `'\0'` byte inside a file is caught explicitly as a non-printable `LEXICAL_ERROR` at its exact line and column instead of truncating the file silently.

### Q10. Why does `CmSource` open files with `O_RDONLY | O_NONBLOCK` and check `S_ISREG` via `fstat`?
**Answer:** If a user passes a named pipe (FIFO) like `mkfifo p && cminorcc p`, a plain `fopen("p", "r")` or blocking `open()` would hang forever waiting for a writer! Opening with `O_NONBLOCK` returns immediately, `fstat(fd, &st)` checks `S_ISREG(st.st_mode)` to reject FIFOs, directories, sockets, and devices with `IO_ERROR`, and reading up to `CM_MAX_SOURCE_BYTES + 1` bytes enforces the 1 MiB limit without reading unbounded streams.

---

## Section B: Memory Management — `CmArena`, `CmStrBuf` & `CmDiagList` (Q11–Q19)

### Q11. What is an arena allocator (`CmArena`), and why do compilers love arenas?
**Answer:** A `CmArena` (`C/include/arena.h`, `C/src/arena.c`) allocates large memory chunks (`>= 4096` bytes via `malloc`) linked together as a singly linked list (`head`). Small allocations simply bump an offset (`chunk->used`) inside the current chunk—nearly as fast as stack allocation. When a compiler phase finishes (or fails!), one call to `cm_arena_destroy(&arena)` walks the chunk list and frees everything at once, preventing forgotten `free()` calls and memory leaks across hundreds of AST nodes or IR instructions.

### Q12. How does `CmArenaChunk` guarantee 16-byte alignment (`CM_ARENA_ALIGN = 16`)?
**Answer:** Each `CmArenaChunk` includes `max_align_t align_pad;` right before the flexible array member `unsigned char data[];`, aligning the chunk payload start. Before each allocation, `cm_align_padding(head->data + head->used)` computes `(16 - (addr & 15)) & 15` padding bytes so every returned pointer is 16-byte aligned—safe for `uint64_t`, pointers, and structs without undefined unaligned-access errors under UBSan.

### Q13. What happens if someone asks `CmArena` for an allocation larger than 4096 bytes (or size 0)?
**Answer:** If `size == 0`, `cm_arena_alloc` treats `req = 1` so it returns a valid distinct non-NULL pointer. If `req` plus alignment padding doesn't fit in the current chunk, `cm_arena_alloc` allocates a new chunk of `max(arena->default_chunk_size, req + CM_ARENA_ALIGN)` bytes so large arrays (like big token lists or node tables) always succeed if RAM allows.

### Q14. What is `CmStrBuf` (`C/include/strbuf.h`), and how does its `failed` flag simplify error handling?
**Answer:** `CmStrBuf` is a growable heap NUL-terminated string builder (`data`, `len`, `cap`, `failed`) that doubles capacity on demand. Its `failed` flag is **sticky**: if any `cm_sb_append*` call hits integer overflow or OOM, `sb->failed` becomes `true` and all subsequent appends immediately return `false` without corrupting memory. Callers can append dozens of fragments and check `sb->failed` once at the end!

### Q15. How does `cm_sb_take(&sb)` transfer ownership safely?
**Answer:** `cm_sb_take` detaches the heap `data` pointer (or allocates `""` if nothing was appended yet), resets `sb` back to empty (`cm_sb_init`), and hands ownership to the caller, who is now responsible for calling `free()`. If `sb->failed` was set, `cm_sb_take` destroys `sb` and returns `NULL`.

### Q16. Why does `CmDiagList` (`C/src/diagnostics.c`) maintain its own internal `CmArena`?
**Answer:** Diagnostics often outlive the `CmSource` or temporary string buffers created when an error occurred. By `cm_arena_strdup`-ing every diagnostic's `path` and `message` into `diags->arena`, `CmDiagList` owns all its strings independently. Even if `cm_source_destroy(&src)` runs before printing errors, `cm_diags_print_stderr` still has valid pointers.

### Q17. Why are `*_destroy` functions written to be idempotent (safe to call on zero-initialized or already-destroyed structs)?
**Answer:** In C, functions with multiple error-exit paths (like `goto cleanup;` in `driver.c` and `studio_bridge.c`) become fragile if calling `destroy` twice crashes. Every `cm_*_destroy` checks for `NULL`, frees owned memory, and resets pointers/counts to `NULL`/`0`—making cleanup safe regardless of which stage failed.

### Q18. What happens in `cm_ast_dump` (`C/src/ast.c`) to prevent stack overflow on deeply nested ASTs?
**Answer:** Even though `cm_parse` limits nesting to `CM_MAX_NESTING = 128`, `cm_ast_dump` uses an explicit heap-allocated stack (`CmDumpStack`) rather than deep C recursion to serialize AST nodes iteratively.

### Q19. Why does `C/` use separate `CmArena` instances per stage (`CmTokenList`, `CmAstProgram`, `CmSemanticModel`, `CmIrModule`)?
**Answer:** Per-stage arenas give clean ownership boundaries: in `driver.c`, `--dump-tokens` only initializes and destroys `CmTokenList`; `--check` destroys `tokens` and `ast` after semantic analysis or keeps them cleanly scoped until `cleanup` without dangling cross-arena pointers (except `span.path`, which points to `src.path` kept alive across the pipeline, and strings copied into each stage's own arena).

---

## Section C: Frontend — Lexer, Parser & Symbol Tables (Q20–Q28)

### Q20. How does `cm_lex` (`C/src/lexer.c`) track 1-based lines and columns across LF, CRLF, and multi-line block comments?
**Answer:** `CmLexer` maintains `offset`, `line` (starts at 1), and `column` (starts at 1). `cm_lex_advance` scans byte-by-byte: `'\r\n'` counts as a single newline (`line++`, `column = 1`), `'\n'` increments `line` and resets `column = 1`, and other bytes increment `column`. Multi-line `/* ... */` comments advance through `cm_lex_advance`, so tokens *after* a comment keep exact physical coordinates and `at_line_start` state for directive rejection.

### Q21. Why does `cm_lex` reject `#include` or `#define` with `UNSUPPORTED_PREPROCESSING_DIRECTIVE`, and `\` at EOL with `UNSUPPORTED_LINE_SPLICING`?
**Answer:** C Minor has no C preprocessor (`cpp` is never invoked). When `#` appears at the first non-whitespace token on a line, `cm_lex` immediately flags `UNSUPPORTED_PREPROCESSING_DIRECTIVE`. Line splicing (`\\\n` or `\\\r\n`) is checked explicitly and rejected with `UNSUPPORTED_LINE_SPLICING` so multi-line macros or spliced tokens cannot sneak past line checks.

### Q22. How does `cm_parse` (`C/src/parser.c`) handle operator precedence and right-associative assignment?
**Answer:** `cm_parse` uses **precedence climbing** (`cm_parse_expr_min_prec`) for binary expressions:
- Precedence levels climb from `=` (lowest, right-associative: passes `prec` to RHS) through `||`, `&&`, `==`/`!=`, `<`/`<=`/`>`/`>=`, `+`/`-`, `*`/`/`/`%` (all left-associative: passes `prec + 1` to RHS).
- Unary `+`, `-`, `!` are parsed recursively in `cm_parse_unary` (right-associative).
- Every AST node receives a unique sequential `uint32_t id` (`0, 1, ..., node_count - 1`).

### Q23. How does parser error recovery work without hanging in an infinite loop?
**Answer:** When a syntax error occurs at top level, `cm_parser_recover_external` consumes tokens until it reaches a plausible synchronization boundary (such as a `}` or a top-level `int`/`void` followed by an identifier), always advancing at least one token if stuck, and caps total reported syntax errors at `CM_MAX_SYNTAX_ERRORS = 8`.

### Q24. What are `CmScope` and `CmSymbol` in `C/include/symbols.h`, and how is lexical shadowing implemented?
**Answer:** Each `CmScope` (`CM_SCOPE_FILE`, `CM_SCOPE_PROTOTYPE`, `CM_SCOPE_FUNCTION`, `CM_SCOPE_BLOCK`) has a `parent` pointer (`S1 -> S0`, `S5 -> S4 -> S3 -> S0`) and a dynamic array of `CmSymbol *bindings`.
- Declaration checks only the **current** scope for duplicates (so `int sum = 99;` in an inner block `S7` can legally shadow `int sum = 0;` in `S3`, receiving a distinct `CmSymbol->identity` `#13` vs `#10`).
- Name lookup walks `scope`, then `scope->parent`, up to `S0` (file scope), returning the nearest matching `CmSymbol *`.

### Q25. Explain the `O(1)` lookup tables in `CmSemanticModel` (`node->id` indexing). Why is this design so clean in C?
**Answer:** Instead of building a hash table keyed by `CmAstNode *` pointers (which would require hashing, collision handling, and freeing bucket nodes), `cm_parse` numbers all AST nodes `0 .. node_count - 1`. `CmSemanticModel` allocates four flat arena arrays of length `node_count`:
- `expr_info[node->id]` (`CmExprInfo`: `present`, `category`, `modifiable_lvalue`, `symbol`)
- `decl_symbol[node->id]` (`CmSymbol *` for function/param/local declarations)
- `ref_by_node[node->id]` (`CmReference *` for identifier/call references)
- `jump_target[node->id]` (`CmAstNode *` enclosing `while`/`for` node for `break`/`continue`)
Any downstream pass (like `ir_generator.c`) reads `model->expr_info[node->id]` in a single `O(1)` array index!

### Q26. Why does `(x) = 4` work in C Minor, while `(x + 1) = 4` fails with `TYPE_ERROR`?
**Answer:** In `cm_analyze_expr`, `CM_AST_GROUP` (`(expr)`) forwards `modifiable_lvalue` from its inner expression when the inner expression is a variable (`CM_AST_NAME` resolving to a parameter or local). `(x + 1)` has `modifiable_lvalue = false`, so assigning to it fails semantic validation.

### Q27. How does `cm_analyze` verify prototypes vs definitions and declaration-before-use?
**Answer:** Functions are analyzed in source order in file scope `S0`. A prototype adds a `CM_SYM_FUNCTION` entry with `signature = {result, arity}` and `definition = NULL`. Later declarations with the same name must match both return `result` and `arity`, and at most one definition is allowed. Calls look up the symbol in enclosing scopes—if `sym` wasn't declared earlier (like `later()` called before its prototype), lookup fails with `NAME_ERROR` (`function 'later' is not declared before use`). At EOF, `cm_analyze` checks every function symbol has `definition != NULL` and `main` has signature `int (void)`.

### Q28. How does `cm_analyze` check that every `int` function returns a value?
**Answer:** Per the SRS profile, every `int` function definition's body block must end with a top-level `return <int-expr>;` statement (checked on the final item of the function body in `semantics.c`, emitting `RETURN_ERROR` if missing). `void` functions may omit a trailing `return;` or use bare `return;`.

---

## Section D: Student IR, Control Flow, Validator & LLVM Backend (Q29–Q38)

### Q29. Why do we have an independent three-address Student IR (`CmIrModule`) instead of emitting LLVM IR straight from the AST?
**Answer:** Two reasons: (1) SRS `CM-IR-001` requires an independently inspectable student IR distinct from AST and backend IL; (2) separating control-flow lowering, left-to-right operand capture, and dominance validation into `CmIrModule` lets us verify CFG invariants independently (`cm_ir_validate`) and makes the LLVM backend (`cm_llvm_emit`) a clean 1-to-1 instruction translator.

### Q30. How does `cm_ir_generate` guarantee left-to-right operand evaluation in `x + (x = 4)` or `combine(x, x = 3)`?
**Answer:** `cm_gen_value` evaluates the left operand `x` first, emitting `t1 = read v7` (capturing `1` into SSA-like temporary `t1`). Only *after* `t1` is produced does it evaluate `(x = 4)`, emitting `write v7, 4` and yielding `4`. Finally `t2 = t1 + 4` computes `1 + 4 = 5`. Because `t1` holds a snapshot value rather than re-reading slot `v7`, the right-hand mutation cannot corrupt the already-evaluated left operand!

### Q31. What are negative "merge slots" (`merge1`, `merge2`, `identity < 0`) and why are they used for `&&` and `||`?
**Answer:** Short-circuit logical operators evaluate along two CFG paths before joining:
- For `a && b`: evaluate `a`; `branch a ? logic.rhs : logic.skip`.
  - `logic.rhs`: evaluate `b`, normalize with `tN = truth b` (producing `0` or `1`), `write merge1, tN`, `jump logic.join`.
  - `logic.skip`: `write merge1, 0`, `jump logic.join`.
  - `logic.join`: `tM = read merge1`.
Using a dedicated negative slot ID (`-1`, `-2`, ...) avoids needing SSA `phi` nodes in student IR while cleanly separating compiler-generated merge storage from positive user symbol IDs (`v1`, `v2`, ...).

### Q32. How do `while` and `for` differ for `continue` and `break` in `cm_gen_loop`?
**Answer:** Both push `(continue_block, exit_block)` onto `fb->loops` (or pass them via `CmLoopFrame`).
- In `while (cond) body`: `continue` jumps to `while.cond` (re-testing `cond`); `break` jumps to `while.exit`.
- In `for (init; cond; update) body`: `continue` jumps to `for.update` (if `update != NULL`, which then jumps to `for.cond`), or directly to `for.cond` if `update` is omitted; `break` jumps to `for.exit`.

### Q33. What does `cm_ir_validate` (`C/src/ir_validator.c`) check, and how does dominance checking work?
**Answer:** `cm_ir_validate` checks:
1. Unique non-zero slot IDs (`> 0` for params/locals, `< 0` for merges) and matching parameter slot declarations.
2. Unique block labels, valid `entry` block, every block terminated, and all `jump`/`branch` targets exist.
3. Every `temp_id` (`t1`, `t2`, ...) is defined **at most once** across the function, and every use of `tK` is **dominated** by `tK`'s definition (computed via reverse-postorder iterative Cooper-Harvey-Kennedy dominator tree `cm_fn_compute_dominance`—and if in the same block, defined at an earlier instruction index!).
4. Every `read mergeK` occurs only after `mergeK` is definitely written along all incoming paths from `entry` (`cm_fn_check_merge_read`).
5. Calls match a real function ID and parameter arity, and returns match `int` vs `void`.

### Q34. Why does `C/src/ir_validator.c` write custom hash maps (`CmIdPtrMap`, `CmStrIdxMap`, `CmTempDefMap`, `CmPairSet`)?
**Answer:** C17 has no standard-library hash map (`std::unordered_map` or Python `dict`). Writing small open-addressed hash tables keeps IR validation `O(N)` on large functions (like the 32 KiB / 5,200-token boundary file) instead of `O(N^2)` linear scans.

### Q35. How does `C/src/llvm_backend.c` map student IR slots and functions to LLVM IR?
**Answer:**
- `main` -> `define i32 @main()`. Other functions -> `define internal <ty> @cm.fn.<id>(...)` so helper names like `read`, `write`, `abs`, or `exit` can never collide with libc symbols!
- In the entry block (`entry.0`), every slot in `fn->slots` emits `%slot.<id> = alloca i32, align 4` (or `%merge.<id> = alloca i32, align 4`), and parameters store `%arg.<id>` into `%slot.<id>`.
- `READ`/`WRITE` become `load`/`store`.

### Q36. Why does `llvm_backend.c` emit `zext i1 %pred.N to i32` after `icmp`, and then `icmp ne i32 %tN, 0` before `br`?
**Answer:** In C Minor IR, comparisons (`<`, `==`, `!`, `truth`) produce a 32-bit `int` (`0` or `1`) that can be stored in variables (`int c = a < b;`) or added (`(a < b) + 1`). LLVM's `icmp` produces a 1-bit `i1`, so `zext i1 ... to i32` widens it to `i32`. Conversely, LLVM's `br i1` requires `i1`, so `cm_llvm_emit_term` emits `icmp ne i32 <cond>, 0` right before `br i1`.

### Q37. Why does `cm_llvm_emit` emit `source_filename = "cminor"` instead of the input file path?
**Answer:** Putting an arbitrary path (like `/tmp/cminor-xyz/case.cm`) into `source_filename` causes `llc` to embed that temporary path in `.file` directives in assembly, breaking byte-for-byte determinism across directories. Using `"cminor"` keeps generated `.ll` and `.s` reproducible.

### Q38. Why does `llvm_backend.c` emit the `entry` block first even if `fn->blocks` lists blocks in another order?
**Answer:** In LLVM IR, the **first** basic block of a function is always its implicit entry block, and `alloca` instructions belong in the entry block so they run once on function entry rather than growing the stack on every loop iteration. Explicitly emitting `entry` first guarantees valid LLVM IR regardless of block order.

---

## Section E: POSIX Toolchain, Driver & Verification (Q39–Q45)

### Q39. Why does `C/src/toolchain.c` use `fork()` + `execvp()` instead of `system()`?
**Answer:** `system()` invokes `/bin/sh -c "..."`, which introduces shell-injection vulnerabilities if a filename contains spaces, `$()`, `;`, or quotes, and adds an unnecessary shell process. `fork()` + `execvp(argv[0], argv)` passes each argument in a `NULL`-terminated `argv` array directly to the kernel, making filenames with spaces or shell metacharacters 100% safe.

### Q40. How does `cm_run_tool` tell the difference between "`llc` failed to execute (e.g., `ENOENT`)" and "`llc` ran and exited 127"?
**Answer:** Before `fork()`, `cm_run_tool` creates a third pipe `exec_pipe[2]` with `FD_CLOEXEC`. In the child, if `execvp()` succeeds, the kernel automatically closes `exec_pipe[1]` (EOF on read). If `execvp()` fails, the child writes `errno` into `exec_pipe[1]` and calls `_exit(127)`. The parent reads `exec_pipe[0]` and knows immediately whether `execvp` failed and why!

### Q41. How does `cm_run_tool` avoid pipe deadlocks and enforce the 15-second timeout (`CM_TOOL_TIMEOUT_SEC`)?
**Answer:** If a child prints > 64 KiB to stdout/stderr while the parent only calls `waitpid()`, the pipe buffer fills and both processes deadlock. `cm_run_tool` sets `out_pipe[0]` and `err_pipe[0]` to `O_NONBLOCK` and loops with `poll()` using `CLOCK_MONOTONIC` deadline calculations (`cm_remaining_ms`), draining both pipes continuously. If the deadline expires, it sends `SIGKILL` to the child and reports `BACKEND_ERROR`.

### Q42. How does `cm_emit_assembly` guarantee an existing destination `.s` file is never corrupted if `llc` or `as` fails?
**Answer:** It creates a private staging directory (`mkdtemp`) in the **same directory** as `dest_path`, runs `llc` to `<tmp>/output.s`, validates `main:` and `.globl main`, runs `as --64` to `<tmp>/verify.o` as preflight, and **only then** calls `rename(tmp_s, dest_path)`. POSIX `rename()` on the same filesystem atomically replaces the target; any earlier error deletes the staging folder and leaves any pre-existing `dest_path` untouched.

### Q43. What do AddressSanitizer (ASan), UndefinedBehaviorSanitizer (UBSan), and LeakSanitizer (LSan) catch in `make sanitize`?
**Answer:** Compiling with `BUILD=asan` (`-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined` and `ASAN_OPTIONS=detect_leaks=1`):
- **ASan:** Out-of-bounds heap/stack/global reads & writes, use-after-free, double-free.
- **UBSan:** Signed integer overflow in C compiler code, NULL pointer dereferences, misaligned accesses, out-of-range shifts.
- **LSan:** Any heap memory allocated with `malloc`/`calloc`/`realloc` not freed before exit.
All 8 test targets + `test_stress` pass with **0 errors and 0 leaks**.

### Q44. How does `C/studio/` work without duplicating any compiler code in Python?
**Answer:** `C/studio/pipeline.py` runs two standalone C17 binaries: `C/build/cminor-studio-inspect` (which links our C17 lexer/parser/semantics/IR/LLVM modules and prints structured JSON to stdout) and `C/build/cminorcc` (which emits assembly). Python only serves the local HTML/JS UI and runs `gcc` on SHA256-verified trusted examples. `test_zero_python_compiler_imports` proves `Python/compiler/` is never imported.

### Q45. What is the difference between `make verify` (now defaulting to `C/`) and `make python-verify`?
**Answer:** Root `Makefile` now routes `make build`, `make test`, `make verify`, `make demo`, and `make studio` to `C/` (our primary C17 compiler). `make python-verify` runs the preserved Python 3.12 v1.0 reference (`Python/`) so examiners can verify differential parity (`146/146` identical outcomes) side-by-side.
