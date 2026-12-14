# Independent three-address IR

[ir.py](../compiler/ir.py) defines immutable dataclasses. A module contains function definitions keyed by semantic identity. A function records its result category, ordered parameter slots, storage table, entry label and blocks. All parameters and slots hold signed 32-bit int values. Parameter slots receive arguments on function entry. A local without an initializer starts uninitialized; source rules govern its use.

Positive storage IDs belong to declarations resolved by M3. Negative storage IDs are private to a function and carry merged logical results. An operand is a constant or a temporary. Each temporary has a single static definition within its function. A block may execute repeatedly and produce new values at that definition on later iterations. A read captures the current value of its slot. Calls supply operand values in their recorded order, and each call has its own frame.

| Operation | Operands | Result and meaning |
|---|---|---|
| `t = read slot` | Storage ID | Int temporary capturing the current value |
| `write slot, x` | Storage ID and int operand | Stores the operand; assignment expressions reuse that operand |
| `t = + x`, `t = - x` | Int operand | Int identity or signed negation |
| `t = ! x`, `t = truth x` | Int operand | Int 0 or 1 for zero or nonzero, respectively |
| `t = x op y` | Two int operands | Signed `+ - * / %`; division truncates toward zero and remainder has the dividend's sign when nonzero |
| `t = x cmp y` | Two int operands | Signed `< <= > >= == !=`; produces int 0 or 1 |
| `t = call #f(args)` | Resolved int function ID and zero through six int operands | Int temporary returned by the callee |
| `call #f(args)` | Resolved void function ID and zero through six int operands | No value |
| `jump label` | Block in current function | Transfers control to that block |
| `branch x ? a : b` | Int operand and two labels | Transfers to `a` for nonzero or `b` for zero |
| `return x` / `return` | Int operand / no operand | Returns to the caller with the category required by the function |

Every block has one separate terminator after its instruction tuple. All emitted blocks are reachable from entry, entry has no predecessors, and labels are unique within the function. Each use must follow its definition within a block or be dominated by the defining block. A read of a private merge slot requires a write on every path from entry. Signed overflow, invalid division and uninitialized source reads retain the SRS-defined undefined behavior.

[ir_generator.py](../compiler/ir_generator.py) consumes the semantic model. [ir_validator.py](../compiler/ir_validator.py) checks module and function identity, storage, calls, block structure, operand and return categories, dominance and merge initialization. It raises an internal compiler error on malformed IR. [ir.py](../compiler/ir.py) formats the verified structure for `--dump-ir`. LLVM lowering remains for M5.
