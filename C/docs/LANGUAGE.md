# Course C Minor Language Profile

C Minor is a strict, self-contained subset of C defined by SRS v1.0. The only object and parameter type is signed 32-bit `int`. Functions return either `int` or `void`. Every declared function must have a compatible definition in the single translation unit, and execution begins at exactly one `int main(void)` definition.

## Grammar Summary

| Construct | Accepted Form |
|---|---|
| Translation unit | Sequence of function prototypes and definitions |
| Function prototype | (`int` \| `void`) `ident` `(` param-list `)` `;` |
| Function definition | (`int` \| `void`) `ident` `(` param-list `)` block |
| Parameter list | `void` alone, or 1 to 6 comma-separated `int` parameters (names optional in prototypes, required in definitions) |
| Block | `{` { local-declaration \| statement } `}` |
| Local declaration | `int` `ident` [ `=` expression ] `;` |
| Expression statement | [ expression ] `;` |
| Conditional | `if` `(` expression `)` statement [ `else` statement ] (dangling `else` binds to nearest `if`) |
| Loops | `while` `(` expression `)` statement; `for` `(` (local-decl \| [expr] `;`) [expr] `;` [expr] `)` statement |
| Jumps | `break;`, `continue;`, `return` [ expression ] `;` |
| Primary expression | Decimal integer literal (`0..2147483647`), identifier, `ident` `(` [ arg-list ] `)`, or `(` expression `)` |

## Precedence, Evaluation Order & Semantics

- **Precedence (high to low):** primary -> unary (`+`, `-`, `!`) -> multiplicative (`*`, `/`, `%`) -> additive (`+`, `-`) -> relational (`<`, `<=`, `>`, `>=`) -> equality (`==`, `!=`) -> logical AND (`&&`) -> logical OR (`||`) -> assignment (`=`).
- **Associativity & Evaluation Order:** Unary and assignment operators associate right-to-left; all other infix operators associate left-to-right. Binary operands and call arguments evaluate strictly **left-to-right**, with left-hand values captured before right-hand side effects. Parenthesized identifiers (`(x) = 4`) remain modifiable lvalues.
- **Short-Circuit Logic:** `&&` and `||` short-circuit and yield exactly `0` or `1`.
- **Scopes & Declarations:** Function-body locals share scope with parameters (`CM_SCOPE_FUNCTION`). Inner blocks (`CM_SCOPE_BLOCK`) and `for` headers (`for` initializer scope covers condition, update, and body) may shadow outer variables and functions. A declaration becomes visible immediately after its declarator. Functions may be called only after a prior prototype or definition (including self-recursion).
- **Control Flow & Returns:** Conditions require `int`. `void` calls may appear only as discarded expression statements or `for` init/update expressions. Every `int` function must end in a top-level `return <int-expr>;` statement. `break` and `continue` must appear inside an enclosing `while` or `for`.

## Lexical Rules & Exclusions

- **Lexical Tokens (`C/include/tokens.h`):** 9 keywords (`int`, `void`, `if`, `else`, `while`, `for`, `break`, `continue`, `return`), 21 punctuators/operators, decimal literals (`0` or `[1-9][0-9]*` up to `2147483647`), and ASCII identifiers (`[A-Za-z_][A-Za-z0-9_]*`). Comments (`//...` and non-nested `/*...*/`) preserve token boundaries and line state. LF and CRLF are supported.
- **Excluded Features:** Preprocessing directives (`#...`), line splicing (`\\\n`), globals, external functions, `char`/`float`/`double`/unsigned/long/short types, pointers, arrays, structs/unions, string/character literals, octal/hex/binary literals, `++`/`--`, compound assignments (`+=`, etc.), bitwise/shift operators, casts, ternary `?:`, comma operator, `do`-`while`, `switch`/`case`, `goto`, variadics, and C23 reserved keywords.
- **Undefined Runtime Cases:** Signed integer overflow, division/modulo by zero, `INT_MIN / -1`, and reading uninitialized locals have no defined language result.
