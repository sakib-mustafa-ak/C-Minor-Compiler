"""Scan the course language without preprocessing or normalizing source."""

import re

from .diagnostics import Diagnostic, Position, SourceError, Span
from .tokens import Token

KEYWORDS = frozenset("int void if else while for break continue return".split())
# C23 spellings, including deprecated alternate keywords and reserved _Imaginary.
RESERVED = frozenset("""
    alignas alignof auto bool case char const constexpr default do double enum
    extern false float goto inline long nullptr register restrict short signed
    sizeof static static_assert struct switch thread_local true typedef typeof
    typeof_unqual union unsigned volatile _Alignas _Alignof _Atomic _BitInt
    _Bool _Complex _Decimal32 _Decimal64 _Decimal128 _Generic _Imaginary
    _Noreturn _Static_assert _Thread_local
""".split())
SUPPORTED = frozenset("{ } ( ) ; , + - * / % < <= > >= == != ! && || =".split())
UNSUPPORTED = frozenset("""
    ++ -- += -= *= /= %= << >> <<= >>= &= |= ^= -> ... & | ^ ~ ? : [ ] .
    <: :> <% %> ::
""".split())
PUNCTUATION = re.compile("|".join(
    re.escape(item)
    for item in sorted(SUPPORTED | UNSUPPORTED | {"%:", "#", "%:%:", "##"}, key=lambda item: (-len(item), item))
))
IDENTIFIER = re.compile(r"[A-Za-z_][A-Za-z_0-9]*")
# Consume the whole number-like form before checking the decimal-only profile.
NUMBER = re.compile(r"(?:[0-9]|\.[0-9])(?:[eEpP][+-]|'[A-Za-z_0-9]|[A-Za-z_0-9.])*")
DECIMAL = re.compile(r"0|[1-9][0-9]*")
QUOTE = re.compile(r"""(?:u8|[uUL])?(['"])""")


class Lexer:
    def __init__(self, source: str, path: str):
        self.source = source
        self.path = path
        self.position = Position(0, 1, 1)
        self.line_has_token = False

    @property
    def offset(self) -> int:
        return self.position.offset

    def advance(self, length: int) -> None:
        start = self.position
        end = start.offset + length
        segment = self.source[start.offset:end]
        lines = segment.count("\n")
        if lines:
            column = len(segment) - segment.rfind("\n")
            self.line_has_token = False
        else:
            column = start.column + length
        self.position = Position(end, start.line + lines, column)

    def fail(self, start: Position, message: str, code: str = "LEXICAL_ERROR") -> None:
        raise SourceError(Diagnostic(code, Span(self.path, start, self.position), message))

    def comment(self, end: int) -> None:
        for index in range(self.offset, end):
            if not self.source[index].isascii():
                self.advance(index - self.offset)
                start = self.position
                self.advance(1)
                self.fail(start, "non-ASCII source character")
        self.advance(end - self.offset)

    def quoted(self, quote: re.Match[str], start: Position) -> None:
        self.advance(len(quote[0]))
        escaped = False
        while self.offset < len(self.source):
            char = self.source[self.offset]
            if self.source.startswith(("\\\n", "\\\r\n"), self.offset):
                splice = self.position
                self.advance(3 if self.source.startswith("\\\r\n", self.offset) else 2)
                self.fail(splice, "line splicing is outside C Minor", "UNSUPPORTED_LINE_SPLICING")
            if char in "\r\n":
                break
            if not char.isascii():
                invalid = self.position
                self.advance(1)
                self.fail(invalid, "non-ASCII source character")
            self.advance(1)
            if char == quote[1] and not escaped:
                self.fail(start, "quoted literals are outside C Minor", "UNSUPPORTED_FEATURE")
            escaped = char == "\\" and not escaped
        self.fail(start, "unterminated quoted literal")

    def token(self) -> Token:
        source, start = self.source, self.position
        offset = start.offset
        if source.startswith(("\\\n", "\\\r\n"), offset):
            self.advance(3 if source.startswith("\\\r\n", offset) else 2)
            self.fail(start, "line splicing is outside C Minor", "UNSUPPORTED_LINE_SPLICING")
        quote = QUOTE.match(source, offset)
        if quote:
            self.quoted(quote, start)

        if match := IDENTIFIER.match(source, offset):
            text = match[0]
            self.advance(len(text))
            if text in RESERVED:
                self.fail(start, f"keyword {text!r} is outside C Minor", "UNSUPPORTED_FEATURE")
            kind = text if text in KEYWORDS else "identifier"
        elif match := NUMBER.match(source, offset):
            text = match[0]
            self.advance(len(text))
            if not DECIMAL.fullmatch(text) or len(text) > 10 or (len(text) == 10 and text > "2147483647"):
                preview = text[:40] + ("..." if len(text) > 40 else "")
                self.fail(start, f"integer literal {preview!r} is outside C Minor", "UNSUPPORTED_FEATURE")
            kind = "integer"
        elif match := PUNCTUATION.match(source, offset):
            text = match[0]
            self.advance(len(text))
            if text in {"#", "%:", "##", "%:%:"}:
                if not self.line_has_token:
                    self.fail(start, "preprocessing directives are outside C Minor", "UNSUPPORTED_PREPROCESSING_DIRECTIVE")
                self.fail(start, f"unexpected {text!r} outside a directive position")
            if text in UNSUPPORTED:
                self.fail(start, f"punctuator {text!r} is outside C Minor", "UNSUPPORTED_FEATURE")
            kind = text
        else:
            char = source[offset]
            self.advance(1)
            self.fail(start, f"unexpected source character {char!r}")
        self.line_has_token = True
        return Token(kind, text, Span(self.path, start, self.position))

    def scan(self) -> tuple[Token, ...]:
        tokens = []
        source = self.source
        while self.offset < len(source):
            offset = self.offset
            if source.startswith("\r\n", offset):
                self.advance(2)
            elif source[offset] in " \t\v\f\n":
                self.advance(1)
            elif source.startswith("//", offset):
                end = source.find("\n", offset + 2)
                self.comment(len(source) if end == -1 else end)
            elif source.startswith("/*", offset):
                end = source.find("*/", offset + 2)
                if end == -1:
                    start = self.position
                    self.advance(len(source) - offset)
                    self.fail(start, "unterminated block comment")
                self.comment(end + 2)
            else:
                tokens.append(self.token())
        tokens.append(Token("EOF", "", Span(self.path, self.position, self.position)))
        return tuple(tokens)


def lex(source: str, path: str = "<input>") -> tuple[Token, ...]:
    return Lexer(source, path).scan()
