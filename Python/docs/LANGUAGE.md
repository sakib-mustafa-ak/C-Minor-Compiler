# Course C Minor language profile

The only object and parameter type is signed 32-bit `int`. A function returns `int` or `void`. Every declared function needs a compatible definition in the single translation unit, and the entry point is exactly one `int main(void)` definition. Zero-parameter declarations and definitions use `(void)`; zero-argument calls use `()`. A function can call a preceding declaration, including its own signature while its body is analyzed.

## Grammar summary

The notation below uses brackets for optional phrases, braces for repetition, and backticks for source text.

| Construct | Accepted form |
|---|---|
| Translation unit | A sequence of function prototypes and definitions |
| Function prototype | Return type, name, `(` parameter list `)`, `;` |
| Function definition | Return type, name, `(` parameter list `)`, block |
| Parameter list | `void` alone or one to six comma-separated `int` entries. Parameter names are optional in prototypes and required in definitions. |
| Block | `{` followed by a mixture of local declarations and statements, then `}` |
| Local declaration | `int` name [ `=` expression ] `;` |
| Expression statement | [ expression ] `;` |
| Conditional | `if (` expression `)` statement [ `else` statement ]; else binds to the closest unmatched if. |
| Loops | `while (` expression `)` statement; `for (` initializer [ condition ] `;` [ update ] `)` statement |
| For initializer | A local declaration, or [ expression ] `;` |
| Jumps | `break;`, `continue;`, or `return` [ expression ] `;` |
| Primary expression | Decimal literal, name, name with parenthesized comma-separated arguments, or parenthesized expression |

Operator precedence from high to low is primary, unary `+ - !`, multiplicative `* / %`, additive `+ -`, relational `< <= > >=`, equality `== !=`, logical AND, logical OR, and assignment `=`. Unary and assignment associate right-to-left. The remaining infix operators associate left-to-right. Binary operands and call arguments evaluate left-to-right. Assignment evaluates its right-hand value before writing the resolved local or parameter. Parentheses preserve an identifier's assignability. AND and OR short-circuit and yield exactly 0 or 1. Signed division truncates toward zero.

Function-body locals share scope with parameters. Blocks introduce scopes and a for initializer stays in scope through the condition, body and update. A local is visible starting at its declarator. Conditions require int. A void call may be discarded as an expression statement or a discarded for expression. Int functions end in a top-level return with an int expression. Void functions may fall through or use `return;`.

Identifiers use ASCII letters or an underscore followed by ASCII letters, digits or underscores. Keywords are `int void if else while for break continue return`. Other C23 reserved keywords are excluded. Decimal literals are 0 or a nonzero digit followed by digits, up to 2147483647. The scanner accepts ASCII whitespace, LF and CRLF, line comments and nonnested block comments.

The profile excludes preprocessing, line splicing, globals, external functions, additional data types, pointers, arrays, aggregates, variadic calls, quoted literals, nondecimal literals, increments, compound assignments, bitwise and shift operators, casts, the comma operator and advanced statements. Signed overflow, division by zero, INT_MIN divided by -1 and uninitialized reads are outside the defined behavior contract.
