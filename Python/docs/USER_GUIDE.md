# C Minor user guide

`cminorcc` compiles one self-contained `.cm` or `.c` file to GNU assembly for Linux x86-64 System V. It uses the course C Minor profile. The suffix `.c` selects the same language as `.cm`.

```sh
make build
mkdir -p build
./cminorcc examples/arithmetic.cm -o build/arithmetic.s
gcc -c build/arithmetic.s -o build/arithmetic.o
gcc -no-pie build/arithmetic.o -o build/arithmetic
./build/arithmetic
```

The example checks the value 11 and exits 0. Read the status immediately after running it with `printf '%s\n' "$?"`. C Minor uses the process exit status as program output. It has no predefined printing function.

Use `--check` to validate, `--dump-tokens` or `--dump-ast` to inspect the front end, `--dump-symbols` to inspect declarations, `--dump-ir` for the independent three-address form, and `--emit-backend-ir` for LLVM IR. A regular compilation with no `-o` writes the input stem with suffix `.s`. See the [mode and exit-code reference](CLI.md), [grammar and exclusions](LANGUAGE.md), [tool versions](DEPENDENCIES.md) and [toolchain reproduction](REPRODUCIBILITY.md).
