# Commit Responsibility Map (`migration/c17-compiler`)

| Phase | Technical Responsibility | Key Files | Responsible Member | Commit Hash | Git Author | Actual Agent / Contributor | Verifier Verdict | Pending Attribution / Obligations |
|---|---|---|---|---|---|---|---|---|
| C0 | Repository audit & Python/C separation | `Python/`, `C/Makefile`, root `Makefile`, `README.md`, `AGENTS.md` | Shared (Sakib + Bijoy) | `9f5f1b3`, `c590f7a` | `Sakib Mustafa <sakib.mustafa.co@gmail.com>` | AI `@repository` + `@coordinator` (Hydrogen) | **PASS** (`@verifier`) | Student review pending |
| C1 | Architecture, frozen headers & foundation | `C/include/*.h`, `C/src/{arena,strbuf,source,diagnostics}.c`, `C/docs/*.md`, `C/docs/TRACEABILITY.csv` | Sakib Mustafa | `488af5e`, `1db4052` | `Sakib Mustafa <sakib.mustafa.co@gmail.com>` | AI `@foundation` + `@coordinator` (Hydrogen) | **PASS** (`@verifier`) | Sakib personal walkthrough pending |
| C2 | C17 Lexer & tokens | `C/src/{tokens,lexer}.c`, `C/tests/lexer/test_lexer.c` | Sakib Mustafa | `7d28a46` | `Sakib Mustafa <sakib.mustafa.co@gmail.com>` | AI `@lexer` (Hydrogen) | **PASS** (`@verifier`) | Sakib personal walkthrough pending |
| C6 | C17 LLVM backend lowering | `C/src/llvm_backend.c`, `C/tests/backend/test_backend.c` | Shahedul Islam Bijoy (`platinum-diode`) | `1736336` | `Sakib Mustafa <sakib.mustafa.co@gmail.com>` | AI `@backend` (Hydrogen) | **PASS** (`@verifier`) | Bijoy Git identity/attribution & walkthrough **PENDING** |
| Build | Wire C2 + C6 into `C/Makefile` | `C/Makefile` | Shared integration | `00553a2` | `Sakib Mustafa <sakib.mustafa.co@gmail.com>` | AI `@coordinator` | **PASS** (`make -C C test` & `sanitize`) | — |
| C3 | C17 Parser & AST | `C/src/{ast,parser}.c`, `C/tests/parser/test_parser.c` | Sakib Mustafa | `ef565a6` | `Sakib Mustafa <sakib.mustafa.co@gmail.com>` | AI `@parser` (Hydrogen) | **PASS** (`@verifier`) | Sakib personal walkthrough pending |
