# C Minor Compiler (C17 Implementation)

`C/` is the primary academic **C17** implementation of the C Minor compiler targeting SRS v1.0 and Linux x86-64 System V ELF via LLVM `llc` 18.1.3.

## Phase C0 Status

This directory is currently a **Phase C0 skeleton** created during repository restructuring. No C17 compiler sources, tests, or executables exist here yet.

All `C/Makefile` execution and verification targets (`build`, `test`, `acceptance`, `robustness`, `sanitize`, `demo`, `verify`, `studio`) fail honestly with exit code `1` until the corresponding C17 modules and test suites are implemented and verified.

For the preserved behavioral reference implementation (`v1.0` / `49f9be3`), see [../Python/README.md](../Python/README.md).
