# Verification methodology and results

The functional acceptance report counts **118 distinct source programs** by source text, deduplicated across the positive and negative sets. The boundary fixtures represent different test dimensions. Per-stage checks, repeated determinism runs, historical fixtures, the separate robustness corpus and CLI-only failure injections are excluded from that count.

- **59 positive native cases** compiled to assembly, assembled, linked, and executed successfully, including all Appendix B positives. Every native process exited 0. The runner uses five-second timeouts for compilation, assembly, linking and execution. GCC receives only the generated assembly and object inputs.
- **59 negative source cases** invoked the normal assembly action and checked exit 1, exact diagnostic starting line, column and category, silent stdout and unchanged sentinel assembly. Appendix B.5 source cases are directly included or covered by equivalent semantic cases; missing backend and unwritable destination are separate process tests.
- **163 known-invalid robustness cases** passed with zero timeouts, crashes, unexpected accepts or artifact failures. The seed 20261207 controls input ordering. The corpus uses deliberately invalid/truncated inputs, with an independent expected error category for each. The report stores the input as readable text and lossless base64, plus the actual diagnostics, duration, timeout, crash and output state. Half the cases start with an assembly sentinel. The other half require no .s to be created.
- **42 regression methods** passed in the clean-copy run. The total includes native and negative acceptance methods and direct tests of the lexer, parser, semantics, IR and driver.

[Functional acceptance JSON](../evidence/m6/acceptance.json) · [Robustness JSON](../evidence/m6/robustness.json) · [Clean-copy verification log](../evidence/m6/clean-copy.txt)

## Student review of expected values

Each row is a set of source-level expectations. The harness compares full int results inside the source where needed before converting a pass to process exit 0. The native oracle never calls the IR evaluator. Final student review of these expectations remains pending.

| Source group | Expected outcome and derivation |
|---|---|
| Appendix B.1–B.4 | Precedence gives 16; factorial of 5 is 120; skipping 3 gives 12 and `touched` stays 0; noop returns void and 19 + 23 gives 42. |
| Arithmetic, comparisons and signed limits | Precedence case is 11; comparison and negation sum is 5; signed division truncates toward 0 and remainder follows the dividend sign; the derived INT_MIN plus INT_MAX equals -1. |
| Assignment and sequencing | Operand capture gives 5 and argument capture gives 13. Chained assignments give 79 from sum 7 and final x=4, y=5. Nested calls give 8 by using the old x at each first argument. |
| Short-circuit cases | Both skipped assignments leave x=0, skipped calls give 1 with no call, the taken calls normalize to 2 in total, nested logic yields 71, and the value captured before a logical join yields 4. |
| Scope and control flow | The shadowing checks finish with restored outer values; nested loop score is 4; all three early-return routes sum to 24. All for alternatives count two iterations with an explicit break. |
| Calls, returns and arity | Direct recursion gives 120; mutual recursion gives 11; six arguments sum to 21; void cases return to an int main that checks 6; the arity group uses sums of squares 0, 1, 5, 14, 30, 55 and 91. |
| Demonstration and native identifiers | Arithmetic checks 11; the main showcase checks 5, 13, loop total 5, untouched short-circuit state and factorial 120. A user function named `_start` and functions named `exit` and `puts` stay independent of host symbols. |
| Resource fixtures | All resource programs return 0, including the combined fixture, standalone byte/token/nesting/function/local/line minima, the source cap and 126 nested parenthesized expressions at the active-parser boundary. |

## Coverage and failure handling

Appendix A functions and blocks, statement alternatives, operator tiers and calls are exercised in frontend shape tests plus native source tests. All supported operators and both comment styles are exercised. The negative suite checks prototypes, visibility, types, lvalues, arity, entry point and return constraints. Directive and malformed token variants and exact spans are covered in the M2 audit and M6 robustness corpus. The lexical input bound and parser cap are tested on both sides using native fixtures and controlled rejections.

The backend suite runs permission checks as a non-root user. It exercises unavailable tools, invalid LLVM IR, malformed assembly, missing output, absent exported entry symbol, missing and unwritable directories, rename failure, literal handling of shell characters, no-backend stage actions, and unchanged assembly after invalid sources. M6 added a named-pipe regression and an unexported-main regression. Repeated textual and assembly dumps are compared under identical stable source paths. [M2 audit](../evidence/m2/audit.json) · [Driver tests](../tests/test_cli_backend.py) · [Assembly comparisons](../evidence/m5/determinism.txt)
