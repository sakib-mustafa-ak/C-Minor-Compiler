# Backend Review Checklist & Contribution Guide — Shahedul Islam Bijoy (`platinum-diode`)

**Scope:** Independent code walkthrough, verification, and genuine contribution guide for the C17 backend, middle-end IR, toolchain, CLI driver, and native execution pipeline in `/home/sakib/projects/c-minor-worktrees/contributions-platinum-diode` (branch `contributions/platinum-diode`).

**Baseline Status (Verified Before This Checklist):**
- `make -C C test` — **8/8 suites ALL PASSED** (`test_foundation`, `test_lexer`, `test_parser`, `test_semantics`, `test_ir`, `test_backend`, `test_cli`, `cminor-studio-inspect`).
- `make -C C sanitize` — **ALL PASSED** (`BUILD=asan` with `-fsanitize=address,undefined` and `ASAN_OPTIONS=detect_leaks=1` across all 8 suites plus `test_stress`, 0 errors, 0 leaks).

---

## Section 1 — Independent Backend Review Checklist

Trace each invariant directly in the source lines below, reproduce the outputs in WSL, and be ready to explain **why** each mechanism exists during the team walkthrough and viva.

### 1.1 IR Generation (`C/include/ir.h`, `C/src/ir.c`, `C/src/ir_generator.c`)

- **Source & Header Pointers:**
  - Data model: `CmIrOperand` (`C/include/ir.h:14-20`), `CmIrSlot` (`C/include/ir.h:28-32`), `CmIrInst` (`C/include/ir.h:63-93`), `CmIrTerm` (`C/include/ir.h:101-117`), `CmIrBlock` (`C/include/ir.h:119-126`), `CmIrFunction` (`C/include/ir.h:128-142`).
  - Textual IR dump: `cm_ir_append_slot` (`C/src/ir.c:70-76`), `cm_ir_dump_inst` (`C/src/ir.c:88-183`), `cm_ir_dump_term` (`C/src/ir.c:185-232`), `cm_ir_dump` (`C/src/ir.c:234-320`).
  - Iterative expression & CFG lowering: `cm_fb_new_block` (`C/src/ir_generator.c:194-213`), `cm_fb_add_storage` (`C/src/ir_generator.c:324-338`), `cm_gen_logical_start` (`C/src/ir_generator.c:434-479`), `cm_gen_expr` (`C/src/ir_generator.c:481-780`), `cm_gen_if` (`C/src/ir_generator.c:819-869`), `cm_gen_loop` (`C/src/ir_generator.c:871-960`), `cm_gen_stmt` (`C/src/ir_generator.c:962-1030`), `cm_gen_function` (`C/src/ir_generator.c:1032-1190`), `cm_ir_generate` (`C/src/ir_generator.c:1192-1268`).
- **Invariants to Trace & Explain Personally:**
  1. **Left-to-right operand capture:** In `CM_WORK_VISIT` for non-logical binary ops (`C/src/ir_generator.c:547-553`), `right` is pushed to the explicit `ctx->work` LIFO stack *before* `left` so `left` pops and evaluates first; for calls (`C/src/ir_generator.c:567-571`), arguments are pushed in reverse order for the same reason. Explain how `x + (x = 4)` emits `t1 = read v7` before `write v7, 4`.
  2. **Non-recursive expression lowering:** Explain how `cm_gen_expr` (`C/src/ir_generator.c:481-780`) uses `ctx->work` (`CM_WORK_VISIT`, `CM_WORK_UNARY`, `CM_WORK_BINARY`, `CM_WORK_ASSIGN`, `CM_WORK_CALL`, `CM_WORK_LOGICAL`, `CM_WORK_MERGE`) and `ctx->values` so 2,600+ chained operations (`C/tests/ir/test_ir.c:471-496`) cannot overflow the C call stack. Also trace why `CM_WORK_ASSIGN` (`C/src/ir_generator.c:634-656`) peeks rather than pops the RHS value.
  3. **Short-circuit merge slots & `truth` normalization:** Trace `cm_gen_logical_start` (`C/src/ir_generator.c:434-479`) and `CM_WORK_MERGE` (`C/src/ir_generator.c:725-771`): why `&&` and `||` allocate negative `merge` slot identities (`fb->next_merge--` starting at `-1`), write `0` or `1` in `logic.skip`, apply `CM_IR_UNOP_TRUTH` to the RHS in `logic.rhs`, and read `mergeK` in `logic.join`.
  4. **Loop jump targets & dead-block pruning:** Trace `cm_gen_loop` (`C/src/ir_generator.c:871-960`) and `CM_AST_JUMP` (`C/src/ir_generator.c:1003-1014`) showing why `while` `continue` targets `while.cond` while `for` `continue` targets `for.update` (`C/src/ir_generator.c:896-902`). Then trace `cm_gen_function` (`C/src/ir_generator.c:1069-1114`): implicit `return` on open `void` ends and entry-rooted BFS pruning of unreachable blocks (e.g., dead code after exhaustive `if/else return`).
- **WSL Reproduction Commands:**
  ```bash
  cd /home/sakib/projects/c-minor-worktrees/contributions-platinum-diode
  make -C C build
  ./C/build/cminorcc --dump-ir C/examples/showcase.cm
  make -C C test-ir
  ```

### 1.2 IR Validation (`C/include/ir_validator.h`, `C/src/ir_validator.c`)

- **Source & Header Pointers:**
  - Public entry point & module checks: `cm_ir_validate` (`C/src/ir_validator.c:1086-1169`).
  - Slot & parameter checks: `cm_fn_check_slots` (`C/src/ir_validator.c:461-521`).
  - CFG, predecessor CSR & reverse postorder: `cm_fn_check_cfg` (`C/src/ir_validator.c:523-713`).
  - Iterative dominator tree & Euler-tour intervals: `cm_dom_meet` (`C/src/ir_validator.c:715-724`), `cm_fn_compute_dominance` (`C/src/ir_validator.c:726-818`), `cm_fn_dominates` (`C/src/ir_validator.c:820-823`).
  - Instruction, temporary & merge-slot checks: `cm_fn_register_inst` (`C/src/ir_validator.c:825-919`), `cm_fn_check_operand` (`C/src/ir_validator.c:921-951`), `cm_fn_check_merge_read` (`C/src/ir_validator.c:953-996`), `cm_validate_function` (`C/src/ir_validator.c:998-1084`).
- **Invariants to Trace & Explain Personally:**
  1. **Module & identity uniqueness:** Trace `cm_ir_validate` (`C/src/ir_validator.c:1102-1156`) and `cm_fn_check_slots` (`C/src/ir_validator.c:466-518`): why function identities and positive variable/parameter slot identities share `ctx->global_identities` (preventing reused declaration IDs across functions), why `CM_IR_SLOT_MERGE` must be `< 0`, and why `int main(void)` is mandatory.
  2. **CFG structural rules & RPO:** Trace `cm_fn_check_cfg` (`C/src/ir_validator.c:532-713`): why branches to `entry_idx` are forbidden (`C/src/ir_validator.c:575-578, 594-597`), how predecessor lists are packed into CSR arrays (`pred_offset`, `pred_list`), and how `po_count != nblocks` (`C/src/ir_validator.c:699-703`) rejects any unreachable block.
  3. **Cooper–Harvey–Kennedy dominance & `O(1)` interval query:** Trace `cm_fn_compute_dominance` (`C/src/ir_validator.c:745-817`) and `cm_fn_check_operand` (`C/src/ir_validator.c:930-947`): why cross-block temporary uses check `entered[def] <= entered[use] < exited[def]`, while same-block uses require `def->inst_idx < inst_idx`.
  4. **Merge-slot path initialization:** Trace `cm_fn_check_merge_read` (`C/src/ir_validator.c:953-996`): why a reverse BFS from the reading block stops at predecessors in `fv->merge_writes` and fails immediately if `entry_idx` is reached without an intervening write.
- **WSL Reproduction Commands:**
  ```bash
  cd /home/sakib/projects/c-minor-worktrees/contributions-platinum-diode
  make -C C test-ir
  ASAN_OPTIONS=detect_leaks=1 make -C C BUILD=asan test-ir test-stress
  ```

### 1.3 LLVM Lowering (`C/include/llvm_backend.h`, `C/src/llvm_backend.c`)

- **Source & Header Pointers:**
  - Module header & entry point: `cm_llvm_emit` (`C/src/llvm_backend.c:468-495`).
  - Function naming, linkage & block ordering: `cm_llvm_append_global_name` (`C/src/llvm_backend.c:73-78`), `cm_llvm_append_slot` (`C/src/llvm_backend.c:80-89`), `cm_llvm_emit_function` (`C/src/llvm_backend.c:390-466`).
  - Entry-block `alloca`s & parameter stores: `cm_llvm_emit_block` (`C/src/llvm_backend.c:335-388`, specifically `352-378`).
  - Instruction, comparison & terminator lowering: `cm_llvm_emit_cmp` (`C/src/llvm_backend.c:101-147`), `cm_llvm_emit_inst` (`C/src/llvm_backend.c:149-281`), `cm_llvm_emit_term` (`C/src/llvm_backend.c:283-333`).
- **Invariants to Trace & Explain Personally:**
  1. **Isolation from frontend AST/semantics:** Verify `C/src/llvm_backend.c:1` includes only `llvm_backend.h` (`CmIrModule` input) — zero parser, AST, or semantic headers.
  2. **Determinism & symbol collision avoidance:** Explain why `source_filename = "cminor"` and `target triple = "x86_64-pc-linux-gnu"` (`C/src/llvm_backend.c:479-480`) eliminate temp-path `.file` differences, and why only `main` is emitted as `@main` with external linkage while every helper is `internal @cm.fn.<id>` (`C/src/llvm_backend.c:73-78, 416-418`), preventing collisions with libc/CRT symbols such as `puts`, `exit`, or `_start`.
  3. **Entry-block `alloca` discipline:** Explain why `cm_llvm_emit_function` (`C/src/llvm_backend.c:441-463`) emits `fn->entry` first even when `fn->blocks` is reordered, and why `cm_llvm_emit_block` (`C/src/llvm_backend.c:352-378`) places all `%slot.<id>` and `%merge.<mag>` `alloca i32, align 4` instructions and incoming `%arg.<id>` stores strictly in the entry block.
  4. **`i1` vs `i32` width bridge:** Trace `cm_llvm_emit_cmp` (`C/src/llvm_backend.c:101-147`), `CM_IR_UNOP_NOT` / `CM_IR_UNOP_TRUTH` (`C/src/llvm_backend.c:200-206`), signed predicates `slt/sle/sgt/sge/eq/ne` (`C/src/llvm_backend.c:45-62`), and `CM_IR_TERM_BRANCH` (`C/src/llvm_backend.c:298-312` emitting `icmp ne i32 <cond>, 0` before `br i1`).
- **WSL Reproduction Commands:**
  ```bash
  cd /home/sakib/projects/c-minor-worktrees/contributions-platinum-diode
  make -C C build
  ./C/build/cminorcc --emit-backend-ir C/examples/showcase.cm
  make -C C test-backend
  ```

### 1.4 Compiler Driver & Safe Toolchain (`C/src/main.c`, `C/src/driver.c`, `C/src/toolchain.c`)

- **Source & Header Pointers:**
  - Entry & CLI parsing: `main` (`C/src/main.c:3-5`), `cm_driver_main` (`C/src/driver.c:532-659`), `cm_execute_pipeline` (`C/src/driver.c:341-503`), `cm_paths_refer_same` (`C/src/driver.c:213-242`), `cm_print_capabilities` (`C/src/driver.c:280-324`).
  - Safe subprocess execution: `cm_run_tool` (`C/src/toolchain.c:210-417`), `cm_move_above_stdio` (`C/src/toolchain.c:148-158`), `cm_drain_fd` (`C/src/toolchain.c:160-181`), `cm_remaining_ms` (`C/src/toolchain.c:183-201`).
  - Staging, validation & atomic publication: `cm_build_temp_dir` (`C/src/toolchain.c:456-496`), `cm_read_and_validate_assembly` (`C/src/toolchain.c:585-656`), `cm_llvm_version` (`C/src/toolchain.c:658-735`), `cm_write_text_atomic` (`C/src/toolchain.c:737-777`), `cm_emit_assembly` (`C/src/toolchain.c:779-886`).
- **Invariants to Trace & Explain Personally:**
  1. **Zero shell invocation & `execvp` error reporting:** Trace `cm_run_tool` (`C/src/toolchain.c:210-417`): `fork()` + `execvp(argv[0], argv)` with `FD_CLOEXEC` `exec_pipe[2]` so the parent distinguishes `execvp` failure (`ENOENT`) from non-zero tool exit (`_exit(127)`), plus non-blocking `poll()` over `out_pipe`/`err_pipe` bounded by `CLOCK_MONOTONIC` (`CM_TOOL_TIMEOUT_SEC = 15`, escalating to `SIGKILL` at line `357`).
  2. **Pinned LLVM invocation & preflight:** Trace `cm_emit_assembly` (`C/src/toolchain.c:825-873`): `llc -O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm`, regular-file + `main:` + `.globl main` validation (`C/src/toolchain.c:521-656`), `as --64` preflight to `verify.o`, and `rename()` only after both succeed.
  3. **Atomic destination preservation & CLI exit contract:** Trace `cm_build_temp_dir` (`C/src/toolchain.c:456-496` creating `.cminorcc-XXXXXX` in the destination parent directory so `rename()` is same-filesystem atomic, and prefixing `./` when `dest_path[0] == '-'` at line `474`) and `cm_driver_main` (`C/src/driver.c:532-659` enforcing mutually exclusive modes, exit `2` for `COMMAND_ERROR`, exit `1` for compiler/tool/I/O errors, and `cm_paths_refer_same` preventing overwriting the source file).
- **WSL Reproduction Commands:**
  ```bash
  cd /home/sakib/projects/c-minor-worktrees/contributions-platinum-diode
  make -C C build
  ./C/build/cminorcc --capabilities
  ./C/build/cminorcc --version
  ldd ./C/build/cminorcc
  make -C C test-cli
  ```

### 1.5 Native Execution & End-to-End Verification

- **Verification Pointers:**
  - Unit native execution harnesses: `compile_ir_and_exec` (`C/tests/ir/test_ir.c:168-229`), `compile_and_run_module` (`C/tests/backend/test_backend.c:243-319`), `compile_and_exec_native` (`C/tests/cli/test_cli.c:728-763`).
  - Acceptance & showcase scripts: `C/tests/acceptance/run_acceptance.py` (59 positive native ELF + 59 negative = 118 cases), `C/scripts/capture_showcase.py:24-122` (`cminorcc` -> `gcc -c` -> `gcc -no-pie` -> `./executable` + `file` + `readelf -h -s -d`), `C/tests/differential/run_differential.py` (146 parity checks vs `Python/`).
- **Invariants to Trace & Explain Personally:**
  1. **GCC receives only `.s` / `.o`:** Verify in `C/tests/cli/test_cli.c:742-756`, `C/tests/backend/test_backend.c:297-301`, and `C/scripts/capture_showcase.py:26-29` that `gcc` is invoked strictly as assembler/linker (`gcc -c <file>.s -o <file>.o`, `gcc -no-pie <file>.o -o <exe>`), never on `.cm` source.
  2. **System V AMD64 ABI & signed semantics:** Trace `test_six_params_and_void_function` (`C/tests/backend/test_backend.c:541-620`) and `C/tests/acceptance/run_acceptance.py:180-208` (6 integer arguments, ABI symbol collision avoidance, signed `/`, `%`, and derived `INT_MIN`).
- **WSL Reproduction Commands:**
  ```bash
  cd /home/sakib/projects/c-minor-worktrees/contributions-platinum-diode
  make -C C acceptance
  make -C C demo
  make -C C verify
  ```

---

## Section 2 — Genuine Contribution Opportunities

Every item below was verified directly in the current codebase (`contributions/platinum-diode`). None are speculative; pick cohesive, well-tested improvements that fit cleanly into `C/tests/`, `C/docs/`, or defensive hardening in `C/src/`.

### 2.1 Additional Edge-Case Tests Worth Adding

1. **`C/tests/ir/test_ir.c` (`test_malformed_ir_rejection` at `498-875` and `test_control_flow_and_unreachable_pruning` at `400-469`):**
   - **Currently untested validator rejections (`C/src/ir_validator.c`):**
     - Duplicate block labels in a single function (`C/src/ir_validator.c:545-548`).
     - Unknown jump/branch target label (`C/src/ir_validator.c:570-574, 588-593`) and `CM_IR_TERM_BRANCH` targeting `entry` (`C/src/ir_validator.c:594-597`; currently only `CM_IR_TERM_JUMP` to `entry` is tested at `C/tests/ir/test_ir.c:619-626`).
     - Negative `LOCAL`/`PARAM` slot identity (`C/src/ir_validator.c:472`), duplicate slot identity within one function (`C/src/ir_validator.c:481-484`), duplicate parameter ID in `fn->parameters` (`C/src/ir_validator.c:512-517`), and `param_count` disagreeing with `CM_IR_SLOT_PARAM` count (`C/src/ir_validator.c:500-503`).
     - Unknown callee `#id` in `CM_IR_INST_CALL` (`C/src/ir_validator.c:880-883`), discarded `int` call (`has_result == false` when callee returns `CM_CAT_INT` at `C/src/ir_validator.c:889-892`), and invalid `t0` definition/use (`C/src/ir_validator.c:904-907, 931-934`).
   - **Currently untested IR generation edge cases:**
     - `for (;;)` loop whose body always `return`s (followed by a dummy top-level `return`), verifying `cm_gen_function` BFS pruning (`C/src/ir_generator.c:1079-1114`) strips both `for.update` and `for.end`.
     - Chained logical expressions inside `while`/`for` conditions (e.g., `while ((a && b) || (c && d))`), verifying `merge` slot reads/writes inside loop CFG cycles pass `cm_fn_check_merge_read` (`C/src/ir_validator.c:953-996`).

2. **`C/tests/backend/test_backend.c` (`test_signed_comparisons` / `test_error_handling` at `389-440`, `716-831`):**
   - **Boundary constants (`INT32_MIN` / `INT32_MAX`):** `C/tests/backend/test_backend.c:10` includes `<limits.h>`, yet neither `INT_MIN`/`INT32_MIN` (`-2147483648`) nor `INT_MAX` is exercised in `test_signed_comparisons` or `test_arithmetic_and_entry_order` (verified absent across `test_backend.c`, `test_ir.c`, `test_cli.c`). Adding signed comparisons and unary `+`/`-` with `INT32_MIN` and `INT32_MAX` directly tests `cm_llvm_emit_cmp` (`slt`/`sgt`) and `cm_llvm_append_operand` formatting (`C/src/llvm_backend.c:93-94`).
   - **Branch truthiness on negative/non-1 `i32`:** Add a `CM_IR_TERM_BRANCH` test on `-42` and `7` to verify `icmp ne i32 <cond>, 0` (`C/src/llvm_backend.c:303-309`) treats all nonzero values as true.
   - **Untested negative error paths in `test_error_handling` (`C/tests/backend/test_backend.c:716-831`):**
     - `CM_IR_TERM_JUMP` / `CM_IR_TERM_BRANCH` with empty `""` or `NULL` target (`C/src/llvm_backend.c:292-302`).
     - `CM_IR_TERM_RETURN` with `has_value == false` in a `CM_CAT_INT` function (`C/src/llvm_backend.c:320-322`).
     - Invalid `CmIrUnaryOp` / `CmIrBinaryOp` / `CmIrOperandKind` / `CmCategory` values (`C/src/llvm_backend.c:98, 207, 235, 401-403`).

3. **`C/tests/cli/test_cli.c` (`test_backend_failures_preserve_destination` & `test_command_misuse_and_unusual_filenames` at `449-687`):**
   - **Subprocess signal termination (`WIFSIGNALED`):** `C/tests/cli/test_cli.c:482-505` tests non-zero exit and invalid assembly from stub `llc`, but never tests a tool killed by a signal (e.g., stub `llc` running `kill -9 $$`), which exercises `C/src/toolchain.c:410-414` (`"terminated by signal"`).
   - **Leading-dash subdirectory output (`-o -dir/out.s`):** `C/tests/cli/test_cli.c:674-685` tests `-- -dash.cm` (which hits the `last_slash == NULL` branch in `C/src/toolchain.c:459-463`), leaving the `dest_path[0] == '-'` `./` prefix branch in `C/src/toolchain.c:474-476` untested.
   - **Missing CLI misuse & preservation checks:**
     - Empty `-o ""` (`C/src/driver.c:634-636`) and single-dash source `"-"` (`C/src/driver.c:552, 626-628`) are not in `bad_cmds` (`C/tests/cli/test_cli.c:624-646`).
     - Hidden dotfile path `"sub/.cm"` (`C/src/driver.c:108-114`; currently only `".cm"` is tested at `C/tests/cli/test_cli.c:629`).
     - `--emit-backend-ir -o existing.ll` preserving `existing.ll` when compilation fails (`C/tests/cli/test_cli.c:526-560` only checks `.s` preservation), and successful compilation atomically replacing a pre-existing `.s` file.

### 2.2 Concrete Documentation Improvements

1. **`C/docs/ARCHITECTURE.md:17-22` (Stale Stage Status Table):**
   - Lines `17-22` still list stages `C2`–`C7` (Lexer, Parser, Semantics, IR, LLVM Lowering, Toolchain & CLI Driver) as `Planned (NOT_STARTED)`, even though all stages are implemented and passing. Updating that table to reflect current status and cross-referencing `C/docs/TESTING.md` eliminates a visible contradiction.
2. **`C/docs/LLVM_LOWERING.md:23` (Exact Assembly Export Check):**
   - Line `23` states the toolchain checks for `(.globl main / globl main)`, whereas `cm_line_matches_main_export` (`C/src/toolchain.c:532-556`) strictly matches `.globl` followed by whitespace and `main`. Aligning line `23` with the exact `.globl main` check (and noting `main:` at column 0) makes the spec accurate.
3. **`C/docs/IR_REFERENCE.md:29-34` & `C/docs/CLI.md:21-31` (Edge-Case Notes & Cross-References):**
   - In `C/docs/IR_REFERENCE.md`, add a short concrete snippet comparing `--dump-ir` output against `--emit-backend-ir` output for `0 && (x = 1)` (illustrating `logic.rhs`, `logic.skip`, `logic.join`, and `truth`) plus a note on how `cm_gen_function` (`C/src/ir_generator.c:1079-1114`) prunes unreachable blocks before `cm_ir_validate` runs.
   - In `C/docs/CLI.md:21-31`, clarify the exact behavior of repeated `-o` / `--backend` options (currently last-wins in `C/src/driver.c:565-596`) and link directly to `C/docs/LLVM_LOWERING.md` for `llc`/`as` staging details.

### 2.3 Subtle Edge-Case Gaps & Defensive Hardening Opportunities (`C/src/`)

These are genuine, localized observations in the existing C17 code (none break normal valid/invalid `.cm` inputs today, because `ir_generator.c` and `llc` produce well-formed structures, so treat them as defensive hardening targets):

1. **`C/src/ir_validator.c:471` (Empty `slot->name` string):**
   - `cm_fn_check_slots` checks `!slot->name` (`NULL`), whereas `cm_ir_validate` (`C/src/ir_validator.c:1104`) and `cm_fn_check_cfg` (`C/src/ir_validator.c:534`) check both `NULL` and `[0] == '\0'`. A hand-built `CmIrSlot` with `name = ""` passes validation and prints `local v2 :int` in `cm_ir_dump` (`C/src/ir.c:285-287`).
2. **`C/src/llvm_backend.c:440-453` & `C/src/llvm_backend.c:238-278` (Standalone `cm_llvm_emit` defense without prior `cm_ir_validate`):**
   - `cm_llvm_emit_function` (`C/src/llvm_backend.c:441-453`) loops over all blocks matching `fn->entry` and only rejects `entry_count == 0u`; if called directly on an unvalidated IR module with duplicate `"entry"` blocks, it emits duplicate `entry:` blocks instead of failing on `entry_count > 1u`.
   - `cm_llvm_emit_inst` (`C/src/llvm_backend.c:238-251`) verifies `callee != NULL` and `void` call result rules, but does not re-check `inst->as.call.arg_count == callee->param_count` when called outside `cm_ir_validate`.
3. **`C/src/toolchain.c:285-290` (`clock_gettime` fallback in `cm_run_tool`) & `C/src/toolchain.c:521-556` (assembly line matching):**
   - At `C/src/toolchain.c:286-290`, if `clock_gettime(CLOCK_MONOTONIC, &deadline)` ever failed, `deadline.tv_sec` is reset to `0 + CM_TOOL_TIMEOUT_SEC` (`15`), which is smaller than real uptime and causes `cm_remaining_ms` (`C/src/toolchain.c:183-201`) to report immediate timeout instead of failing cleanly with an error.
   - At `C/src/toolchain.c:521-556`, `cm_line_matches_main_label` requires `main:` at column 0 (`memcmp(line, "main:", 5u)`) without skipping leading horizontal whitespace, and neither matcher trims a trailing `\r` (fine for Linux `llc` 18.1.3 output, worth noting if generalizing).
4. **`C/src/driver.c:213-242` (`cm_paths_refer_same` error propagation) & `C/src/driver.c:565-596` (duplicate `-o`/`--backend` flags):**
   - In `C/src/driver.c:235`, if `cm_realpath_like` fails (e.g., OOM or `realpath(".", NULL)` failure), `cm_paths_refer_same` silently returns `false` instead of propagating failure.
   - In `C/src/driver.c:565-596`, passing `-o first.s -o second.s` silently overwrites `output_path` rather than either rejecting duplicate `-o` or explicitly documenting last-wins semantics.

---

## Section 3 — Authorized Contribution & Push Workflow for Bijoy

All backend improvements, tests, and documentation updates by Shahedul Islam Bijoy (`platinum-diode`) MUST follow this isolated worktree and verification workflow:

1. **Worktree & Branch (Do NOT touch `main`, `v1.0`, `migration/c17-compiler`, `Python/`, or `/home/sakib/projects/C-Minor-Compiler`):**
   ```bash
   cd /home/sakib/projects/c-minor-worktrees/contributions-platinum-diode
   git status -sb   # must show ## contributions/platinum-diode
   ```

2. **Per-Command Git Identity Rule (Use ONLY Bijoy's identity on Bijoy's own reviewed commits; NEVER rewrite existing history):**
   ```bash
   git add <your-reviewed-files>
   git -c user.name="Shahedul Islam Bijoy" -c user.email="295977058+platinum-diode@users.noreply.github.com" commit -m "<descriptive message>"
   ```

3. **Mandatory Verification Gate Before Any Push:**
   Run all three C17 verification targets in WSL and confirm zero `C/build/` leftovers or untracked artifacts before requesting `@verifier` review:
   ```bash
   make -C C test
   make -C C sanitize
   make -C C verify
   make -C C clean
   git status -sb
   ```
   Wait for an independent `@verifier` `PASS` on your commits before running:
   ```bash
   git push -u origin contributions/platinum-diode
   ```
