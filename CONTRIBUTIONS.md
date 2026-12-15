# Contributions and Academic Attribution Ledger

## Team Members & Supplied GitHub Identities
1. **Sakib Mustafa** (`sakib-mustafa-ak`)
   - **Supplied Git Author Identity:** `Sakib Mustafa <147903390+sakib-mustafa-ak@users.noreply.github.com>` (earlier local WSL commits `9f5f1b3`..`ef565a6` used local WSL config `Sakib Mustafa <sakib.mustafa.co@gmail.com>`; commits from C3 integration onward use the supplied noreply identity via per-command `-c` flags).
   - **Assigned Technical Responsibility:**
     - C1 — Architecture and foundation
     - C2 — Lexical analysis
     - C3 — Parser and AST
     - C4 — Semantic analysis and symbol tables
     - C8 — Frontend acceptance and memory-safety verification
     - C9 — Studio integration
     - C10 — Frontend documentation and presentation
2. **Shahedul Islam Bijoy** (`platinum-diode`, display name: `Bij`)
   - **Supplied Intended Git Author Identity:** `Shahedul Islam Bijoy <295977058+platinum-diode@users.noreply.github.com>`
   - **Git Attribution Status:** **PENDING** — Per the Dual GitHub Account Configuration rules, a supplied email establishes the intended Git identity but does NOT establish authorization or personal authorship for agent-generated code. Because Bijoy is not personally authorizing commits in this session, his identity is NOT impersonated; his modules are kept in separate dedicated commits and marked **PENDING** until personally reviewed and authorized.
   - **Assigned Technical Responsibility:**
     - C5 — Independent intermediate representation, IR generation and validation
     - C6 — LLVM lowering
     - C7 — Compiler driver and native toolchain
     - C8 — Backend acceptance, robustness and native verification
     - C10 — Backend documentation and release verification

## Shared Responsibilities & AI Assistance Disclosure
- **Shared:** Integration, final acceptance, documentation, and presentation.
- **Honest AI Disclosure:** Implementation and verification during the autonomous C17 migration are performed by Swarm AI workers (`@repository`, `@foundation`, `@lexer`, `@parser`, `@semantics`, `@ir`, `@backend`, `@driver`, `@testing`, `@studio`, `@documentation` on Gemini 4 Hydrogen (High); `@verifier` on Gemini 4 Carbon (High); `@coordinator`). Assignment of responsibility does not establish personal student authorship; student walkthroughs and faculty review remain open.

See [docs/TEAM_RESPONSIBILITIES.md](docs/TEAM_RESPONSIBILITIES.md) and [docs/COMMIT_RESPONSIBILITY_MAP.md](docs/COMMIT_RESPONSIBILITY_MAP.md).

## Final Migration Attribution Summary (C0–C10)
- **Sakib Mustafa (`sakib-mustafa-ak`):** Verified Git author on all migration commits (`147903390+sakib-mustafa-ak@users.noreply.github.com` on post-Addendum commits; `sakib.mustafa.co@gmail.com` on earlier C0–C3 commits). Assigned C1, C2, C3, C4, C8 (frontend/ASan), C9, C10 (frontend/Studio docs).
- **Shahedul Islam Bijoy (`platinum-diode`):** Intended Git identity `Shahedul Islam Bijoy <295977058+platinum-diode@users.noreply.github.com>` recorded with attribution **PENDING** personal authorization and walkthrough. Assigned C5, C6, C7, C8 (backend/robustness/native), C10 (backend/driver docs & release verification).
- **AI Assistance:** All C0–C10 modules and verification gates were executed by Swarm AI agents with honest disclosure in `C/docs/AI_ASSISTANCE.md` and `docs/COMMIT_RESPONSIBILITY_MAP.md`.
