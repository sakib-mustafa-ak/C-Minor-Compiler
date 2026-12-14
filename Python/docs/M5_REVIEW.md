# M5 native pipeline review

M4 was technically approved from the reported IR evidence and committed as `3a76e8a` after all 31 regression methods passed. The staged diff passed checks for whitespace, restricted specifications, temporary files and recognizable credentials. Independent student source inspection and the ownership walkthrough remain outstanding.

## Reproduce

```sh
mkdir -p evidence/m5
python3 -m tests.capture_native
python3 -m tests.test_native > evidence/m5/native-cases.json
python3 -m unittest discover -s tests -v > evidence/m5/suite.txt 2>&1
python3 -m tests.run_frontend_tests > evidence/m5/frontend-regression.txt 2>&1
git diff --check
```

To run the arithmetic example directly:

```sh
mkdir -p build
./cminorcc examples/arithmetic.cm -o build/arithmetic.s
gcc -c build/arithmetic.s -o build/arithmetic.o
gcc -no-pie build/arithmetic.o -o build/arithmetic
timeout 5 ./build/arithmetic
printf 'Exit status: %s\n' "$?"
file build/arithmetic
readelf -h build/arithmetic
```

The arithmetic example returned 0. `file` and `readelf` identified an ELF64 little-endian System V x86-64 executable. The [showcase](../evidence/showcase/source.cm) returned 0 and has a globally visible `main`. Its [native evidence](../evidence/showcase/execution-result.txt) lists the exact compiler, assembler, linker and execution commands. The [artifact reproduction file](../evidence/showcase/reproduction-commands.txt) includes all stage dumps and the backend flags.

## Verification

- All 42 distinct native sources compiled, assembled, linked and exited 0, including Appendix B.1–B.4, all eight for-component presence combinations and four declaration-initializer alternatives. The [native report](../evidence/m5/native-cases.json) records actual per-stage exits and commands. GCC received assembly and object inputs only.
- The expected outcomes were derived from source control flow and integer calculations. For example, operand capture retains 1 before assigning 4, giving 5. Argument capture retains the same 1 before assigning 3, giving 13. The signed quotient tests expect `-7 / 3 == -2`, `7 / -3 == -2`, and `-7 / -3 == 2`, with the remainder taking the dividend's sign. In the showcase the for loop accumulates 0 + 2 + 3 = 5, the skipped writes leave `touched` at 0, and factorial(5) returns 120. Fixtures with a nonzero expected int compare the full value within C Minor before returning their pass or failure status. No evaluator ran as part of the native checks. Student review of these expectations is still pending.
- All 40 regression methods passed, including the original 31 and eight methods covering CLI and backend behavior, plus the native-case method. Failure tests ran as UID 1000. They verified missing llc, exit 7 with captured stderr, success without output, malformed assembly, invalid IL rejected by real llc, missing/unwritable destinations, rename failure, invalid source, path handling and command misuse. Failure exits left sentinel assembly unchanged and no staging directory behind.
- The [combined boundary fixture](../evidence/m5/boundary.txt) passed compiler, assembler, linker and execution, each with exit 0. It has 32,768 bytes, 5,200 non-EOF tokens, 32 definitions, six parameters per helper, 64 declarations in one block, 16 block and expression nesting levels and a 2,048-character line.
- Repeated runs on the same source-relative path produced identical token, AST, symbol, student IR and LLVM IR dumps and byte-identical assembly. The installed tools were LLVM 18.1.3, GCC 13.3.0 and GNU Binutils 2.42. Platform-dependent binaries and output from different toolchains were outside this comparison.

## Student walkthrough

1. Follow `execute` in [driver.py](../compiler/driver.py) through parsing, semantic analysis, IR generation, validation and LLVM emission. Explain which earlier stage each dump uses.
2. Compare [student IR](../evidence/showcase/student-ir.txt) with [LLVM IR](../evidence/showcase/backend.ll). Trace the read before the store in `x + (x = 4)`, the entry-block merge allocations and their separate CFG writes. Locate the exact operations corresponding to an int comparison and a conditional branch.
3. Compare [generated assembly](../evidence/showcase/output.s) and [ELF inspection](../evidence/showcase/executable-inspection.txt). Explain why only `main` needs external linkage and identify the symbol entry verifying it.
4. Follow [emit_assembly](../compiler/toolchain.py) from staging to llc to GNU assembler preflight to rename. Identify where each failure can exit and try the sentinel preservation test yourself.

## Remaining work and disclosure

The ledger has 98 IDs: 66 PASS, 6 REVIEW_REQUIRED and 26 NOT_STARTED. M6 includes independent release verification, the 100-case timed malformed-input suite, coverage and traceability closure, clean reproduction and packaging. There are no failing M5 tests. The driver requires GNU as to preflight assembly. It limits source input to 1 MiB and does not attempt to diagnose runtime undefined behavior.

AI assistance covered backend and CLI design, implementation, test fixtures, hand-derived golden expectations, evidence generation and documentation. M5 was technically approved for its milestone commit. Student ownership and independent source inspection remain open.

The student technically approved M5 based on the reported verification. The complete 40-method regression suite passed again before the milestone commit. This approval did not include independent source inspection, student review of native expectations, or ownership verification.
