# C Minor Compiler — Frozen Interface Contracts (Phase C1)

All public interfaces between C17 compiler stages are frozen in `C/include/*.h`. Downstream phases (C2–C8) implement against these headers without breaking binary/source compatibility.

## 1. Foundation (`common.h`, `arena.h`, `strbuf.h`, `source.h`, `diagnostics.h`)
- **Constants (`common.h`):**
  - `CM_MAX_SOURCE_BYTES` (`1048576u`), `CM_MAX_NESTING` (`128u`), `CM_MAX_PARAMS` (`6u`), `CM_TOOL_TIMEOUT_SEC` (`15`), `CM_TARGET_TRIPLE` (`"x86_64-pc-linux-gnu"`), `CM_VERSION` (`"cminorcc 2.0.0-c17 (C Minor SRS 1.0)"`).
  - `CmResult`: `CM_OK`, `CM_ERR_SOURCE`, `CM_ERR_IO`, `CM_ERR_LIMIT`, `CM_ERR_BACKEND`, `CM_ERR_INTERNAL`, `CM_ERR_COMMAND`, `CM_ERR_OOM`.
  - Overflow-checked helpers: `cm_checked_add`, `cm_checked_mul`.
- **Diagnostics (`diagnostics.h`):**
  - `CmPosition { offset, line, column }` (1-based line/column), `CmSpan { path, start, end }`, `cm_span_through`.
  - `CmDiagCode` covers all 15 SRS categories (`LEXICAL_ERROR` through `INTERNAL_ERROR`).
  - `cm_diags_format` renders:
    - `<path>:<line>:<col>: error [<CODE>]: <msg>` when `has_span` is true
    - `<path>: error [<CODE>]: <msg>` when only `path` is present
    - `cminorcc: error [<CODE>]: <msg>` otherwise
- **Source Loading (`source.h`):**
  - `cm_source_load_file`: opens with `O_RDONLY | O_NONBLOCK`, requires `S_ISREG` via `fstat` (rejecting FIFOs, directories, and devices without blocking), reads at most `CM_MAX_SOURCE_BYTES + 1` bytes, and emits `CM_DIAG_LIMIT_ERROR` at `1:1` when oversized.
  - `cm_source_from_memory`: enforces the same `CM_MAX_SOURCE_BYTES` cap and preserves exact byte length `len` with trailing NUL sentinel.

## 2. Front-End Contracts (`tokens.h`, `lexer.h`, `ast.h`, `parser.h`)
- **Lexer (`tokens.h`, `lexer.h`):**
  - `CmTokenKind`: `CM_TOK_EOF`, `CM_TOK_IDENTIFIER`, `CM_TOK_INTEGER`, 9 keywords (`CM_TOK_KW_INT`..`CM_TOK_KW_RETURN`), and 21 punctuators/operators (`{ } ( ) ; , + - * / % < <= > >= == != ! && || =`).
  - `cm_lex(src, out, diags)`, `cm_tokens_dump(tokens, out)`, `cm_tokens_destroy(tokens)`.
- **Parser & AST (`ast.h`, `parser.h`):**
  - `CmAstKind`: 18 tagged union node kinds (`CM_AST_PROGRAM`..`CM_AST_ASSIGN`), each carrying `uint32_t id`, `CmAstKind kind`, and `CmSpan span`.
  - `CmCategory`: `CM_CAT_INT`, `CM_CAT_VOID`.
  - `cm_parse(tokens, out, diags)`, `cm_ast_dump(prog, out)`, `cm_ast_destroy(prog)`.

## 3. Semantics, IR, Backend, Toolchain, Driver
- **Semantics (`symbols.h`, `semantics.h`):**
  - `CmSemanticModel` provides scopes (`CmScope`), symbols (`CmSymbol`), identifier references (`CmReference`), and `O(1)` arrays indexed by `node->id` (`expr_info`, `decl_symbol`, `ref_by_node`, `jump_target`, sized `node_count`).
  - `cm_analyze(prog, out, diags)`, `cm_symbols_dump(model, out)`, `cm_semantics_destroy(model)`.
- **IR (`ir.h`, `ir_generator.h`, `ir_validator.h`):**
  - `CmIrOperand` (`CONSTANT` / `TEMP`), `CmIrSlot` (`PARAM` / `LOCAL` with positive symbol ID; `MERGE` with negative ID), `CmIrInst` (`READ`, `WRITE`, `UNARY` [`+`,`-`,`!`,`truth`], `BINARY` [`+`,`-`,`*`,`/`,`%`,`<`,`<=`,`>`,`>=`,`==`,`!=`], `CALL`), `CmIrTerm` (`JUMP`, `BRANCH`, `RETURN`).
  - `cm_ir_generate`, `cm_ir_validate`, `cm_ir_dump`, `cm_ir_destroy`.
- **Backend & Toolchain (`llvm_backend.h`, `toolchain.h`, `driver.h`):**
  - `cm_llvm_emit(mod, out, diags)` emits textual LLVM IR for `x86_64-pc-linux-gnu`.
  - `cm_llvm_version`, `cm_write_text_atomic`, `cm_emit_assembly`, and `cm_driver_main(argc, argv)`.
