"""Translate the resolved semantic model into independent three-address code."""

from dataclasses import dataclass, field

from . import ast_nodes as ast, ir
from .ir_validator import IRValidationError
from .symbols import SemanticModel


@dataclass(slots=True)
class OpenBlock:
    label: str
    instructions: list[ir.Instruction] = field(default_factory=list)
    terminator: ir.Terminator | None = None


class FunctionBuilder:
    def __init__(self, model: SemanticModel, definition: ast.Function):
        self.model = model
        self.definition = definition
        self.slots: list[ir.Slot] = []
        self.blocks: dict[str, OpenBlock] = {}
        self.current = self.new_block("entry")
        self.entry = self.current
        self.next_temp = 1
        self.next_merge = -1
        self.loop_targets: dict[int, tuple[str, str]] = {}

    def new_block(self, role: str) -> str:
        label = f"{role}.{len(self.blocks)}"
        self.blocks[label] = OpenBlock(label)
        return label

    def emit(self, instruction: ir.Instruction) -> None:
        if self.current is None:
            raise IRValidationError("instruction emitted after terminator")
        self.blocks[self.current].instructions.append(instruction)

    def terminate(self, terminator: ir.Terminator) -> None:
        if self.current is None:
            raise IRValidationError("second terminator emitted")
        self.blocks[self.current].terminator = terminator
        self.current = None

    def jump_if_open(self, target: str) -> None:
        if self.current is not None:
            self.terminate(ir.Jump(target))

    def temp(self) -> ir.Temp:
        result = ir.Temp(self.next_temp)
        self.next_temp += 1
        return result

    def add_storage(self, node: ast.Local | ast.Parameter) -> int:
        symbol = self.model.declaration(node)
        kind = "local" if isinstance(node, ast.Local) else "parameter"
        self.slots.append(ir.Slot(symbol.identity, symbol.name, kind))
        return symbol.identity

    def build(self) -> ir.Function:
        node = self.definition
        symbol = self.model.declaration(node)
        params = tuple(self.add_storage(param) for param in node.parameters)
        self.statement(node.body)
        if self.current is not None:
            if node.return_type != "void":
                raise IRValidationError(f"int function {symbol.name} has an open end")
            self.terminate(ir.Return(None))

        reachable = set()
        pending = [self.entry]
        while pending:
            label = pending.pop()
            if label in reachable:
                continue
            reachable.add(label)
            block = self.blocks[label]
            if block.terminator is None:
                raise IRValidationError(f"unterminated reachable block {label}")
            pending.extend(ir.successors(block.terminator))
        blocks = tuple(ir.Block(b.label, tuple(b.instructions), b.terminator)
                       for b in self.blocks.values() if b.label in reachable)
        return ir.Function(symbol.identity, symbol.name, node.return_type, params,
                           tuple(self.slots), self.entry, blocks)

    def local(self, node: ast.Local) -> None:
        slot = self.add_storage(node)
        if node.initializer is not None:
            self.emit(ir.Write(slot, self.value(node.initializer)))

    def statement(self, node: ast.Statement) -> None:
        match node:
            case ast.Block(items=items):
                for item in items:
                    if self.current is None:
                        break
                    if isinstance(item, ast.Local):
                        self.local(item)
                    else:
                        self.statement(item)
            case ast.ExpressionStatement(expression=expression):
                if expression is not None:
                    self.expression(expression)
            case ast.If():
                self.conditional(node)
            case ast.While() | ast.For():
                self.loop(node)
            case ast.Jump(kind=kind):
                loop = self.model.jump_targets[id(node)]
                exit_label, continue_label = self.loop_targets[id(loop)]
                self.terminate(ir.Jump(exit_label if kind == "break" else continue_label))
            case ast.Return(expression=expression):
                self.terminate(ir.Return(None if expression is None else self.value(expression)))
            case _:
                raise IRValidationError(f"unexpected statement {type(node).__name__}")

    def conditional(self, node: ast.If) -> None:
        condition = self.value(node.condition)
        then_label = self.new_block("if.then")
        end_label = self.new_block("if.end")
        else_label = end_label if node.else_branch is None else self.new_block("if.else")
        self.terminate(ir.Branch(condition, then_label, else_label))
        self.current = then_label
        self.statement(node.then_branch)
        then_open = self.current is not None
        self.jump_if_open(end_label)
        if node.else_branch is not None:
            self.current = else_label
            self.statement(node.else_branch)
            else_open = self.current is not None
            self.jump_if_open(end_label)
            if not then_open and not else_open:
                return
        self.current = end_label

    def loop(self, node: ast.While | ast.For) -> None:
        is_for = isinstance(node, ast.For)
        role = "for" if is_for else "while"
        if is_for:
            if isinstance(node.initializer, ast.Local):
                self.local(node.initializer)
            elif node.initializer is not None:
                self.expression(node.initializer)
        condition = self.new_block(f"{role}.cond")
        body = self.new_block(f"{role}.body")
        update = self.new_block("for.update") if is_for else condition
        end = self.new_block(f"{role}.end")
        self.terminate(ir.Jump(condition))
        self.current = condition
        if node.condition is None:
            self.terminate(ir.Jump(body))
        else:
            self.terminate(ir.Branch(self.value(node.condition), body, end))
        self.loop_targets[id(node)] = (end, update)
        self.current = body
        self.statement(node.body)
        self.jump_if_open(update)
        del self.loop_targets[id(node)]
        if is_for:
            self.current = update
            if node.update is not None:
                self.expression(node.update)
            self.terminate(ir.Jump(condition))
        self.current = end

    @staticmethod
    def integer(value: ir.Operand | None) -> ir.Operand:
        if value is None:
            raise IRValidationError("void value used as an integer")
        return value

    def value(self, node: ast.Expr) -> ir.Operand:
        return self.integer(self.expression(node))

    def expression(self, root: ast.Expr) -> ir.Operand | None:
        # A work stack handles long left-associated chains without Python recursion.
        work = [("visit", root)]
        values: list[ir.Operand | None] = []
        while work:
            action, node = work.pop()
            if action == "visit":
                match node:
                    case ast.Integer(value=value):
                        values.append(ir.Constant(value))
                    case ast.Name():
                        symbol = self.model.references[id(node)].symbol
                        result = self.temp()
                        self.emit(ir.Read(result, symbol.identity))
                        values.append(result)
                    case ast.Group(expression=inner):
                        work.append(("visit", inner))
                    case ast.Unary(operand=operand):
                        work.extend((("unary", node), ("visit", operand)))
                    case ast.Binary(operator="&&" | "||", left=left):
                        work.extend((("logical", node), ("visit", left)))
                    case ast.Binary(left=left, right=right):
                        work.extend((("binary", node), ("visit", right), ("visit", left)))
                    case ast.Assignment(value=value):
                        work.extend((("assign", node), ("visit", value)))
                    case ast.Call(arguments=arguments):
                        work.append(("call", node))
                        work.extend(("visit", arg) for arg in reversed(arguments))
                    case _:
                        raise IRValidationError(f"unexpected expression {type(node).__name__}")
            elif action == "unary":
                result = self.temp()
                self.emit(ir.Unary(result, node.operator, self.integer(values.pop())))
                values.append(result)
            elif action == "binary":
                right = self.integer(values.pop())
                left = self.integer(values.pop())
                result = self.temp()
                self.emit(ir.Binary(result, node.operator, left, right))
                values.append(result)
            elif action == "assign":
                value = self.integer(values[-1])
                self.emit(ir.Write(self.model.expression(node.target).symbol.identity, value))
            elif action == "call":
                arguments = tuple(reversed([self.integer(values.pop()) for _ in node.arguments]))
                function = self.model.references[id(node.callee)].symbol.identity
                result = self.temp() if self.model.expression(node).category == "int" else None
                self.emit(ir.Call(result, function, arguments))
                values.append(result)
            elif action == "logical":
                left = self.integer(values.pop())
                slot, join = self.logical_start(node.operator, left)
                work.extend((("merge", (slot, join)), ("visit", node.right)))
            elif action == "merge":
                slot, join = node
                normalized = self.temp()
                self.emit(ir.Unary(normalized, "truth", self.integer(values.pop())))
                self.emit(ir.Write(slot, normalized))
                self.terminate(ir.Jump(join))
                self.current = join
                result = self.temp()
                self.emit(ir.Read(result, slot))
                values.append(result)
        return values.pop()

    def logical_start(self, operator: str, left: ir.Operand) -> tuple[int, str]:
        slot = self.next_merge
        self.next_merge -= 1
        self.slots.append(ir.Slot(slot, "logical result", "merge"))
        right = self.new_block("logic.rhs")
        skip = self.new_block("logic.skip")
        join = self.new_block("logic.join")
        is_and = operator == "&&"
        self.terminate(ir.Branch(left, right if is_and else skip, skip if is_and else right))
        self.current = skip
        self.emit(ir.Write(slot, ir.Constant(0 if is_and else 1)))
        self.terminate(ir.Jump(join))
        self.current = right
        return slot, join


def generate_ir(model: SemanticModel) -> ir.Module:
    return ir.Module(tuple(FunctionBuilder(model, node).build()
                           for node in model.program.functions if node.body is not None))
