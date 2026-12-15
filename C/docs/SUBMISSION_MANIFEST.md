# C17 Submission Staging Manifest (Provisional Release Candidate)

To stage the C17-only submission directory and build the provisional release archive:

```sh
python3 C/scripts/stage_release.py /home/sakib/projects/C-Minor-Compiler/build/release-c-v2.0 --zip /home/sakib/projects/C-Minor-Compiler/build/C-Minor-Compiler-C-v2.0.zip
```

*(Note: `C-Minor-Compiler-C-v2.0.zip` is a provisional release candidate. Preserved `build/C-Minor-Compiler-v1.0.zip` (`0bf45fc64e75730dcb5a934014ee1a1a266f7602b48027a14bbf415dee018326`) is untouched, and no Git tag is created until human review and course sign-off.)*

## Staged Inventory Policy

| Staged Path Group | Contents & Purpose |
|---|---|
| `Makefile`, `README.md` | C17 compiler build, test, sanitize, acceptance, robustness, demo, verify, and studio targets |
| `include/*.h`, `src/*.c` | 17 headers + 18 C17 source modules (`cminorcc` and `cminor-studio-inspect`) with zero Python dependency |
| `examples/*.cm` | Representative valid and invalid `.cm` programs |
| `tests/` | C unit/stress suites (`foundation`, `lexer`, `parser`, `semantics`, `ir`, `backend`, `cli`, `stress`) + `acceptance`, `robustness`, `differential` runners |
| `scripts/` | `clean_verify.py`, `without_network.py`, `capture_showcase.py`, `audit_ledger.py`, `stage_release.py` |
| `docs/` | Architecture, contracts, memory policy, language/IR/LLVM/CLI/Studio/testing/reproducibility docs, AI/dependency disclosures, viva guide, checklist, handover, and 98-row `TRACEABILITY.csv` |
| `presentation/SHOWCASE_CONTENT.md` | 15-slide presentation deck & two-person live demo script |
| `evidence/` | Verified `showcase/`, `verification/`, `studio/`, and `migration/` records |
| `studio/` | Optional CMinor Studio adapter, trusted SHA256 manifest, examples, static assets, and `test_studio.py` |
| `SHA256SUMS` | Per-file SHA256 digest manifest covering all `119` staged files |

**Explicit Exclusions:** `.git/`, `build/`, `Python/`, `SRS.txt`, `C_Minor_Compiler_SRS_v1_0.pdf`, credentials, `__pycache__/`, and symlinks are strictly excluded (`0` forbidden entries verified).

## Archive Measurements & Extracted Verification

> **Self-Referential Hash Note:** Because a ZIP archive cannot embed its own outer SHA256 checksum inside a compressed member file without altering the archive hash, `/home/sakib/projects/C-Minor-Compiler/build/C-Minor-Compiler-C-v2.0.zip` was built and verified first, and its measured byte size, outer SHA256 (`C-Minor-Compiler-C-v2.0.zip.sha256`), and extracted `/tmp/c-release-check-*` transcript were then recorded here in the repository.

- **Archive Path:** `/home/sakib/projects/C-Minor-Compiler/build/C-Minor-Compiler-C-v2.0.zip`
- **Sidecar Digest File:** `/home/sakib/projects/C-Minor-Compiler/build/C-Minor-Compiler-C-v2.0.zip.sha256`
- **Archive Size:** `267,538` bytes
- **Archive Member Count:** `120` ZIP entries (`119` allowlisted C-only files + `SHA256SUMS`)
- **Archive SHA256:** `8f6c733a75078f684ab5875f4f1a745fd04daf9997a3269ceda1c93998271b01`
- **Extracted Archive Verification (`/tmp/c-release-check-x7lt2adc`):**
  - `sha256sum -c SHA256SUMS` -> `119/119` `OK` (exit `0`)
  - `make build` -> exit `0`
  - `ldd build/cminorcc` -> `linux-vdso.so.1`, `libc.so.6`, `/lib64/ld-linux-x86-64.so.2` (zero `libpython`)
  - `ldd build/cminor-studio-inspect` -> `linux-vdso.so.1`, `libc.so.6`, `/lib64/ld-linux-x86-64.so.2` (zero `libpython`)
  - `make test` -> exit `0` (`8/8` suites ALL PASSED)
  - `make acceptance` -> exit `0` (`118/118`: `59` native + `59` negative)
  - `make robustness` -> exit `0` (`163/163` + `17/17` CMEM, `0` crashes, `0` timeouts)
  - `make sanitize` -> exit `0` (ASan+UBSan+LSan: `0` errors, `0` leaks)
  - `make demo` -> exit `0` (native showcase ELF exited `0`)
  - `python3 scripts/clean_verify.py` -> exit `0` (offline seccomp `EPERM`, including `make sanitize` inside seccomp)
  - `python3 -m unittest studio.test_studio -v` -> exit `0` (`8/8` tests OK)
