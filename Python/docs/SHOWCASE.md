# Live demonstration

Run `scripts/showcase.sh` to regenerate and present the verified showcase. It uses `examples/showcase.cm` for every stage and stops on a failed compilation, tool invocation, or unexpected exit status.

1. Present the source. Point out the initial value of x, the mutating right operand and second argument, the loop's continue, the short-circuit writes and the recursive call.
2. Show tokens and AST, then identify the two shadowed `sum` declarations in the symbol dump.
3. Inspect the student IR reads, stores and branch labels. Compare the explicit logical merge path and fixed slot allocations in LLVM IR.
4. Show GNU assembly, the ELF64 inspection and the actual exit status. The source checks results 5 and 13 for sequencing, sum 5, no skipped-write side effects and factorial(5) equal to 120.
5. Show the invalid forward call and its source location and category.

Run `scripts/showcase.sh --saved` to present the checked-in captured trace when tools are unavailable. It displays recorded artifacts and exits without rebuilding. Label this clearly as saved evidence. The historical [environment smoke test](../evidence/environment/smoke-result.txt) validates the installed tools using handwritten LLVM IR. The [showcase trace](../evidence/showcase/execution-result.txt) uses compiler-generated LLVM IR.
