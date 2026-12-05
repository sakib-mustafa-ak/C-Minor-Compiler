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

The handwritten lexer, parser and AST are approved for the M2 milestone. Semantic analysis is technically approved for M3. Validated three-address IR and `cminorcc --dump-ir` are ready for M4 review. Assembly emission and the remaining compiler actions are planned. The LLVM installation smoke test used hand-authored LLVM IR.

Run the front-end checks from the repository root.

```bash
python3 -m unittest discover -s tests -v
./cminorcc --check examples/shadowing.cm
./cminorcc --dump-symbols examples/shadowing.cm
./cminorcc --dump-ir examples/showcase.cm
```

See the [project status](docs/PROJECT_STATUS.md), [architecture](docs/architecture.md) and [verification plan](docs/implementation-plan.md).
