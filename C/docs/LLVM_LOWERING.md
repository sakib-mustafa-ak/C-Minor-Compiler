# LLVM IR Lowering & Native Assembly Pipeline

`C/src/llvm_backend.c` translates a validated `CmIrModule` into textual LLVM IR (`x86_64-pc-linux-gnu`), and `C/src/toolchain.c` invokes `llc` and `as` safely to publish native assembly.

## Textual LLVM IR Emission (`cm_llvm_emit`)

- **Module Header:** Emits fixed `source_filename = "cminor"` and `target triple = "x86_64-pc-linux-gnu"` so identical source produces byte-for-byte deterministic assembly regardless of temporary directory names.
- **Function Linkage & Symbols:** `main` is exported as `define i32 @main()`. All other C Minor functions receive internal linkage keyed by semantic identity (`define internal i32 @cm.fn.<id>(...)` or `void`), avoiding collisions with libc or CRT startup symbols.
- **Entry-Block Storage:** Every parameter (`%slot.<id>`), local (`%slot.<id>`), and merge slot (`%merge.<id>`) is emitted as `alloca i32, align 4` in the entry block (never inside loops). Incoming `%arg.<id>` arguments are immediately stored into their `%slot.<id>`.
- **Operations & Predicates:**
  - `READ` / `WRITE` -> `load i32, ptr ..., align 4` / `store i32 ..., ptr ..., align 4`.
  - Arithmetic -> `add`, `sub`, `mul`, `sdiv`, `srem` on `i32`.
  - Unary `+ x` -> `add i32 0, x`; `- x` -> `sub i32 0, x`; `! x` -> `icmp eq i32 x, 0` + `zext i1 ... to i32`; `truth x` -> `icmp ne i32 x, 0` + `zext i1 ... to i32`.
  - Comparisons -> `icmp slt/sle/sgt/sge/eq/ne i32 ...` + `zext i1 ... to i32`.
  - Conditional `branch` -> `icmp ne i32 cond, 0` + `br i1 %pred.N, label %nonzero, label %zero`.

## Subprocess Toolchain & Atomic Publication (`C/src/toolchain.c`)

1. **Same-Filesystem Staging:** Creates a private temporary directory (`mkdtemp`) inside the destination parent directory so `rename()` is atomic.
2. **Safe Subprocess Execution (`cm_run_tool`):** Uses `fork()` + `execvp()` with explicit `argv` arrays (never shell strings), non-blocking stdout/stderr pipes, an `FD_CLOEXEC` exec-status pipe to report `execvp` `errno`, and a `poll()` loop enforcing `CM_TOOL_TIMEOUT_SEC` (`15` seconds via `CLOCK_MONOTONIC`, escalating to `SIGKILL`).
3. **LLVM `llc` & Preflight `as`:**
   - Runs `llc -O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm <tmp>/input.ll -o <tmp>/output.s`.
   - Verifies `<tmp>/output.s` is a non-empty regular file containing `main:` and a global `main` directive (`.globl main` / `globl main`).
   - Runs `as --64 <tmp>/output.s -o <tmp>/verify.o` as a preflight check.
4. **Atomic Replacement:** Only after `llc` and `as --64` succeed does `rename()` publish `<tmp>/output.s` to the destination path. Any failure cleans up staging artifacts and leaves pre-existing destination files intact.
