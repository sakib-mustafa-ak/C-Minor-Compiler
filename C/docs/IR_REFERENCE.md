# Independent Three-Address Student IR

The student IR (`C/include/ir.h`, `C/src/ir.c`, `C/src/ir_generator.c`, `C/src/ir_validator.c`) is an explicit control-flow-graph (CFG) intermediate representation separating the AST and semantic model from LLVM IR.

## Data Model (`CmIrModule`)

A `CmIrModule` contains arena-allocated `CmIrFunction` records keyed by unique semantic function identity (`#id`). Each `CmIrFunction` records:
- `identity` (`int32_t` > 0), `name`, `result` (`CM_CAT_INT` or `CM_CAT_VOID`), and ordered `parameters` (`int32_t` symbol IDs).
- `slots` (`CmIrSlot` table):
  - `CM_IR_SLOT_PARAM` / `CM_IR_SLOT_LOCAL`: positive `int32_t` identities from `CmSymbol->identity` (rendered `v2`, `v7`, ...).
  - `CM_IR_SLOT_MERGE`: negative `int32_t` identities (`-1`, `-2`, ... rendered `merge1`, `merge2`, ...) allocated per short-circuit `&&` or `||` expression.
- `entry` label and `blocks` (`CmIrBlock` array) terminated by `CmIrTerm`.

## Instructions & Terminators

Operands (`CmIrOperand`) are either signed 32-bit constants (`CM_IR_OP_CONSTANT`) or single-definition temporaries (`CM_IR_OP_TEMP`, rendered `t1`, `t2`, ...).

| Operation / Terminator | `--dump-ir` Syntax | Semantics |
|---|---|---|
| `CM_IR_INST_READ` | `t1 = read v2` / `t1 = read merge1` | Load current 32-bit `int` from slot into temporary |
| `CM_IR_INST_WRITE` | `write v2, op` / `write merge1, op` | Store operand into slot |
| `CM_IR_INST_UNARY` | `t2 = + t1`, `- t1`, `! t1`, `truth t1` | Identity, signed negation, logical negation (`0`/`1`), or truth normalization (`0`/`1`) |
| `CM_IR_INST_BINARY` | `t3 = t1 <op> t2` | Signed `+`, `-`, `*`, `/`, `%`, `<`, `<=`, `>`, `>=`, `==`, `!=` (comparisons yield `0`/`1`) |
| `CM_IR_INST_CALL` | `t4 = call #3(t1, 3)` / `call #4()` | Direct call to resolved function `#id` with left-to-right operands |
| `CM_IR_TERM_JUMP` | `jump label` | Unconditional branch to target block |
| `CM_IR_TERM_BRANCH` | `branch cond ? nonzero : zero` | Branch to `nonzero` if `cond != 0`, else `zero` |
| `CM_IR_TERM_RETURN` | `return` / `return op` | Return from function (implicit `return` materialized at void end) |

## Lowering Guarantees & Validation (`cm_ir_validate`)

1. **Left-to-Right Operand Capture:** In `x + (x = 4)`, `t1 = read v7` executes *before* `write v7, 4`, preserving `1 + 4 = 5`. In `combine(x, x = 3)`, `t3 = read v7` captures `1` before `write v7, 3`, yielding `combine(1, 3) = 13`.
2. **Short-Circuit Merge Slots:** `a && b` evaluates `a` and branches on `a != 0` to `logic.rhs` (evaluates `b`, applies `truth`, writes `mergeK`, jumps to `logic.join`) or `logic.skip` (writes `0` to `mergeK`, jumps to `logic.join`). `logic.join` reads `mergeK`. (`a || b` writes `1` on the nonzero skip path.)
3. **Loop Control Edges:** `while` `continue` jumps to `while.cond`; `for` `continue` jumps to `for.update` (or `for.cond` when omitted); `break` jumps to the loop exit block.
4. **Independent Validator (`C/src/ir_validator.c`):** Before LLVM emission runs, `cm_ir_validate` verifies slot uniqueness, unique block labels, valid entry and successor targets, single static temporary definition, CFG **dominance** (iterative Cooper-Harvey-Kennedy dominator tree) for every temporary use, merge-slot initialization on all incoming paths, call signature/arity matching, and return category consistency.
