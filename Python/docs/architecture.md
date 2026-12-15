# Compiler architecture

Source → tokens → AST → semantic model → three-address IR → LLVM IR → assembly → object → ELF executable

## Module contracts

| Module | Interface and responsibility |
|---|---|
| diagnostics, tokens | Immutable positions and half-open spans, structured source diagnostics, immutable tokens with original spelling. |
| lexer | `lex(source, path) -> tuple[Token, ...]`. Ends with EOF for lookahead. Raises `SourceError` on lexical failure. |
| parser, ast_nodes | `parse(tokens) -> Program`. Reports bounded syntax diagnostics via `SourceError`. Dump helpers return stable text. Group nodes preserve parentheses. |
| semantics, symbols | `analyze(program) -> SemanticModel`. Traverse file declarations in source order, reconcile definitions, record nested scopes and retain expression categories, lvalue status and resolved declarations. |
| ir, ir_generator, ir_validator | `generate_ir(model) -> ir.Module` and `validate_ir(module)`. Immutable function and block definitions, structured instructions, variable storage and explicit terminators. See the [instruction reference](IR_REFERENCE.md). |
| llvm_backend | `emit_llvm(module) -> str` consumes validated student IR using i32, signed operations, i1 branch conditions and zero-extension for int booleans. See [LLVM lowering](LLVM_LOWERING.md). |
| driver | `main(argv) -> int` dispatches all compulsory actions. toolchain.py reports the installed LLVM version, invokes llc and validates assembly before atomic publication. See the [CLI reference](CLI.md). |

Capture operands before evaluating subsequent side effects. Use branches for logical operators, with both paths storing a normalized result in a compiler-owned slot before joining. A loop carries explicit break and continue destinations. For-loop continue targets the update block. The generator skips statements after a terminating path and discards disconnected blocks. The validator checks definition order and dominance and rejects a merge read that can be reached without a write. llvm_backend owns LLVM-specific formatting and mapping.

## Semantic output contract

`SemanticModel` retains the program and indexes analysis by the identity of nodes from that AST. The numeric symbol and scope identities come from source traversal order and are deterministic for the same program. Python object identities serve only as index keys.

- `declaration(node)` resolves each function declaration or definition, named parameter, and local to its symbol. Compatible function declarations share a symbol, with the definition retained on that symbol.
- `expression(node)` gives the int or void result category, modifiable-lvalue flag, and underlying variable symbol for identifier lvalues. Groups preserve all three. A name in direct callee position is a function designator. Its reference is available in `references[id(call.callee)]`.
- `jump_targets[id(jump)]` identifies the innermost loop AST node for break or continue. The loop's own syntax tells the IR generator which continuation point to construct.
- Scope records retain lexical parents and all final bindings for inspection. Use the recorded reference for a particular occurrence in IR generation. Looking up a spelling in a final scope table could resolve a declaration introduced after the occurrence.

The parameter scope and outermost body share a scope. Nested blocks and for statements introduce child scopes. A local becomes visible at its declarator before its initializer. Calls and variables use the same lexical lookup, so a local can hide a function and make a call invalid. Discarded expressions, including for initializer and update expressions, accept void results. A void function may fall through. M4 will materialize its implicit return when constructing the CFG.

## Interpretation and compatibility

The grammar permits an empty translation unit syntactically. The semantic pass enforces the required main definition. Parameter counts and assignment target validity also belong to semantics. Unsupported forms get a feature diagnostic when recognizable. General malformed syntax gets a syntax diagnostic.

The lexer resets directive position at every physical LF or CRLF, including newlines inside comments. It diagnoses non-ASCII characters even in comments under CM-LEX-006. It treats a bare CR as unsupported whitespace. The keyword inventory was checked against the [C23 reference](https://www.cppreference.com/c/keyword).

LLVM 23.1.3 is the SRS reference release. EXT-004 permits the installed LLVM 18.1.3 after target and compatibility verification. The environment smoke test passed with the prescribed flags. M5 verified compiler-generated IL through the installed backend and native execution. Independent release verification remains in M6.

The finalized [Studio design](studio-design.md) is recorded for later implementation.
