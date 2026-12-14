# M2 targeted review

Run from the repository root.

```sh
python3 -m tests.test_m2_audit > evidence/m2/audit.json
python3 -m tests.run_frontend_tests > evidence/m2/tests.txt 2>&1
python3 -m tests.capture_frontend
git diff --check
```

The targeted audit passed 79 of 79 distinct inputs with zero failures. Across the original and targeted tests, 17 unittest methods passed, with 219 distinct source texts counted at lexer entry. Repeated uses of the same source text within or across methods count once. The audit JSON contains the independent expected result and actual observation for every targeted case. Diagnostic locations include both start and exclusive end positions.

## Lexer walkthrough

[Lexer.advance](../compiler/lexer.py#L45) resets the line's token flag on LF, including the LF in CRLF or within a comment. [Lexer.scan](../compiler/lexer.py#L130) consumes whitespace and both comment forms before token matching. Neither whitespace nor a comment marks the line as having a token. [Lexer.token](../compiler/lexer.py#L90) marks the flag after a successful token. The directive diagnostic reads that flag when it encounters a directive marker.

| Audit input | Expected category and start | Observed category and start |
|---|---|---|
| `#include <stdio.h>` | UNSUPPORTED_PREPROCESSING_DIRECTIVE 1:1 | UNSUPPORTED_PREPROCESSING_DIRECTIVE 1:1 |
| Two spaces, tab, then `#define` | UNSUPPORTED_PREPROCESSING_DIRECTIVE 1:4 | UNSUPPORTED_PREPROCESSING_DIRECTIVE 1:4 |
| `/* hi */#if 0` | UNSUPPORTED_PREPROCESSING_DIRECTIVE 1:9 | UNSUPPORTED_PREPROCESSING_DIRECTIVE 1:9 |
| `x /* hi */ #endif` | LEXICAL_ERROR 1:12 | LEXICAL_ERROR 1:12 |
| `x /*` then LF, then `*/#pragma once` | UNSUPPORTED_PREPROCESSING_DIRECTIVE 2:3 | UNSUPPORTED_PREPROCESSING_DIRECTIVE 2:3 |
| `x /*` then CRLF, then `*/%:define N 1` | UNSUPPORTED_PREPROCESSING_DIRECTIVE 2:3 | UNSUPPORTED_PREPROCESSING_DIRECTIVE 2:3 |
| `x %:define X` | LEXICAL_ERROR 1:3 | LEXICAL_ERROR 1:3 |
| `x` and backslash before LF or CRLF | UNSUPPORTED_LINE_SPLICING 1:2 | UNSUPPORTED_LINE_SPLICING 1:2 |
| `x <<=` | UNSUPPORTED_FEATURE 1:3 | UNSUPPORTED_FEATURE 1:3 |
| `x 0x1p+2` | UNSUPPORTED_FEATURE 1:3 | UNSUPPORTED_FEATURE 1:3 |
| `int bool;` | UNSUPPORTED_FEATURE 1:5 | UNSUPPORTED_FEATURE 1:5 |
| `int naïve;` | LEXICAL_ERROR 1:7 | LEXICAL_ERROR 1:7 |

The audit asserts full offending spans for compound operators and number-like forms. It also checks that directive-looking text in either kind of comment is ignored and that `a/**/b` produces separate identifiers at columns 1 and 6. Two lexer defects were corrected. Middle-of-line `##` and `%:%:` previously diagnosed just their first marker. Quoted scanning previously skipped a backslash immediately before a newline when another backslash preceded it. Regression cases verify complete compound spans and the splice diagnostic, including LF and CRLF inside a quoted form.

## Parser walkthrough

[Parser.expression](../compiler/parser.py#L202) passes the current operator's precedence into the right-side parse for assignment. The right side can therefore consume another assignment at equal precedence. For every other binary operator the right side requires higher precedence, so equal-precedence operators combine on the left. Parentheses create a group node, and assignment construction leaves target validation to semantics.

| Input | Observed tree, equal to expected |
|---|---|
| `a = b = 5` | `(= a (= b 5))` |
| `a - b - c` | `(- (- a b) c)` |
| `a + b * c` | `(+ a (* b c))` |
| `(a + b) * c` | `(* (group (+ a b)) c)` |
| `a \|\| b && c` | `(\|\| a (&& b c))` |
| `!a == b` | `(== (! a) b)` |
| `a = (b = c)` | `(= a (group (= b c)))` |
| `f(g(1), h(2))` | `(call f (call g 1) (call h 2))` |

The parser accepted syntactically shaped assignments to `(a + b)` and `f()`. The audit also confirmed nearest-if else binding, all eight presence combinations of for components with four additional declaration-initializer alternatives, empty statements, mixed named and unnamed prototype parameters, `f(void)` declarations and definitions, and rejection of `f()` declarations. [Parser.program](../compiler/parser.py#L63) retains errors after recovery. The audit recovered across a valid intervening definition, reported errors on lines 1 and 3, and returned no AST.

## Scope of verification

The boundary fixture contains 32,768 ASCII bytes, 5,200 non-EOF tokens, 16 nested blocks with 16 parenthesized expression levels, 32 definitions, six parameters per helper and 64 declarations in one block. Its longest line is 2,048 characters. The fixture passed front-end checks. Full-pipeline verification remains pending.

Recovery synchronizes at recognizable file-level function headers and can miss additional errors inside one malformed function. The parser bounds active recursive statement and expression parsing at 128 and reports up to eight recovered errors. The 98 unique compulsory IDs were cross-checked against the local SRS. CLI dump behavior and failure protection remain open where requirements span the driver.

AI assistance covered the audit, lexer fixes, regression tests and evidence preparation. The student approved the M2 commit and M3 implementation after reviewing the reported audit and regression evidence.
