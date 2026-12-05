# Implementation and verification plan

| Milestone | Objective and review evidence | SRS families |
|---|---|---|
| M1 | Confirm installed toolchain and rerun the Appendix C smoke test. | SCP, EXT, NFR |
| M2 | Inspect lexer token boundaries, parser precedence, statement forms, AST spans and diagnostic recovery. | LEX, SYN, EXP, STM, DIA |
| M3 | Walk through scopes, declaration identity, function visibility, call and return checks. | LANG, SEM, EXP, STM, DIA |
| M4 | Inspect IR CFG, validator, short-circuiting, break/continue and operand capture. | IR, EXP, STM |
| M5 | Inspect independent LLVM lowering. Run source through llc, assembly, linking and native execution. Verify driver failure paths and output preservation. | CG, CLI, EXP, DIA, SCP |
| M6 | Run functional, boundary and robustness suites. Finish traceability, guides, disclosures and reproducibility review. | NFR, VER, DEL, CHG |
| M7 | Optionally add Studio once the baseline passes. | CHG |
| M8 | Inventory submission artifacts and prepare the evidence-based live demonstration. | DEL, VER |

At each milestone, have the student explain representative code paths, inspect tests and review open issues before acceptance and commit.

## Coverage strategy

- M2 covers all Appendix A production alternatives, operators, associativity, CRLF, spans, comment boundaries, malformed tokens and representative exclusions. Tests inspect AST shape directly.
- M3 adds exact diagnostic codes and locations for invalid names, scopes, signatures, arguments, control flow and returns.
- M4 inspects CFG and deliberately malformed student IR. M5 verifies expected native exits, including left-to-right side effects, short-circuiting, recursion, signed division and six-argument calls. Expected results are derived by hand and reviewed by students.
- M5 exercises command-line misuse, stderr/stdout separation, output preservation, missing backend and shell metacharacters in filenames. Assemble only generated .s and link only .o.
- M6 runs at least 50 distinct functional cases and at least 100 deterministic distinct malformed or mutated inputs with five-second compiler timeouts. Native executables also get finite timeouts. Record observed commands, status, diagnostics and evidence in machine-readable and human-readable reports.
- Exercise real valid boundaries of 32 KiB, 4,000 tokens, 16 nested blocks and expressions, 32 definitions, six parameters, 64 locals per block and 2,048-character lines. Check combined nesting and repeat runs for deterministic dumps and assembly. Validate full pipeline behavior before granting NFR PASS.
