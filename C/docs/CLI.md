# Compiler CLI Reference (`cminorcc`)

Run `./C/build/cminorcc` from the repository root or `./build/cminorcc` from `C/`. Input actions require one self-contained `.cm` or `.c` source file.

| Command | Result |
|---|---|
| `cminorcc input.cm` | Compile to GNU x86-64 assembly at `input.s` |
| `cminorcc input.cm -o out.s` | Compile to GNU x86-64 assembly at `out.s` |
| `cminorcc --backend=llvm input.cm` | Explicitly select the default LLVM backend (`llvm` only) |
| `cminorcc --check input.cm` | Validate through semantic analysis; silent on success |
| `cminorcc --dump-tokens input.cm` | Print tokens and source spans to stdout |
| `cminorcc --dump-ast input.cm` | Print the parsed AST to stdout |
| `cminorcc --dump-symbols input.cm` | Print scopes, declarations, and resolved references to stdout |
| `cminorcc --dump-ir input.cm` | Generate, validate, and print student three-address IR to stdout |
| `cminorcc --emit-backend-ir input.cm` | Emit textual LLVM IR to stdout |
| `cminorcc --emit-backend-ir input.cm -o out.ll` | Emit textual LLVM IR to `out.ll` |
| `cminorcc --capabilities` | Print language profile, limits, target, and live `llc --version` |
| `cminorcc --version` | Print `cminorcc 2.0.0-c17 (C Minor SRS 1.0)` |
| `cminorcc --help` / `-h` | Print CLI usage summary |

## CLI Guarantees & Exit Codes

- **Mutually Exclusive Actions:** Only one mode flag (`--check`, `--dump-*`, `--emit-backend-ir`, `--capabilities`, `--version`, `--help`) may be supplied per invocation. Use `--` before filenames starting with `-`.
- **Output Path (`-o`):** Allowed only in assembly compilation or `--emit-backend-ir`. Empty paths and paths resolving to the same file as the source input are rejected with exit code `2`.
- **Metadata Modes:** `--capabilities`, `--version`, and `--help` forbid source files, `-o`, and `--backend`.
- **Exit Statuses:**
  - `0`: Success.
  - `1`: Compilation, semantic, IR, backend, limit, or I/O failure (`CmDiagCode` printed to stderr).
  - `2`: Invalid CLI syntax or argument conflict (`COMMAND_ERROR` printed to stderr).
- **Atomic Output Preservation:** Assembly is staged in a private temporary directory inside the destination parent directory, checked with `llc` and `as --64`, and atomically `rename()`d into place only upon complete success. On any failure, any pre-existing destination file is preserved byte-for-byte.
- **Bounds & Timeouts:** `1,048,576`-byte (`1 MiB`) regular-file limit (`O_RDONLY | O_NONBLOCK` + `S_ISREG` rejecting FIFOs/devices/directories), `128` active parser nesting levels, `6` `int` parameters max, and `15`-second per-tool timeout (`CM_TOOL_TIMEOUT_SEC`) in `fork`/`execvp`.
