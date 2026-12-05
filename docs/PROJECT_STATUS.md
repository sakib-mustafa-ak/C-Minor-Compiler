# Project status

| Milestone | Status | Evidence |
|---|---|---|
| M1 | Environment verified | Existing evidence in evidence/environment/ and the rerun in evidence/m2/environment.txt. |
| M2 | Approved by the student after the architectural and targeted audit review. | 17 unittest methods passed across 219 distinct inputs. The targeted audit passed 79 of 79. See docs/M2_REVIEW.md and evidence/m2/audit.json. See evidence/m2/tests.txt, tokens.txt, ast.txt and diagnostic.txt. |
| M3 | Technically approved to proceed based on implementation and verification evidence. | 74 distinct semantic cases and 24 suite methods passed. See docs/M3_REVIEW.md and evidence/m3/. |
| M4 | Technically approved based on reported IR and validation evidence. | 31 regression methods passed and the boundary fixture passed the IR CLI. See docs/M4_REVIEW.md and evidence/m4/. |
| M5 | Technically approved from reported native, regression, boundary, determinism and failure evidence. | 42 native cases, 40 suite methods, complete showcase and full-pipeline boundary. See docs/M5_REVIEW.md and evidence/m5/. |
| M6 | Technically approved based on the reported verification and staging evidence. | 118 functional cases, 163 timed robustness cases, 42 regression methods and a network-denied clean-copy verification. See docs/M6_REVIEW.md and evidence/m6/. |
| M7 | Technically and visually approved for the showcase freeze. | See docs/M7_REVIEW.md and evidence/studio/ for browser, integration and regression evidence. |
| M8 | v1.0 showcase package frozen. Academic acceptance pending. | Submission manifest, presentation, student checklist and viva preparation. |

Python 3.12.3, LLVM 18.1.3, GCC 13.3.0 and GNU Binutils 2.42 were verified locally. LLVM 18.1.3 compatibility was verified with compiler-generated LLVM IR and 42 native execution cases. The 98-row traceability ledger records the individual evidence and outstanding checks.

## M2 review

1. Run `python3 -m unittest discover -s tests -v` from the repository root. Run `python3 -m tests.capture_frontend` to reproduce the token, AST and diagnostic artifacts.
2. Walk through lexer positions in compiler/lexer.py. Predict the tokens and columns for `int/**/x` and explain why a directive marker after a comment spanning a newline starts a directive.
3. Walk through compiler/parser.py. Predict how `a = b = c + d * 2` nests and change a precedence test to check your prediction. Explain where the parser distinguishes an unnamed prototype parameter from an unnamed definition parameter.
4. Inspect evidence/m2/ast.txt. Follow the for-loop initializer, update, and call in the body to their original source spans. Verify that the failed directive example identifies line 2, column 1.

## Open work

No failing M2 tests remain. Syntax recovery is bounded at file-level function boundaries and can miss later errors inside the same malformed function. The parser currently caps active statement/expression nesting at 128. The combined capacity fixture compiled, assembled, linked and executed with exit 0. Timed malformed-input robustness and clean-copy offline verification passed. Human and course-policy review remain open.

AI assistance includes SRS review, planning, drafting M2 code and tests, auditing the front end, fixing two lexer defects, and capturing evidence. The student approved proceeding from M2 after reviewing the reported audit and regression evidence. The assistant produced that evidence. Personal implementation and the compulsory ownership walkthrough still require separate evidence.

M3 AI assistance included semantic design, drafting the analyzer and CLI, authoring fixtures, running tests and generating reports. The student technically approved M3 based on the reported implementation and verification evidence. Independent source inspection and student ownership verification remain outstanding.

M4 AI assistance covered design, code, tests, verification evidence and documentation. Independent student ownership verification remains open. The student technically approved M4 based on the reported IR, evaluator, validator, regression and boundary evidence. This does not constitute independent source inspection or ownership verification.

M5 AI assistance covered LLVM lowering, CLI integration, tests, source-derived expected results, evidence and documentation. Technical approval was granted. Independent student source inspection and ownership verification remain pending.

M6 AI assistance covered the adversarial audit, two defect fixes and regressions, verification, documentation and staging. Machine-assisted audits do not constitute personal student implementation or ownership review. The student technically approved M6 for its milestone commit. Independent inspection, student ownership and academic acceptance remain outstanding.

M6 was committed as `439ca47b79dcc8ff2f7431e6a7a3a55fecb6b03b`. The existing `build/submission` copy was preserved and its 116 listed SHA256 checksums verified. The Studio and release documents were prepared on `feature/studio`. The compulsory compiler implementation and tests match the M6 baseline.
