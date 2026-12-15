# C Minor User Guide (C17 Implementation)

`cminorcc` (`cminorcc 2.0.0-c17 (C Minor SRS 1.0)`) is a standalone C17 compiler that compiles one self-contained `.cm` or `.c` source file into GNU x86-64 assembly targeting the Linux x86-64 System V AMD64 ABI via LLVM `llc` 18.1.3. The `.c` suffix selects the exact same C Minor language profile as `.cm`—no C preprocessor or external C frontend is invoked.

## Quick Start

From the repository root:

```sh
make build
./C/build/cminorcc C/examples/arithmetic.cm -o C/build/arithmetic.s
gcc -c C/build/arithmetic.s -o C/build/arithmetic.o
gcc -no-pie C/build/arithmetic.o -o C/build/arithmetic
./C/build/arithmetic
printf "%s\n" "$?"
```

`arithmetic.cm` evaluates arithmetic expressions, checks the expected value `11`, and exits with status `0`. C Minor has no predefined printing or I/O function; the process exit status returned by `main` is the program output.

## Inspection and Validation Modes

- `--check`: Run lexing, parsing, and semantic analysis without generating assembly (silent on success).
- `--dump-tokens`: Print the scanned token stream with 1-based line and column spans.
- `--dump-ast`: Print the arena-allocated abstract syntax tree.
- `--dump-symbols`: Print lexical scopes, unique symbol IDs, declarations, and resolved references.
- `--dump-ir`: Print the validated, independent three-address student IR.
- `--emit-backend-ir`: Emit textual LLVM IR for `x86_64-pc-linux-gnu` (works even without `llc`).
- Omit `-o` during normal compilation to write `<stem>.s` next to the input file.

See [CLI.md](CLI.md) for all flags and exit codes, [LANGUAGE.md](LANGUAGE.md) for grammar and exclusions, [DEPENDENCIES.md](DEPENDENCIES.md) for host toolchain requirements, and [REPRODUCIBILITY.md](REPRODUCIBILITY.md) for full verification commands.
