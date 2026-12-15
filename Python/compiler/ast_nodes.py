"""Source AST. Child order follows the original program."""

from dataclasses import dataclass, fields
from typing import Literal

from .diagnostics import Span


@dataclass(frozen=True, slots=True)
class Node:
    span: Span


class Expr(Node):
    __slots__ = ()


@dataclass(frozen=True, slots=True)
class Integer(Expr):
    value: int


@dataclass(frozen=True, slots=True)
class Name(Expr):
    spelling: str


@dataclass(frozen=True, slots=True)
class Group(Expr):
    expression: Expr


@dataclass(frozen=True, slots=True)
class Call(Expr):
    callee: Name
    arguments: tuple[Expr, ...]


@dataclass(frozen=True, slots=True)
class Unary(Expr):
    operator: str
    operand: Expr


@dataclass(frozen=True, slots=True)
class Binary(Expr):
    operator: str
    left: Expr
    right: Expr


@dataclass(frozen=True, slots=True)
class Assignment(Expr):
    target: Expr
    value: Expr


@dataclass(frozen=True, slots=True)
class Local(Node):
    name: Name
    initializer: Expr | None


class Statement(Node):
    __slots__ = ()


@dataclass(frozen=True, slots=True)
class Block(Statement):
    items: tuple[Local | Statement, ...]


@dataclass(frozen=True, slots=True)
class ExpressionStatement(Statement):
    expression: Expr | None


@dataclass(frozen=True, slots=True)
class If(Statement):
    condition: Expr
    then_branch: Statement
    else_branch: Statement | None


@dataclass(frozen=True, slots=True)
class While(Statement):
    condition: Expr
    body: Statement


@dataclass(frozen=True, slots=True)
class For(Statement):
    initializer: Local | Expr | None
    condition: Expr | None
    update: Expr | None
    body: Statement


@dataclass(frozen=True, slots=True)
class Jump(Statement):
    kind: Literal["break", "continue"]


@dataclass(frozen=True, slots=True)
class Return(Statement):
    expression: Expr | None


@dataclass(frozen=True, slots=True)
class Parameter(Node):
    name: Name | None


@dataclass(frozen=True, slots=True)
class Function(Node):
    return_type: Literal["int", "void"]
    name: Name
    parameters: tuple[Parameter, ...]
    body: Block | None


@dataclass(frozen=True, slots=True)
class Program(Node):
    functions: tuple[Function, ...]


def dump_ast(program: Program) -> str:
    lines = []
    pending: list[tuple[int, str, object]] = [(0, "", program)]
    while pending:
        depth, label, value = pending.pop()
        # Keep indentation bounded for long left-associative chains.
        indent = "  " * min(depth, 24)
        if depth > 24:
            indent += f"[depth {depth}] "
        prefix = indent + (f"{label} " if label else "")
        if isinstance(value, Node):
            start, end = value.span.start, value.span.end
            lines.append(
                f"{prefix}{type(value).__name__} "
                f"@{value.span.path}:{start.line}:{start.column}-{end.line}:{end.column}"
            )
            pending.extend(
                (depth + 1, field.name, getattr(value, field.name))
                for field in reversed(fields(value)) if field.name != "span"
            )
        elif isinstance(value, tuple) and value:
            lines.append(prefix.rstrip())
            pending.extend((depth + 1, "", child) for child in reversed(value))
        else:
            lines.append(prefix + repr(value))
    return "\n".join(lines) + "\n"
