# C Minor Compiler

A compiler construction course project implementing the C Minor language (SRS v1.0) for Linux x86-64 (System V AMD64 ABI, ELF) using a handwritten lexer, recursive-descent parser, AST, scoped semantic analyzer, independent three-address IR, dominance validator, and LLVM 18.1.3 backend.

## Repository Layout

- **`C/` — Primary Academic C17 Implementation (`cminorcc 2.0.0-c17`):**
  Standalone ISO C17 compiler (`C/build/cminorcc`) and Studio inspection bridge (`C/build/cminor-studio-inspect`) with **zero Python runtime dependency** (`ldd` links only `libc.so.6`). Verified with **8/8** C test suites, **ASan+UBSan+LSan** (`0` errors, `0` leaks), **118/118** acceptance cases (`59` native ELF + `59` negative), **163/163 + 17/17** robustness cases, **146/146** differential parity vs `Python/`, **32,768**-byte boundary gate, offline seccomp clean-copy verification, and **8/8** Studio tests.
- **`Python/` — Preserved v1.0 Behavioral Reference (`v1.0` / `49f9be3`):**
  The untouched Python 3.12 v1.0 baseline retained for differential validation.

> **Academic & Attribution Honesty Note:** Of the 98 compulsory SRS requirements in [C/docs/TRACEABILITY.csv](C/docs/TRACEABILITY.csv), **87** are technically `PASS` and **11** remain `REVIEW_REQUIRED` pending student walkthroughs, oral explanations, Shahedul Islam Bijoy's Git attribution confirmation (**PENDING**), and course staff acceptance. See [CONTRIBUTIONS.md](CONTRIBUTIONS.md) and [C/docs/AI_ASSISTANCE.md](C/docs/AI_ASSISTANCE.md).

## Root `make` Entry Points

Default root targets now run the primary **C17** implementation (`C/`):

- `make build` — build `C/build/cminorcc` and `C/build/cminor-studio-inspect` (`$(MAKE) -C C build`)
- `make test` — run all 8 C17 unit, CLI, and studio-inspect suites (`$(MAKE) -C C test`)
- `make verify` — run `build`, `test`, `acceptance`, `robustness`, `sanitize`, and `demo` (`$(MAKE) -C C verify`)
- `make demo` — capture and execute the native C17 ELF showcase (`$(MAKE) -C C demo`)
- `make studio` — start optional CMinor Studio backed by the C17 binaries (`$(MAKE) -C C studio`)

Explicit C17 targets: `make c-build`, `make c-test`, `make c-acceptance`, `make c-robustness`, `make c-sanitize`, `make c-demo`, `make c-verify`, `make c-studio`.

Preserved Python v1.0 reference targets: `make python-build`, `make python-test`, `make python-robustness`, `make python-demo`, `make python-verify`, `make python-studio`, `make python-stage`.

## Documentation

Start at [C/README.md](C/README.md), [C/docs/USER_GUIDE.md](C/docs/USER_GUIDE.md), [C/docs/FINAL_HANDOVER.md](C/docs/FINAL_HANDOVER.md), and [C/docs/VIVA_PREPARATION.md](C/docs/VIVA_PREPARATION.md).
