# C Minor Compiler

A compiler construction course project implementing the C Minor language according to SRS v1.0 for Linux x86-64 (System V AMD64 ABI, ELF) using a handwritten lexer, recursive-descent parser, AST, scoped semantic analyzer, independent three-address IR, IR validator, and LLVM 18.1.3 backend.

## Repository Layout

- **`C/` — Primary Academic C17 Implementation (In Migration — Phase C0):**
  The standalone C17 compiler implementation. Currently a Phase C0 skeleton (`C/Makefile` and `C/README.md`); not yet built or verified. No C17 compiler target delegates to Python.
- **`Python/` — Preserved v1.0 Behavioral Reference (`v1.0` / `49f9be3`):**
  The complete, untouched Python 3.12 v1.0 implementation, test suite, Studio, evidence, and documentation relocated cleanly from the v1.0 baseline.

> **Verification Honesty Note:** All historical v1.0 verification counts (unit/acceptance/robustness/clean-copy/Studio results recorded in `Python/docs/` and `Python/evidence/`) belong exclusively to the preserved `Python/` v1.0 implementation and do **not** apply to `C/`.

## Root `make` Entry Points

During migration, default root targets (`make build`, `make test`, `make verify`, `make demo`) fail honestly with exit code `1` until `C/` is completed and independently verified.

### Preserved Python v1.0 Reference Targets

- `make python-build` — syntax-check Python sources and inspect capabilities/toolchain (`$(MAKE) -C Python build`)
- `make python-test` — run the preserved Python unit/acceptance/native/CLI test suite (`$(MAKE) -C Python test`)
- `make python-robustness` — run timed malformed/mutated input robustness harness (`$(MAKE) -C Python robustness`)
- `make python-demo` — capture and execute the native showcase (`$(MAKE) -C Python demo`)
- `make python-verify` — run `build`, `test`, `robustness`, and `demo` in `Python/` (`$(MAKE) -C Python verify`)
- `make python-studio` — start the optional CMinor Studio loopback server (`$(MAKE) -C Python studio`)
- `make python-stage` — stage the allowlisted Python v1.0 submission bundle (`$(MAKE) -C Python stage`)

### C17 Migration Targets (Phase C0 Skeleton — Currently Exit 1)

- `make c-build` (`$(MAKE) -C C build`)
- `make c-test` (`$(MAKE) -C C test`)
- `make c-acceptance` (`$(MAKE) -C C acceptance`)
- `make c-robustness` (`$(MAKE) -C C robustness`)
- `make c-sanitize` (`$(MAKE) -C C sanitize`)
- `make c-demo` (`$(MAKE) -C C demo`)
- `make c-verify` (`$(MAKE) -C C verify`)
- `make c-studio` (`$(MAKE) -C C studio`)
