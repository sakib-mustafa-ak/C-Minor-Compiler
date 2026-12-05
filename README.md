# C Minor Compiler

A compiler construction course project implementing the
C Minor language according to SRS v1.0.

## Technology Stack

- Python 3.12.3
- Handwritten lexer
- Recursive descent parser
- Custom semantic analyzer
- Independent three-address intermediate representation
- LLVM 18.1.3 backend
- GCC and GNU Binutils
- Ubuntu 24.04 LTS (WSL2)

## Target

Linux x86-64, System V AMD64 ABI, ELF.

## Development status

The handwritten lexer, parser and AST are approved for the M2 milestone. Semantic analysis is technically approved for M3. The independent IR is technically approved for M4. The native backend is technically approved for M5. M6 is technically approved. The verified compulsory baseline is preserved at commit `439ca47`. Student ownership, expected-result review and final acceptance remain open. The LLVM installation smoke test used hand-authored LLVM IR.

Run the regression suite and reproduce the native showcase from the repository root.

```bash
make build
make verify
./cminorcc --check examples/shadowing.cm
./cminorcc --dump-symbols examples/shadowing.cm
./cminorcc --dump-ir examples/showcase.cm
make demo
```

See the [project status](docs/PROJECT_STATUS.md), [architecture](docs/architecture.md) and [verification plan](docs/implementation-plan.md).

See the [CLI reference](docs/CLI.md), [LLVM lowering](docs/LLVM_LOWERING.md), and [M5 review](docs/M5_REVIEW.md). Native verification uses Python 3.12, LLVM 18.1.3, GCC and GNU Binutils on Linux x86-64.

The [M6 audit](docs/M6_REVIEW.md) records 118 functional cases and 163 timed robustness cases. See the [user guide](docs/USER_GUIDE.md), [developer report](docs/DEVELOPER_REPORT.md), [test evidence](docs/TESTING.md), and [submission manifest](docs/SUBMISSION_MANIFEST.md).

## Optional CMinor Studio

Run `make studio` and open [http://127.0.0.1:8765/](http://127.0.0.1:8765/). The same address works from Windows with WSL localhost forwarding. Stop with Ctrl+C.

Studio is a single loopback-only Python server with local HTML/CSS/JavaScript. It adapts the compiler's actual tokens, AST, scopes, independent IR and native backend artifacts. It provides a source editor, interactive inspectors, CFG, downloadable LLVM IR and assembly, diagnostic navigation, a verification dashboard, and execution of unchanged digest-verified bundled examples. The CLI and compulsory release staging remain independent of it.

[Studio guide and five-minute demo](docs/STUDIO.md) · [Browser and integration evidence](docs/M7_REVIEW.md)

![CMinor Studio showing the verified showcase and its actual control-flow graph](evidence/studio/studio-workspace-1366.png)

## Release handoff

See the [submission manifest](docs/SUBMISSION_MANIFEST.md), [student checklist](docs/STUDENT_REVIEW_CHECKLIST.md), [viva guide](docs/VIVA_PREPARATION.md) and [presentation content](presentation/SHOWCASE_CONTENT.md). `C-Minor-Compiler-v1.0.zip` is the showcase package version. The bundled compiler still reports `cminorcc 0.5.0 (C Minor SRS 1.0)`. Human review obligations remain open.
