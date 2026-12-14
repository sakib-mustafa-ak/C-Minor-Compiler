# Compiler command

Run the executable `./cminorcc` from the repository or invoke it by path. Input actions accept one self-contained `.cm` or `.c` file.

| Command | Result |
|---|---|
| `./cminorcc input.cm` | GNU x86-64 assembly next to input at `input.s` |
| `./cminorcc input.cm -o out.s` | Assembly at the requested path |
| `./cminorcc --backend=llvm input.cm` | Explicitly select the default LLVM backend |
| `./cminorcc --check input.cm` | Validate through semantics, silent on success |
| `./cminorcc --dump-tokens input.cm` | Tokens from lexing on stdout |
| `./cminorcc --dump-ast input.cm` | Parsed AST on stdout |
| `./cminorcc --dump-symbols input.cm` | Semantic scopes, declarations and references on stdout |
| `./cminorcc --dump-ir input.cm` | Validated independent IR on stdout |
| `./cminorcc --emit-backend-ir input.cm` | Textual LLVM IR on stdout |
| `./cminorcc --emit-backend-ir input.cm -o out.ll` | Textual LLVM IR at the requested path |
| `./cminorcc --capabilities` | Language profile, limits, target and actual installed llc version |
| `./cminorcc --version` | Compiler version |
| `./cminorcc --help` | Usage |

Actions are mutually exclusive. `-o` applies to assembly or backend IR emission. Metadata actions take no input file, output path or backend selector. Only LLVM is selectable. Token and AST dumps run through their requested stage. Check, dumps and LLVM IR emission skip native code generation. LLVM IR emission works with the backend absent.

Exit status is 0 on success, 1 on source, file, limit, internal or backend error, and 2 on invalid command usage. Diagnostics go to stderr, and successful assembly output is silent. Backend errors print the tool arguments, actual exit status when available, and the tool's stderr. Missing and unwritable output directories produce IO_ERROR. Failed compilation preserves an existing destination assembly file.

The current source limit is 1,048,576 bytes and the parser caps active nesting at 128. Functions take zero through six int parameters. The program uses ASCII source and supports LF and CRLF. Preprocessing, source splicing, globals, pointers, arrays, additional scalar types, external functions and advanced C constructs are excluded. The backend and assembler preflight each have a 15-second timeout. Test runners impose their own five-second per-command bounds.
