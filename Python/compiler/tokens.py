"""Token representation shared by the lexer and parser."""

from dataclasses import dataclass
from typing import Iterable

from .diagnostics import Span


@dataclass(frozen=True, slots=True)
class Token:
    kind: str
    text: str
    span: Span


def dump_tokens(tokens: Iterable[Token]) -> str:
    lines = []
    for token in tokens:
        start, end = token.span.start, token.span.end
        lines.append(
            f"{token.span.path}:{start.line}:{start.column}-{end.line}:{end.column}"
            f" {token.kind} {token.text!r}"
        )
    return "\n".join(lines) + "\n"
