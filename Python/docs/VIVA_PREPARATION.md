# Viva preparation

Begin with `make demo`. Then follow `compiler/driver.py:execute` from a source file to assembly. Keep [the student IR](../evidence/showcase/student-ir.txt), [backend IL](../evidence/showcase/backend.ll) and [the executable inspection](../evidence/showcase/executable-inspection.txt) open. Use the walkthrough to demonstrate your understanding and your own contributions accurately. See [AI assistance](AI_ASSISTANCE.md).

| # | Likely question | Answer and code to study |
|---|---|---|
| 1 | What does the compiler produce? | The compulsory CLI produces x86-64 assembly from one self-contained C Minor source. GCC then assembles and links that assembly. See `driver.execute` and `toolchain.emit_assembly`. |
| 2 | Why is C Minor different from C? | It deliberately limits types, declarations and operators. There is no source preprocessing, and operand evaluation order is fixed. See [LANGUAGE](LANGUAGE.md). |
| 3 | What is a token? | A categorized piece of source with its spelling and start/end positions. Inspect `Token` and `Span` in `tokens.py` and `diagnostics.py`. |
| 4 | How do comments affect directives? | A comment never sets the line-token flag. Newlines reset it, including inside a block comment. See `Lexer.advance`, `comment`, `scan` and `token`. |
| 5 | Why scan longest tokens first? | A compound like `<<=` is outside C Minor and must be rejected as a unit. `lexer.py:PUNCTUATION` puts longer forms first. |
| 6 | Why is `-2147483648` rejected as written? | The minus is unary and its literal exceeds 2147483647. `-2147483647 - 1` computes the minimum safely. See `Lexer.token`. |
| 7 | How is precedence implemented? | `Parser.expression` consumes operators at or above the current precedence threshold. Multiplication therefore groups inside addition. |
| 8 | Why is assignment right-associative? | Assignment keeps the same threshold on the RHS so `a=b=5` nests as `a=(b=5)`. Other binary operators increase the RHS threshold and associate left. |
| 9 | What does the AST preserve? | Dataclass nodes preserve structure and spans, including explicit `Group` nodes for parentheses. Inspect `ast_nodes.py` and `Parser.prefix`. |
| 10 | Where does the dangling else attach? | The innermost if consumes its optional else during recursive parsing of the outer if body. See `Parser.read_statement`. |
| 11 | What happens after a syntax error? | `Parser.recover_external` can move to another file-level function and report more errors. It does not return a valid AST after recovery. |
| 12 | When is a function visible? | `Analyzer.run` walks file items in order, and `Analyzer.function` registers the signature before its own body. A forward call to another function needs a preceding prototype. |
| 13 | How does shadowing work? | Lookup begins in the current scope and walks outward. Inner declarations get different IDs. See `Scope.lookup` and `Analyzer.variable`. |
| 14 | Where are parameters visible? | Parameters and the outer function block share a scope. A nested block has its own scope and can shadow a parameter. See `Analyzer.function` and `statement`. |
| 15 | What keeps identifiers stable after analysis? | Each declaration gets a serial symbol identity, and references retain that symbol. The IR uses the identity rather than doing a new name lookup. See `Analyzer.new_symbol`, `resolve`, and `SemanticModel`. |
| 16 | Why can `(x)=3` be valid? | A group preserves the identifier's lvalue annotation. Arithmetic and literals are values, not assignable storage. See `Analyzer.classify`. |
| 17 | What are the return rules? | Int bodies end in an explicit top-level int return; void allows a bare return or fallthrough. See `Analyzer.function` and `statement`. |
| 18 | Why is the student IR independent? | It defines its own blocks, temporaries, storage and terminators before LLVM text exists. See `ir.Module`, `Function` and `Block`. |
| 19 | How is left-to-right order preserved? | `FunctionBuilder.expression` materializes a read into a temporary before the next operand or argument can mutate the slot. |
| 20 | What does assignment evaluate to? | Its RHS is evaluated once, written to storage and retained as the expression's int value. See `FunctionBuilder.expression`. |
| 21 | How does short-circuit work? | `logical_start` branches to the RHS only when needed. The skip path writes 0 or 1; the RHS path normalizes its result. Both join via a merge slot. |
| 22 | Where do break and continue branch? | Break targets the innermost loop exit. While continue targets the condition; for continue targets update. See `FunctionBuilder.loop`. |
| 23 | What does validation catch? | Missing destinations, inconsistent calls and temp definitions, unavailable temps and merge reads on unwritten paths. See `FunctionValidator.check_cfg`, `dominance` and `check_merge_read`. |
| 24 | How is a local lowered to LLVM? | `FunctionEmitter.render` allocates fixed i32 storage in entry. Reads and writes map to load/store. This avoids a fresh stack allocation per loop iteration. |
| 25 | Which LLVM operations preserve signed behavior? | `sdiv`, `srem` and signed relational predicates. A condition uses an i1 zero comparison; value predicates extend to i32. See `FunctionEmitter.instruction`. |
| 26 | How is assembly produced safely? | `emit_assembly` uses structured llc arguments, validates assembly with GNU as and replaces the destination only on success. |
| 27 | What is the ABI here? | System V AMD64 provides register and call conventions. The exported i32 main enters through system startup. LLVM handles native register/stack details. See `llvm_backend.global_name`. |
| 28 | What does ELF inspection prove? | `readelf` reports ELF64, x86-64, executable type and the visible main symbol. Native execution separately checks actual behavior. See `evidence/showcase/executable-inspection.txt`. |
| 29 | What do the CLI modes do? | Check stops after semantics; dump flags emit their named artifact; backend IL mode emits LLVM; normal mode produces assembly. See `driver.command_line` and `execute`. |
| 30 | What do exit codes mean? | Compiler exit 0 is success, 1 source/tool/I/O failure, and 2 command misuse. A compiled program's exit is a separate result. See `driver.main`. |
| 31 | What makes a diagnostic useful? | Category, source file and position, message and related location when available. Failed compilation preserves any older assembly. See `diagnostics.py` and `toolchain.emit_assembly`. |
| 32 | How were native results verified? | The runner compiled each source, assembled, linked and ran it with time bounds. Source-derived expectations are checked by exit value. See `tests.test_native.run_native`. |
| 33 | How was robustness checked? | A seeded 163-input malformed corpus was compiled with five-second timeouts and checked for expected categories, crashes and output integrity. See `tests/robustness.py`. |
| 34 | What are the limits? | No preprocessor or extra types; no recovery inside arbitrary malformed functions; semantics stops at the first error; undefined behavior is outside the runtime guarantee. See [KNOWN_LIMITATIONS](KNOWN_LIMITATIONS.md). |
| 35 | How does Studio obtain real results? | `studio/pipeline.py` adapts existing compiler structures, streams stage events and derives CFG edges from IR terminators. The browser does not implement a second compiler. |
| 36 | Why are edited programs not runnable in Studio? | `studio/server.py` allows native execution only for unchanged digest-verified bundled examples; `runner.py` applies resource bounds. This is a local trust boundary, not a general sandbox. |
| 37 | What do the reported totals establish? | 118 functional cases and 163 robustness cases passed, with 87 of 98 compulsory IDs marked PASS. The 11 remaining IDs need human evidence; successful tests do not prove independent authorship. |
