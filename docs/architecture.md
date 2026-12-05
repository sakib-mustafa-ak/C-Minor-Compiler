# Compiler architecture

Source → tokens → AST → semantic model → three-address IR → LLVM IR → assembly → object → ELF executable

## Module contracts

| Module | Interface and responsibility |
|---|---|
| diagnostics, tokens | Immutable positions and half-open spans, structured source diagnostics, immutable tokens with original spelling. |
| lexer | `lex(source, path) -> tuple[Token, ...]`. Ends with EOF for lookahead. Raises `SourceError` on lexical failure. |
| parser, ast_nodes | `parse(tokens) -> Program`. Reports bounded syntax diagnostics via `SourceError`. Dump helpers return stable text. Group nodes preserve parentheses. |
| semantics, symbols | Planned `analyze(program) -> SemanticModel`. Traverse file declarations in source order, reconcile definitions, record nested scopes and annotate expression types, lvalue status and resolved declaration IDs. |
| ir, ir_generator, ir_validator | Planned `generate_ir(model) -> ModuleIR` and `validate_ir(module)`. Immutable declarations and explicit basic blocks, terminators, variable accesses and temporaries. |
| llvm_backend | Planned `emit_llvm(module) -> str`. Consume validated student IR using i32, signed operations, i1 branch conditions and zero-extension for int booleans. |
| driver | Planned stage dispatch, file handling, installed-version reporting and atomic output. Invoke llc via structured arguments. Demonstrate assembly and linking separately. |

Capture operands before evaluating subsequent side effects. Use branches for logical operators, with both paths storing a normalized result in a compiler-owned slot before joining. A loop carries explicit break and continue destinations. For-loop continue targets the update block. llvm_backend owns all LLVM-specific formatting and mapping.

## Interpretation and compatibility

The grammar permits an empty translation unit syntactically. The semantic pass enforces the required main definition. Parameter counts and assignment target validity also belong to semantics. Unsupported forms get a feature diagnostic when recognizable. General malformed syntax gets a syntax diagnostic.

The lexer resets directive position at every physical LF or CRLF, including newlines inside comments. It diagnoses non-ASCII characters even in comments under CM-LEX-006. It treats a bare CR as unsupported whitespace. The keyword inventory was checked against the [C23 reference](https://www.cppreference.com/c/keyword).

LLVM 23.1.3 is the SRS reference release. EXT-004 permits the installed LLVM 18.1.3 after target and compatibility verification. The environment smoke test passed with the prescribed flags. Compiler-generated cross-feature compatibility is an M5/M6 verification item.
