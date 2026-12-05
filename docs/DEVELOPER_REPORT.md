# Developer report

```text
source ── lexer ── parser ── semantic analyzer ── IR builder ── IR validator
            │         │              │               │
          tokens     AST          symbols          student IR
                                                       │
                                                   LLVM emitter
                                                       │
                                    execution ← ELF ← object ← assembly ← llc
```

The driver stops at the stage requested by the mode. The lexer advances a physical source position and preserves spans on tokens. Longest-token matching recognizes excluded punctuators and malformed number forms as a unit. Comment handling preserves token boundaries and directive-position state. The parser builds frozen dataclasses with recursive descent for statements and precedence climbing for expressions. Function-boundary recovery records up to eight syntax errors and still rejects the source. [Lexer](../compiler/lexer.py) · [Parser](../compiler/parser.py) · [AST](../compiler/ast_nodes.py)

The analyzer registers functions in source order, checks compatible prototypes and definitions, and resolves each variable or call by walking parent scopes. The model keeps stable declaration IDs and expression annotations. It rejects unresolved declarations, a missing or mismatched main, invalid call and return forms, and loop jumps outside a loop. Semantic analysis reports its first error. [Semantic checks](../compiler/semantics.py) · [Symbol model](../compiler/symbols.py)

The IR builder consumes stable IDs from the semantic model. It captures an old variable value in a temporary before an operand to the right mutates storage. For `x + (x = 4)`, the IR reads x, writes 4, and adds 4 to the saved value. Logical RHS and skip paths both write a merge slot before the join. A for continue jumps to the update block and a while continue jumps to the condition. The validator checks CFG structure, temporary dominance, merge initialization, calls and terminators before any LLVM text is emitted. [Generator](../compiler/ir_generator.py) · [Validator](../compiler/ir_validator.py) · [Instruction reference](IR_REFERENCE.md)

The LLVM emitter uses entry-block storage, named temporaries, i32 signed arithmetic and i1 branches. It imports the structured IR model. The driver invokes llc on emitted LLVM IR with structured arguments. GNU as checks the candidate assembly in a same-filesystem staging directory. The driver publishes the result by replacement after success. Showcase scripts pass only published assembly and objects to GCC. [Emitter](../compiler/llvm_backend.py) · [Toolchain](../compiler/toolchain.py) · [Showcase backend IL](../evidence/showcase/backend.ll)

## Audit of implementation boundaries

The program uses Python standard-library modules. The compiler path is `driver.execute` → `lex` → `parse` → `analyze` → `generate_ir` → `validate_ir` → `emit_llvm` → `emit_assembly`. `run_tool` is the only compiler subprocess launcher. Its production call sites query llc, run llc on generated .ll or run GNU as on generated .s. The separate native test, capture and demo commands use GCC on generated .s and .o. Neither the implementation nor the test oracle invokes a third-party C frontend, preprocessor or source translator. The standard Linux startup and libc facilities are sufficient for the linked executable. The trace includes arithmetic, nested branches, recursion and loop control from one unmodified source input. [Driver](../compiler/driver.py) · [Native tests](../tests/test_native.py) · [Recorded commands](../evidence/showcase/reproduction-commands.txt)

```text
logical AND                    branch on left
                               /            \
                         nonzero            zero
                            │                │
                      evaluate RHS       write 0
                      normalize, write      │
                               \            /
                               join, read slot
```

The corresponding OR evaluates its right side on the zero path. Student participation and ownership remain separately documented. [Assistance disclosure](AI_ASSISTANCE.md)
