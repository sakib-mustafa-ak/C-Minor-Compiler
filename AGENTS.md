# C Minor Compiler (Dual Python Reference + C17 Implementation)

Read the local, ignored SRS v1.0 (at `docs/SRS.txt` in the active implementation or the preserved local SRS path) before changing compulsory behavior. Follow its interpretation order and document ambiguities. Keep original specifications (`SRS.txt`, `C_Minor_Compiler_SRS_v1_0.pdf`) out of Git and submission archives.

## Repository Structure

- `Python/` holds the preserved v1.0 behavioral reference (`v1.0` / `49f9be3`). Do not alter `Python/compiler/`, `Python/examples/`, or `Python/studio/examples/` during the C17 migration.
- `C/` holds the primary academic C17 compiler implementation.

## Compulsory Compiler & Backend Rules

- **Language & Architecture:**
  - `Python/` uses Python 3.12 and the standard library only.
  - `C/` uses standard C17 (and POSIX/Linux primitives where needed) with zero Python runtime delegation: the C compiler (`cminorcc`) and its modules must never invoke Python or delegate to `Python/`.
  - Both implementations must keep the handwritten lexer, recursive-descent parser, AST, scoped semantic analysis, independent three-address IR, IR validation, and LLVM lowering independently inspectable.
- **Target & Toolchain:**
  - Target Linux x86-64 System V ELF.
  - Use the installed LLVM `llc` 18.1.3 with `-O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm`. Document release compatibility with real tests.
  - GCC receives only generated assembly or objects. Never preprocess C Minor, use a third-party frontend, translate to C, bypass the student IR, or hardcode example results.
- **Correctness, Determinism & Safety:**
  - Use explicit source spans, stable diagnostics, unique declaration identities, deterministic dumps, and bounded error handling.
  - Capture operand values left to right and lower short-circuiting to explicit branches.
  - Invoke external tools (`llc`, `as`, `gcc`) with argument arrays (`execvp`/subprocess argv) and timeouts (never shell strings). Replace assembly atomically after success and preserve existing output on failure.
- **Code Quality & Verification:**
  - Keep modules focused, names descriptive, and public interfaces reviewable. Add a regression for each corrected compulsory defect.
  - Test valid programs through native execution with reviewed expected exits and no undefined operations.
  - Verify failure exits, diagnostic locations, all minimum input limits, >= 50 distinct functional cases, and >= 100 distinct malformed or mutated inputs with five-second compiler timeouts.
  - Keep `docs/PROJECT_STATUS.md` and `docs/traceability.csv` current with observed outcomes and evidence; mark `PASS` only when the whole requirement is verified. Never attribute `Python/` verification counts to `C/`.

## C17 Migration Workflow & Governance

- Work in isolated git worktrees/branches per phase/agent. Do not touch `main`, tag `v1.0`, or `/home/sakib/projects/C-Minor-Compiler` directly without reviewed integration.
- Every milestone requires an independent read-only verifier gate confirming builds, tests, clean offline reproduction, and sanitizer/robustness evidence before acceptance.
- Record AI assistance, reused material, and licenses accurately. Students must participate in and explain each compulsory implementation. Request student review before accepting each milestone.
- Commit reviewed changes only. Keep secrets, SRS documents, and `build/` transient artifacts out of Git. Never force-push, rewrite history, or push unreviewed changes.
- Completion requires a clean offline reproduction, all compulsory checks, review of student ownership, and evidence from source through native executable. Start Studio only after compulsory verification and critical fixes.
