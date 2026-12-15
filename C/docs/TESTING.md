# C17 Testing & Verification Summary

All C17 verification runs execute against the standalone `C/build/cminorcc` and `C/build/cminor-studio-inspect` binaries without delegating compilation to `Python/`.

## Make Targets (`C/Makefile` and Root `Makefile`)

| Target | Scope | Verified Result |
|---|---|---|
| `make test` (`make -C C test`) | `test-foundation`, `test-lexer`, `test-parser`, `test-semantics`, `test-ir`, `test-backend`, `test-cli`, `test-studio-inspect` | **8/8 suites ALL PASSED** |
| `make sanitize` (`make -C C sanitize`) | `BUILD=asan` (`-fsanitize=address,undefined`, `ASAN_OPTIONS=detect_leaks=1`) across all 8 test targets + `test-stress` | **0 errors, 0 memory leaks** |
| `make acceptance` (`make -C C acceptance`) | `C/tests/acceptance/run_acceptance.py` (`C/evidence/verification/acceptance.json`) | **118/118 passed** (59 native ELF + 59 negative) |
| `make robustness` (`make -C C robustness`) | `C/tests/robustness/run_robustness.py` (`C/evidence/verification/robustness.json`) | **163/163** corpus + **17/17 CMEM** cases (0 failures, 0 crashes, 0 timeouts) |
| `make demo` (`make -C C demo`) | `C/scripts/capture_showcase.py` (`C/evidence/showcase/`) | Exit **0**; ELF runs natively and returns **0** |
| `make verify` (`make -C C verify`) | `build`, `test`, `acceptance`, `robustness`, `sanitize`, `demo` | Exit **0** |
| `make studio` (`make -C C studio`) | `python3 -m unittest studio.test_studio -v` (in `C/`) | **8/8 tests OK** (release & ASan binaries) |

## Additional Recorded Evidence

- **Differential Parity (`C/tests/differential/run_differential.py`, `C/evidence/verification/differential.json`):** **146/146 passed** (85 positive + 61 negative) comparing `C/build/cminorcc` against preserved `Python/cminorcc` (`--dump-tokens`, `--dump-ast`, `--dump-symbols`, `--dump-ir`, `--emit-backend-ir`, diagnostics, and native exit codes).
- **Minimum Input Boundary (`C/evidence/verification/boundary.txt`):** `32,768` bytes, `5,200` non-EOF tokens, `32` functions, `6` parameters per helper, `64` locals in one block, `16` nested block/expression levels, `2,048`-char longest line compiled to native ELF and exited `0`.
- **Determinism (`C/evidence/verification/determinism.txt`):** Repeated CLI dumps and generated `output.s` (`7,367` bytes on `showcase.cm`) matched byte-for-byte.
- **Clean-Copy Offline Verification (`C/scripts/clean_verify.py`, `C/evidence/verification/clean-copy.txt`):** Exported `61` allowlisted C-only files (no `Python/`, no `SRS.txt`, no `build/`, no `evidence/`, no `.git`), confirmed `socket()` fails with `EPERM` under seccomp (`scripts/without_network.py`), and passed `make build test acceptance robustness demo` and `make sanitize` offline.
- **Traceability Ledger (`C/scripts/audit_ledger.py`, `C/docs/TRACEABILITY.csv`):** **98** compulsory SRS IDs (`87 PASS`, `11 REVIEW_REQUIRED`).
