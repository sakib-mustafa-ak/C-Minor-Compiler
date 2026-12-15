# AI Assistance, Attribution & Ownership Disclosure

## Honest Swarm AI Disclosure

During the C17 migration (`migration/c17-compiler`), autonomous Swarm AI agents designed, implemented, tested, and verified the C17 compiler codebase, test suites, Studio integration, and documentation:
- **Worker Agents:** `@repository`, `@foundation`, `@lexer`, `@parser`, `@semantics`, `@ir`, `@backend`, `@driver`, `@testing`, `@studio`, `@documentation` running on `gemini-4-hydrogen-high` (Gemini 4 Hydrogen (High)), orchestrated by `@coordinator`.
- **Independent Verifier Agents:** `@verifier` running on `gemini-4-carbon-high` (Phases C0–C4) and `gemini-4-neon-high` (Phases C5–C10, after 429 quota limits).
- **Preserved Reference (`Python/`):** The v1.0 Python behavioral reference (`v1.0` / `49f9be3`) was previously created with Codex assistance and left untouched during C17 migration.
- **Course Fixtures:** Appendix B test cases originate from the local course SRS specification.

## Team Attribution & Pending Obligations

| Member | ID | GitHub | Supplied Git Identity | Assigned Technical Responsibility | Attribution Status |
|---|---|---|---|---|---|
| **Sakib Mustafa** | `232-115-234` | `sakib-mustafa-ak` | `Sakib Mustafa <147903390+sakib-mustafa-ak@users.noreply.github.com>` | C1 Foundation, C2 Lexer, C3 Parser/AST, C4 Semantics/Symbols, C8 Frontend/ASan, C9 Studio, C10 Frontend Docs & Presentation | **Personal walkthrough & sign-off pending** |
| **Shahedul Islam Bijoy** | `232-115-239` | `platinum-diode` | `Shahedul Islam Bijoy <295977058+platinum-diode@users.noreply.github.com>` | C5 IR & Validator, C6 LLVM Backend, C7 Driver & Toolchain, C8 Backend/Robustness/Native, C10 Backend Docs & Release Verification | **Git attribution & walkthrough PENDING** |

- **Git Identity Honesty:** Because Shahedul Islam Bijoy did not personally authorize commits in this session, his Git identity was **never impersonated**. C5, C6, and C7 modules were committed under Sakib Mustafa's identity in dedicated separate commits with Bijoy's attribution explicitly marked **PENDING** in [CONTRIBUTIONS.md](../../CONTRIBUTIONS.md), [docs/TEAM_RESPONSIBILITIES.md](../../docs/TEAM_RESPONSIBILITIES.md), and [docs/COMMIT_RESPONSIBILITY_MAP.md](../../docs/COMMIT_RESPONSIBILITY_MAP.md).
- **No Unsubstantiated Authorship Claim:** Technical verification (all 118 acceptance, 163+17 robustness, 146 differential, ASan/UBSan/LSan, and 8/8 Studio tests) does **not** establish personal student authorship. Accordingly, `C/docs/TRACEABILITY.csv` keeps **11** academic/human-review items honestly marked `REVIEW_REQUIRED` until both students complete their live walkthroughs and course staff sign off.
