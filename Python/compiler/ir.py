"""Independent three-address IR for C Minor."""

from dataclasses import dataclass
from typing import Literal

Category = Literal["int", "void"]


@dataclass(frozen=True, slots=True)
class Constant:
    value: int


@dataclass(frozen=True, slots=True)
class Temp:
    identity: int


Operand = Constant | Temp


@dataclass(frozen=True, slots=True)
class Slot:
    identity: int
    name: str
    kind: Literal["parameter", "local", "merge"]


@dataclass(frozen=True, slots=True)
class Read:
    result: Temp
    slot: int


@dataclass(frozen=True, slots=True)
class Write:
    slot: int
    value: Operand


@dataclass(frozen=True, slots=True)
class Unary:
    result: Temp
    operator: str
    operand: Operand


@dataclass(frozen=True, slots=True)
class Binary:
    result: Temp
    operator: str
    left: Operand
    right: Operand


@dataclass(frozen=True, slots=True)
class Call:
    result: Temp | None
    function: int
    arguments: tuple[Operand, ...]


Instruction = Read | Write | Unary | Binary | Call
UNARY_OPERATORS = frozenset({"+", "-", "!", "truth"})
BINARY_OPERATORS = frozenset({"+", "-", "*", "/", "%", "<", "<=", ">", ">=", "==", "!="})


@dataclass(frozen=True, slots=True)
class Jump:
    target: str


@dataclass(frozen=True, slots=True)
class Branch:
    condition: Operand
    nonzero: str
    zero: str


@dataclass(frozen=True, slots=True)
class Return:
    value: Operand | None


Terminator = Jump | Branch | Return


@dataclass(frozen=True, slots=True)
class Block:
    label: str
    instructions: tuple[Instruction, ...]
    terminator: Terminator


@dataclass(frozen=True, slots=True)
class Function:
    identity: int
    name: str
    result: Category
    parameters: tuple[int, ...]
    slots: tuple[Slot, ...]
    entry: str
    blocks: tuple[Block, ...]


@dataclass(frozen=True, slots=True)
class Module:
    functions: tuple[Function, ...]


def successors(terminator: Terminator) -> tuple[str, ...]:
    match terminator:
        case Jump(target):
            return (target,)
        case Branch(_, nonzero, zero):
            return (nonzero, zero)
        case Return():
            return ()
    raise ValueError(f"unknown terminator {terminator!r}")


def operand_text(value: Operand) -> str:
    return str(value.value) if isinstance(value, Constant) else f"t{value.identity}"


def slot_text(identity: int) -> str:
    return f"v{identity}" if identity > 0 else f"merge{-identity}"


def instruction_text(instruction: Instruction | Terminator) -> str:
    match instruction:
        case Read(result, slot):
            return f"{operand_text(result)} = read {slot_text(slot)}"
        case Write(slot, value):
            return f"write {slot_text(slot)}, {operand_text(value)}"
        case Unary(result, op, value):
            return f"{operand_text(result)} = {op} {operand_text(value)}"
        case Binary(result, op, left, right):
            return f"{operand_text(result)} = {operand_text(left)} {op} {operand_text(right)}"
        case Call(result, function, arguments):
            prefix = f"{operand_text(result)} = " if result is not None else ""
            args = ", ".join(map(operand_text, arguments))
            return f"{prefix}call #{function}({args})"
        case Jump(target):
            return f"jump {target}"
        case Branch(condition, nonzero, zero):
            return f"branch {operand_text(condition)} ? {nonzero} : {zero}"
        case Return(value):
            return "return" if value is None else f"return {operand_text(value)}"
    raise ValueError(f"unknown instruction {instruction!r}")


def dump_ir(module: Module) -> str:
    lines = []
    for function in module.functions:
        params = ", ".join(f"{slot_text(slot)}:int" for slot in function.parameters)
        lines.append(f"function #{function.identity} {function.name}({params}) -> {function.result}")
        for slot in function.slots:
            lines.append(f"  {slot.kind} {slot_text(slot.identity)} {slot.name}:int")
        for block in function.blocks:
            lines.append(f"  {block.label}:")
            lines.extend(f"    {instruction_text(instr)}" for instr in block.instructions)
            lines.append(f"    {instruction_text(block.terminator)}")
        lines.append("end")
    return "\n".join(lines) + "\n"
