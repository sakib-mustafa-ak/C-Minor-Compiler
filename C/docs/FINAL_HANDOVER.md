# C Minor Compiler — Final C17 Handover Report

## 1. Implementation Summary
- **Compiler Binary:** `C/build/cminorcc` (`cminorcc 2.0.0-c17 (C Minor SRS 1.0)`), compiled with `gcc 13.3.0` (`-std=c17 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror`).
- **Studio Inspection Binary:** `C/build/cminor-studio-inspect` (`C/src/studio_bridge.c`), linking directly against C17 frontend, middle-end, and LLVM-emitter objects.
- **Python Independence:** `ldd build/cminorcc` and `ldd build/cminor-studio-inspect` show only `linux-vdso.so.1`, `libc.so.6`, and `/lib64/ld-linux-x86-64.so.2` (**zero `libpython` linkage**). Neither `cminorcc` nor `C/studio/` imports or delegates to `Python/`.
- **Architecture Preserved:** Handwritten lexer (`lexer.c`), recursive-descent/precedence-climbing parser & AST (`parser.c`, `ast.c`), scoped semantic analyzer with `O(1)` `node->id` lookup tables (`symbols.c`, `semantics.c`), independent three-address CFG IR & dominance validator (`ir.c`, `ir_generator.c`, `ir_validator.c`), deterministic textual LLVM IR emitter (`llvm_backend.c`), and `fork`/`execvp` + `poll` timeout + atomic `rename()` POSIX toolchain driver (`toolchain.c`, `driver.c`).

## 2. Verification Summary
- **C Unit & CLI Suites (`make test` / `make -C C test`):** **8/8** suites passed (`test_foundation`, `test_lexer`, `test_parser`, `test_semantics`, `test_ir`, `test_backend`, `test_cli`, `test-studio-inspect`).
- **Sanitizers (`make sanitize` / `make -C C sanitize`):** ASan + UBSan + LSan (`ASAN_OPTIONS=detect_leaks=1`) across all 8 suites + `test_stress` -> **0 errors, 0 memory leaks**.
- **Functional Acceptance (`make -C C acceptance`):** **118/118** passed (`59` native Linux x86-64 ELF compilation + execution cases, `59` negative diagnostic rejection cases).
- **Robustness (`make -C C robustness`):** **163/163** malformed/mutated corpus cases + **17/17** CMEM edge/memory cases (5-second compiler timeout, **0 failures, 0 crashes, 0 timeouts**).
- **Differential Parity (`C/tests/differential/run_differential.py`):** **146/146** passed (`85` positive + `61` negative) comparing `C/build/cminorcc` against preserved `Python/cminorcc`.
- **Minimum Boundary Gate (`C/evidence/verification/boundary.txt`):** `32,768` bytes, `5,200` non-EOF tokens, `32` functions, `6` params, `64` locals, `16` nested levels, `2,048`-char line -> native exit `0`.
- **Clean-Copy Offline Run (`C/scripts/clean_verify.py`):** `61` C-only files, seccomp `EPERM` network probe, `make build test acceptance robustness demo` and `make sanitize` exit `0`.
- **CMinor Studio (`python3 -m unittest studio.test_studio -v` in `C/`):** **8/8** passed on both release and ASan binaries; **5/5** offline `PipelineTests` under seccomp `EPERM`.

## 3. Requirement Compliance (`C/docs/TRACEABILITY.csv`)
- **Total Compulsory Requirements:** `98` (`audit_ledger.py --srs /home/sakib/projects/C-Minor-Compiler/docs/SRS.txt` exact match).
- **Technically Verified (`PASS`):** `87`.
- **Open Academic/Human Gates (`REVIEW_REQUIRED`):** `11` (`CM-SCP-002`, `EXT-002`, `EXT-003`, `EXT-008`, `EXT-009`, `CM-IR-001`, `CM-CG-001`, `CM-CG-009`, `CM-VER-003`, `CM-VER-006`, `CM-DEL-005`).

## 4. Release Packaging & Extracted Archive Verification
- **Provisional Release Archive:** `/home/sakib/projects/C-Minor-Compiler/build/C-Minor-Compiler-C-v2.0.zip` (`267,538` bytes, `120` ZIP members = `119` allowlisted files + `SHA256SUMS`)
- **Archive SHA256:** `8f6c733a75078f684ab5875f4f1a745fd04daf9997a3269ceda1c93998271b01` (also stored in `C-Minor-Compiler-C-v2.0.zip.sha256`; recorded post-packaging in repo docs because a ZIP cannot embed its own outer SHA256)
- **Preserved Baseline Archive:** `/home/sakib/projects/C-Minor-Compiler/build/C-Minor-Compiler-v1.0.zip` remains untouched (`0bf45fc64e75730dcb5a934014ee1a1a266f7602b48027a14bbf415dee018326`); no Git tag created.
- **Extracted `/tmp/c-release-check-x7lt2adc` Verification:**
  - `sha256sum -c SHA256SUMS`: `119/119` `OK` (exit `0`)
  - `make build`: exit `0`; `ldd build/cminorcc` and `ldd build/cminor-studio-inspect` show zero `libpython`
  - `make test`: exit `0` (`8/8` C suites)
  - `make acceptance`: exit `0` (`118/118`)
  - `make robustness`: exit `0` (`163/163` + `17/17` CMEM)
  - `make sanitize`: exit `0` (ASan+UBSan+LSan `0` errors, `0` leaks)
  - `make demo`: exit `0` (showcase ELF exited `0`)
  - `python3 scripts/clean_verify.py`: exit `0` (offline seccomp `EPERM`, including `make sanitize`)
  - `python3 -m unittest studio.test_studio -v`: exit `0` (`8/8` tests)

## 5. Git, Attribution & Independent Verifier Summary
- **Preserved Baselines:** `main` and tag `v1.0` (`49f9be3`) plus `Python/` (`Python/compiler/`, `Python/examples/`, `Python/studio/examples/`) remain completely unmodified.
- **Team Attribution:** Sakib Mustafa (`232-115-234`, `147903390+sakib-mustafa-ak@users.noreply.github.com`) assigned C1–C4, C8 (frontend/ASan), C9, C10 (frontend docs/presentation). Shahedul Islam Bijoy (`232-115-239`, `platinum-diode`, intended email `295977058+platinum-diode@users.noreply.github.com`) assigned C5–C7, C8 (backend/robustness/native), C10 (backend docs/release verification) — **Git attribution PENDING** until Bijoy personally reviews and authorizes his modules.
- **Independent Verifier Gates:** Phases C0–C9 all received independent `@verifier` **PASS** verdicts (`C/evidence/migration/MILESTONE_REPORTS.md`); Phase C10 & Final Adversarial Audit handed over to `@verifier`.
- **Student Preparation:** Use [VIVA_PREPARATION.md](VIVA_PREPARATION.md) (45 Q&As), [STUDENT_REVIEW_CHECKLIST.md](STUDENT_REVIEW_CHECKLIST.md), and [../presentation/SHOWCASE_CONTENT.md](../presentation/SHOWCASE_CONTENT.md).
