# C Minor Compiler (C17 Implementation)

`C/` is the primary academic **C17** implementation (`cminorcc 2.0.0-c17 (C Minor SRS 1.0)`) targeting Linux x86-64 System V AMD64 ELF via LLVM `llc` 18.1.3, with zero Python runtime dependency.

## Quick Start

```sh
make build
./build/cminorcc examples/arithmetic.cm -o build/arithmetic.s
gcc -c build/arithmetic.s -o build/arithmetic.o
gcc -no-pie build/arithmetic.o -o build/arithmetic
./build/arithmetic
```

Run full C17 verification (`build`, `test`, `acceptance`, `robustness`, `sanitize`, `demo`):

```sh
make verify
```

## Verification Snapshot

- **C Suites (`make test`):** 8/8 passed (`foundation`, `lexer`, `parser`, `semantics`, `ir`, `backend`, `cli`, `studio-inspect`)
- **Sanitizers (`make sanitize`):** ASan + UBSan + LSan (`0` errors, `0` leaks)
- **Acceptance (`make acceptance`):** 118/118 (59 native ELF + 59 negative)
- **Robustness (`make robustness`):** 163/163 corpus + 17/17 CMEM (0 crashes, 0 timeouts)
- **Differential (`python3 tests/differential/run_differential.py`):** 146/146 vs preserved `Python/cminorcc`
- **Studio (`python3 -m unittest studio.test_studio -v`):** 8/8 passed (zero `Python/compiler` imports)
- **Ledger (`python3 scripts/audit_ledger.py`):** 98 compulsory IDs (`87 PASS`, `11 REVIEW_REQUIRED`)

## Key Documentation

- [User Guide](docs/USER_GUIDE.md) · [CLI Reference](docs/CLI.md) · [Language Profile](docs/LANGUAGE.md)
- [Architecture](docs/ARCHITECTURE.md) · [Interface Contracts](docs/INTERFACE_CONTRACT.md) · [Memory Ownership](docs/MEMORY_OWNERSHIP.md)
- [Independent IR](docs/IR_REFERENCE.md) · [LLVM Lowering](docs/LLVM_LOWERING.md) · [Developer Report](docs/DEVELOPER_REPORT.md)
- [Testing](docs/TESTING.md) · [Reproducibility](docs/REPRODUCIBILITY.md) · [Studio Guide](docs/STUDIO.md)
- [AI Assistance](docs/AI_ASSISTANCE.md) · [Dependencies](docs/DEPENDENCIES.md) · [Known Limitations](docs/KNOWN_LIMITATIONS.md)
- [Student Checklist](docs/STUDENT_REVIEW_CHECKLIST.md) · [Viva Preparation (45 Q&As)](docs/VIVA_PREPARATION.md)
- [Submission Manifest](docs/SUBMISSION_MANIFEST.md) · [Final Handover](docs/FINAL_HANDOVER.md) · [Showcase Slides](presentation/SHOWCASE_CONTENT.md)

For the preserved v1.0 Python behavioral reference (`v1.0` / `49f9be3`), see [../Python/README.md](../Python/README.md).
