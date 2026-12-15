"""Small test-only evaluator for defined IR fixtures."""

import operator

from compiler import ir

BINARY = {
    "+": operator.add, "-": operator.sub, "*": operator.mul,
    "<": operator.lt, "<=": operator.le, ">": operator.gt, ">=": operator.ge,
    "==": operator.eq, "!=": operator.ne,
}
UNARY = {"+": operator.pos, "-": operator.neg, "!": operator.not_, "truth": bool}


def signed_division(left, right):
    magnitude = abs(left) // abs(right)
    return -magnitude if (left < 0) != (right < 0) else magnitude


def evaluate(module: ir.Module) -> int:
    functions = {function.identity: function for function in module.functions}
    remaining = 20000

    def call(function, arguments):
        nonlocal remaining
        slots = dict(zip(function.parameters, arguments))
        temps = {}
        blocks = {block.label: block for block in function.blocks}
        label = function.entry

        def value(operand):
            return operand.value if isinstance(operand, ir.Constant) else temps[operand.identity]

        while True:
            block = blocks[label]
            remaining -= 1 + len(block.instructions)
            if remaining < 0:
                raise AssertionError("IR test evaluation exceeded step limit")
            for instruction in block.instructions:
                match instruction:
                    case ir.Read(result, slot):
                        temps[result.identity] = slots[slot]
                    case ir.Write(slot, operand):
                        slots[slot] = value(operand)
                    case ir.Unary(result, op, operand):
                        temps[result.identity] = int(UNARY[op](value(operand)))
                    case ir.Binary(result, op, left, right):
                        left, right = value(left), value(right)
                        if op in {"/", "%"}:
                            quotient = signed_division(left, right)
                            result_value = quotient if op == "/" else left - quotient * right
                        else:
                            result_value = int(BINARY[op](left, right))
                        temps[result.identity] = result_value
                    case ir.Call(result, callee, arguments):
                        result_value = call(functions[callee], tuple(map(value, arguments)))
                        if result is not None:
                            temps[result.identity] = result_value
            match block.terminator:
                case ir.Jump(target):
                    label = target
                case ir.Branch(condition, nonzero, zero):
                    label = nonzero if value(condition) else zero
                case ir.Return(operand):
                    return None if operand is None else value(operand)

    main = next(function for function in module.functions if function.name == "main")
    return call(main, ())
