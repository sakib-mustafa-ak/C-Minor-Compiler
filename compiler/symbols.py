"""Scope and binding records produced by semantic analysis."""

from dataclasses import dataclass, field
from typing import Literal

from . import ast_nodes as ast
from .diagnostics import Span

Category = Literal["int", "void"]


@dataclass(slots=True)
class Scope:
    identity: int
    kind: str
    span: Span
    parent: "Scope | None"
    bindings: dict[str, "Symbol"] = field(default_factory=dict)

    def lookup(self, name: str) -> "Symbol | None":
        scope = self
        while scope is not None:
            if name in scope.bindings:
                return scope.bindings[name]
            scope = scope.parent
        return None


@dataclass(frozen=True, slots=True)
class Signature:
    result: Category
    arity: int

    def __str__(self):
        parameters = ", ".join(["int"] * self.arity) or "void"
        return f"{self.result} ({parameters})"


@dataclass(slots=True)
class Symbol:
    identity: int
    name: str
    kind: Literal["function", "parameter", "local"]
    declared_type: Category
    scope: Scope
    span: Span
    signature: Signature | None = None
    declarations: list[ast.Function] = field(default_factory=list)
    definition: ast.Function | None = None


@dataclass(frozen=True, slots=True)
class ExpressionInfo:
    category: Category
    modifiable_lvalue: bool = False
    symbol: Symbol | None = None


@dataclass(frozen=True, slots=True)
class Reference:
    name: ast.Name
    symbol: Symbol
    scope: Scope
    role: Literal["variable", "call"]


@dataclass(slots=True)
class SemanticModel:
    program: ast.Program
    scopes: list[Scope] = field(default_factory=list)
    symbols: list[Symbol] = field(default_factory=list)
    declarations: dict[int, Symbol] = field(default_factory=dict)
    expressions: dict[int, ExpressionInfo] = field(default_factory=dict)
    references: dict[int, Reference] = field(default_factory=dict)
    jump_targets: dict[int, ast.For | ast.While] = field(default_factory=dict)

    def expression(self, node: ast.Expr) -> ExpressionInfo:
        return self.expressions[id(node)]

    def declaration(self, node: ast.Function | ast.Parameter | ast.Local) -> Symbol:
        return self.declarations[id(node)]


def location(span: Span) -> str:
    return f"{span.path}:{span.start.line}:{span.start.column}"


def dump_symbols(model: SemanticModel) -> str:
    lines = ["Scopes"]
    for scope in model.scopes:
        parent = f"S{scope.parent.identity}" if scope.parent is not None else "-"
        lines.append(f"  S{scope.identity} {scope.kind} parent={parent} at {location(scope.span)}")
    lines.append("Symbols")
    for symbol in model.symbols:
        line = (f"  #{symbol.identity} {symbol.kind} {symbol.name} type={symbol.declared_type}"
                f" scope=S{symbol.scope.identity} at {location(symbol.span)}")
        if symbol.signature is not None:
            line += f" signature={symbol.signature}"
        lines.append(line)
        for declaration in symbol.declarations:
            role = "definition" if declaration.body is not None else "prototype"
            lines.append(f"    {role} at {location(declaration.name.span)}")
    lines.append("References")
    references = sorted(model.references.values(), key=lambda ref: ref.name.span.start.offset)
    for ref in references:
        lines.append(f"  {ref.role} {ref.name.spelling} scope=S{ref.scope.identity} at"
                     f" {location(ref.name.span)} -> #{ref.symbol.identity}")
    return "\n".join(lines) + "\n"
