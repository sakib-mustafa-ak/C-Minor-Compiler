# LLVM lowering and native assembly

[llvm_backend.py](../compiler/llvm_backend.py) accepts the structured module validated by [ir_validator.py](../compiler/ir_validator.py). It emits textual LLVM IR for `x86_64-pc-linux-gnu` with the System V AMD64 ABI. [toolchain.py](../compiler/toolchain.py) invokes the installed LLVM 18.1.3 backend. This release differs from the SRS reference release and is permitted under EXT-004 when compatibility is demonstrated. The compiler-generated showcase and the native case report record that verification.

## Value and control-flow mapping

- Each C Minor int is an LLVM `i32`. An IR constant is printed directly, and an IR temporary becomes a named LLVM register.
- The emitter places an `alloca i32` for every parameter, local and logical merge slot in function entry. It stores each incoming argument into its resolved parameter slot. Student reads and writes use `load` and `store` with alignment 4. No fixed storage is allocated inside loop bodies.
- Source functions other than `main` receive internal symbols keyed by declaration identity. This avoids collisions with startup symbols and system library functions. `main` is exported as `define i32 @main()`. Calls use already-resolved function IDs and the callee's signature.
- Arithmetic maps to signed-width operations. Division and remainder use `sdiv` and `srem`. Relational operations use signed `icmp` predicates. Comparison, negation of truth and normalization produce an `i1` predicate followed by `zext` to `i32`. Conditional branches test the captured operand against zero and branch on the `i1`.
- LLVM blocks follow student IR block labels, terminators and explicit short-circuit paths. Return lowering consumes the IR return, including the implicit void return already materialized by the IR generator. Call and arithmetic operand order is inherited from the IR.

For a worked example, inspect [showcase LLVM IR](../evidence/showcase/backend.ll) and compare it with the [student IR](../evidence/showcase/student-ir.txt). The early reads retain values across later stores. Logical merge storage sits in entry, while writes occur on the distinct CFG paths.

## Assembly and publication

The driver stages input LLVM IR and output assembly in a private temporary directory inside the requested destination's parent. It invokes `llc -O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm input.ll -o output.s` with separate arguments. It checks for a regular assembly file containing the `main` label and a global export and runs `as --64` on it to catch malformed assembly before publication. The preflight object is disposable. Only after both tools succeed does the driver rename the assembly into place. Every failure exits before the rename or reports the failed rename. The temporary directory is cleaned on exit from that operation.

The demonstration assembles the published .s independently via `gcc -c` and links the resulting .o with `gcc -no-pie`. These commands never receive C Minor or regenerated C source. Linking uses standard Linux startup. Fixed LLVM `source_filename` prevents random staging paths from affecting the assembly's file directive. Compilation dumps include source locations where applicable, so repeat comparisons use a stable source-relative path and the same toolchain.
