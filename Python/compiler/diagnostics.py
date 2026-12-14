"""Source locations and structured front-end failures."""

from dataclasses import dataclass


@dataclass(frozen=True, slots=True)
class Position:
    offset: int
    line: int
    column: int


@dataclass(frozen=True, slots=True)
class Span:
    path: str
    start: Position
    end: Position

    def through(self, last: "Span") -> "Span":
        return Span(self.path, self.start, last.end)


@dataclass(frozen=True, slots=True)
class Diagnostic:
    code: str
    span: Span
    message: str
    severity: str = "error"

    def __str__(self) -> str:
        start = self.span.start
        return f"{self.span.path}:{start.line}:{start.column}: {self.severity} [{self.code}]: {self.message}"


class SourceError(Exception):
    def __init__(self, *diagnostics: Diagnostic):
        self.diagnostics = diagnostics
        super().__init__("\n".join(map(str, diagnostics)))
