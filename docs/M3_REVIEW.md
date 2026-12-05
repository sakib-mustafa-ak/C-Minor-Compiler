# M3 semantic review

The approved front end was committed as `7669baa` after its 17-method suite passed across 219 distinct source inputs. The staged diff passed whitespace validation and checks for restricted SRS files and recognizable credential patterns. The M3 working tree adds compiler/semantics.py, compiler/symbols.py, compiler/driver.py and the executable cminorcc. The lexer, parser and AST are unchanged from that commit.

## Reproduce

```bash
python3 -m tests.run_frontend_tests > evidence/m3/frontend-regression.txt 2>&1
python3 -m unittest discover -s tests -v > evidence/m3/suite.txt 2>&1
python3 -m tests.test_semantics > evidence/m3/semantic-cases.json
python3 -m tests.capture_semantics
git diff --check
```

The full suite passed all 24 methods. The semantic case report contains 25 distinct positive and 49 distinct negative inputs, all passing their expected results. Additional assertions inspect annotations, stable identities, jump targets, related locations, dump determinism and actual CLI behavior. CLI tests placed a trap executable named llc on PATH. Both semantic actions left the trap untouched, created no assembly and preserved a pre-existing .s byte for byte.

The combined fixture passed `cminorcc --check` with exit 0 and empty stdout and stderr. It contains 32,768 bytes, 5,200 non-EOF tokens, 16 nested blocks with an expression nested 16 levels, 32 definitions, six parameters per helper, 64 declarations in one block and a 2,048-character longest line. This is semantic-stage evidence.

| Case | Expected | Observed |
|---|---|---|
| Call before later definition | NAME_ERROR at 1:23 | NAME_ERROR at 1:23 |
| Conflicting arity | TYPE_ERROR at 1:17 | TYPE_ERROR at 1:17 |
| Function-body local duplicates a parameter | NAME_ERROR at 1:18 | NAME_ERROR at 1:18 |
| Reference to for local after the loop | NAME_ERROR at 1:48 | NAME_ERROR at 1:48 |
| Local hides direct callee | CALL_ERROR at 1:56 | CALL_ERROR at 1:56 |
| Void argument | CALL_ERROR at 1:64 | CALL_ERROR at 1:64 |
| Int function ends in if with returns | RETURN_ERROR at 1:16 | RETURN_ERROR at 1:16 |
| Duplicate main definition | NAME_ERROR at 1:31 | NAME_ERROR at 1:31 |

The JSON contains the source, expected and observed category, location, severity and actual message for every case. The CLI demonstration independently produced NAME_ERROR at examples/invalid-forward-call.cm:2:12.

## Walkthrough

1. In [Analyzer.run](../compiler/semantics.py#L34), follow the source-order loop into [Analyzer.function](../compiler/semantics.py#L49). It checks a declaration against what is already visible and registers that declaration before visiting its body. This lets a function call itself while preventing undeclared forward calls. At end of file, the same table is checked for a definition of main and unresolved prototypes. Add a prototype before the diagnostic demo's main and predict the change.
2. In [Analyzer.variable](../compiler/semantics.py#L83), identity allocation and redeclaration checks operate on the current scope. [Scope.lookup](../compiler/symbols.py#L20) searches outward until it finds a match. In the recorded dump, main's outer n is #4 and the inner n is #5. The grouped assignment target at 10:10 resolves to #5. The return expression at 16:12 resolves to #4. The for-body n has a third identity, #7. The bump prototype, definition and both calls refer to #1.
3. In [Analyzer.expression](../compiler/semantics.py#L175), follow the postorder work stack and [classify](../compiler/semantics.py#L193). Grouping preserves an identifier's lvalue and symbol, while the result of assignment is an int value. The symbol reference for a direct callee is stored separately from the call expression's result. M4 can consume those bindings and the recorded jump targets directly.

## Remaining work and disclosure

The semantic analyzer reports the first semantic error. It performs no definite-initialization or termination proof. Explicit lowering of void fallthrough, branches and calls and all native execution checks remain pending, along with the other CLI actions. The current traceability ledger contains 98 compulsory IDs, with 20 PASS, 14 REVIEW_REQUIRED and 64 NOT_STARTED.

AI assistance includes the design, drafting the semantic modules and CLI, authoring and running the tests and recording evidence. The student approved M2 based on its audit and regression evidence. The student technically approved M3 based on the reported implementation and verification evidence. Independent source inspection and the compulsory ownership walkthrough remain outstanding.
