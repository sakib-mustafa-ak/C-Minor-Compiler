"""Lower validated C Minor three-address IR to textual LLVM IR."""

from . import ir

TARGET = "x86_64-pc-linux-gnu"
ARITHMETIC = {"+": "add", "-": "sub", "*": "mul", "/": "sdiv", "%": "srem"}
COMPARISON = {"<": "slt", "<=": "sle", ">": "sgt", ">=": "sge", "==": "eq", "!=": "ne"}


def value(operand: ir.Operand) -> str:
    if isinstance(operand, ir.Constant):
        return str(operand.value)
    return f"%t{operand.identity}"


def storage(slot: int) -> str:
    return f"%slot.{slot}" if slot > 0 else f"%merge.{-slot}"


def global_name(function: ir.Function) -> str:
    return "@main" if function.name == "main" else f"@cm.fn.{function.identity}"


class FunctionEmitter:
    def __init__(self, functions: dict[int, ir.Function]):
        self.functions = functions
        self.predicate = 0

    def comparison(self, predicate: str, operands: str, result: ir.Temp | None = None) -> list[str]:
        self.predicate += 1
        flag = f"%pred.{self.predicate}"
        lines = [f"{flag} = icmp {predicate} i32 {operands}"]
        if result is not None:
            lines.append(f"{value(result)} = zext i1 {flag} to i32")
        return lines

    def instruction(self, instruction: ir.Instruction | ir.Terminator) -> list[str]:
        match instruction:
            case ir.Read(result, slot):
                return [f"{value(result)} = load i32, ptr {storage(slot)}, align 4"]
            case ir.Write(slot, operand):
                return [f"store i32 {value(operand)}, ptr {storage(slot)}, align 4"]
            case ir.Unary(result, "+" | "-" as operator, operand):
                opcode = "add" if operator == "+" else "sub"
                return [f"{value(result)} = {opcode} i32 0, {value(operand)}"]
            case ir.Unary(result, "!" | "truth" as operator, operand):
                predicate = "eq" if operator == "!" else "ne"
                return self.comparison(predicate, f"{value(operand)}, 0", result)
            case ir.Binary(result, operator, left, right):
                operands = f"{value(left)}, {value(right)}"
                if operator in ARITHMETIC:
                    return [f"{value(result)} = {ARITHMETIC[operator]} i32 {operands}"]
                return self.comparison(COMPARISON[operator], operands, result)
            case ir.Call(result, identity, arguments):
                function = self.functions[identity]
                args = ", ".join(f"i32 {value(argument)}" for argument in arguments)
                prefix = "" if result is None else f"{value(result)} = "
                return [f"{prefix}call {llvm_type(function.result)} {global_name(function)}({args})"]
            case ir.Jump(target):
                return [f"br label %{target}"]
            case ir.Branch(condition, nonzero, zero):
                lines = self.comparison("ne", f"{value(condition)}, 0")
                lines.append(f"br i1 %pred.{self.predicate}, label %{nonzero}, label %{zero}")
                return lines
            case ir.Return(None):
                return ["ret void"]
            case ir.Return(operand):
                return [f"ret i32 {value(operand)}"]
        raise AssertionError(f"unhandled validated IR instruction {instruction!r}")

    def render(self, function: ir.Function) -> list[str]:
        arguments = ", ".join(f"i32 %arg.{slot}" for slot in function.parameters)
        linkage = "" if function.name == "main" else "internal "
        lines = [f"define {linkage}{llvm_type(function.result)} {global_name(function)}({arguments}) {{"]
        # Emit entry first even when a valid module lists it out of order.
        blocks = sorted(function.blocks, key=lambda block: block.label != function.entry)
        for block in blocks:
            lines.append(f"{block.label}:")
            if block.label == function.entry:
                lines.extend(f"  {storage(slot.identity)} = alloca i32, align 4" for slot in function.slots)
                lines.extend(f"  store i32 %arg.{slot}, ptr {storage(slot)}, align 4"
                             for slot in function.parameters)
            for instruction in (*block.instructions, block.terminator):
                lines.extend(f"  {line}" for line in self.instruction(instruction))
        lines.append("}")
        return lines


def llvm_type(category: ir.Category) -> str:
    return "i32" if category == "int" else "void"


def emit_llvm(module: ir.Module) -> str:
    functions = {function.identity: function for function in module.functions}
    lines = ['source_filename = "cminor"', f'target triple = "{TARGET}"']
    for function in module.functions:
        lines.append("")
        lines.extend(FunctionEmitter(functions).render(function))
    return "\n".join(lines) + "\n"
