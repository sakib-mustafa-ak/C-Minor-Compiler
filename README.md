# C Minor Compiler

A compiler construction course project implementing the
C Minor language according to SRS v1.0.

## Technology Stack

- Python 3.12.3
- Handwritten lexer
- Recursive descent parser
- Custom semantic analyzer
- Student-developed intermediate representation
- LLVM 18.1.3 backend
- GCC and GNU Binutils
- Ubuntu 24.04 LTS (WSL2)

## Target

Linux x86-64, System V AMD64 ABI, ELF.

## Development status

The handwritten lexer, parser and AST are approved for the M2 milestone. Semantic analysis is technically approved for M3. The independent IR is technically approved for M4. The complete CLI and compiler-generated native executable evidence are ready for M5 review. M6 release verification remains pending. The LLVM installation smoke test used hand-authored LLVM IR.

Run the regression suite and reproduce the native showcase from the repository root.

```bash
python3 -m unittest discover -s tests -v
./cminorcc --check examples/shadowing.cm
./cminorcc --dump-symbols examples/shadowing.cm
./cminorcc --dump-ir examples/showcase.cm
python3 -m tests.capture_native
```

See the [project status](docs/PROJECT_STATUS.md), [architecture](docs/architecture.md) and [verification plan](docs/implementation-plan.md).

See the [CLI reference](docs/CLI.md), [LLVM lowering](docs/LLVM_LOWERING.md), and [M5 review](docs/M5_REVIEW.md). Native verification uses Python 3.12, LLVM 18.1.3, GCC and GNU Binutils on Linux x86-64.
