"""Recursive descent for declarations and statements, with precedence climbing."""

from . import ast_nodes as ast
from .diagnostics import Diagnostic, SourceError
from .tokens import Token

PRECEDENCE = {
    "=": 1, "||": 2, "&&": 3, "==": 4, "!=": 4,
    "<": 5, "<=": 5, ">": 5, ">=": 5, "+": 6, "-": 6,
    "*": 7, "/": 7, "%": 7,
}
UNARY = {"+", "-", "!"}
MAX_NESTING = 128
MAX_SYNTAX_ERRORS = 8


class Parser:
    def __init__(self, tokens: tuple[Token, ...]):
        self.tokens = tokens
        self.index = 0
        self.depth = 0

    @property
    def current(self) -> Token:
        return self.tokens[self.index]

    def advance(self) -> Token:
        token = self.current
        if token.kind != "EOF":
            self.index += 1
        return token

    def fail(self, message: str, code: str = "SYNTAX_ERROR", token: Token | None = None) -> None:
        raise SourceError(Diagnostic(code, (token or self.current).span, message))

    def expect(self, kind: str) -> Token:
        if self.current.kind != kind:
            found = repr(self.current.text) if self.current.kind != "EOF" else "end of input"
            expected = kind if kind == "identifier" else repr(kind)
            self.fail(f"expected {expected}, found {found}")
        return self.advance()

    def accept(self, kind: str) -> bool:
        if self.current.kind != kind:
            return False
        self.advance()
        return True

    def enter(self) -> None:
        if self.depth >= MAX_NESTING:
            self.fail(f"parser nesting exceeds {MAX_NESTING}", "LIMIT_ERROR")
        self.depth += 1

    def name(self) -> ast.Name:
        token = self.expect("identifier")
        return ast.Name(token.span, token.text)

    def declared_name(self) -> ast.Name:
        if self.current.kind == "*":
            self.fail("pointer declarators are outside C Minor", "UNSUPPORTED_FEATURE")
        return self.name()

    def program(self) -> ast.Program:
        first = self.current.span
        functions = []
        errors = []
        while self.current.kind != "EOF":
            start = self.index
            try:
                functions.append(self.external())
            except SourceError as error:
                errors.extend(error.diagnostics)
                if len(errors) >= MAX_SYNTAX_ERRORS or error.diagnostics[0].code == "LIMIT_ERROR":
                    break
                self.recover_external(start)
        if errors:
            raise SourceError(*errors)
        return ast.Program(first.through(self.current.span), tuple(functions))

    def recover_external(self, start: int) -> None:
        # Resume at a plausible file-level function header, past the failing start.
        braces = 0
        self.index = start
        while self.current.kind != "EOF":
            kind = self.current.kind
            if (self.index > start and braces == 0 and kind in {"int", "void"}
                    and self.tokens[self.index + 1].kind == "identifier"
                    and self.tokens[self.index + 2].kind == "("):
                return
            if kind == "{":
                braces += 1
            elif kind == "}":
                braces = max(0, braces - 1)
            self.advance()

    def external(self) -> ast.Function:
        if self.current.kind not in {"int", "void"}:
            self.fail("expected a function declaration or definition")
        start = self.advance()
        name = self.declared_name()
        if self.current.kind in {";", "=", ","}:
            self.fail("global objects are outside C Minor", "UNSUPPORTED_FEATURE", self.tokens[self.index - 1])
        self.expect("(")
        parameters = []
        unnamed = None
        if not self.accept("void"):
            while True:
                parameter = self.expect("int")
                param_name = None
                if self.current.kind in {"identifier", "*"}:
                    param_name = self.declared_name()
                else:
                    unnamed = unnamed or parameter
                span = parameter.span.through(param_name.span) if param_name else parameter.span
                parameters.append(ast.Parameter(span, param_name))
                if not self.accept(","):
                    break
        self.expect(")")
        if self.accept(";"):
            return ast.Function(start.span.through(self.tokens[self.index - 1].span),
                                start.kind, name, tuple(parameters), None)
        if self.current.kind == "{" and unnamed:
            self.fail("function definition parameters require names", token=unnamed)
        body = self.block()
        return ast.Function(start.span.through(body.span), start.kind, name, tuple(parameters), body)

    def block(self) -> ast.Block:
        start = self.expect("{")
        items = []
        while self.current.kind not in {"}", "EOF"}:
            items.append(self.local() if self.current.kind == "int" else self.statement())
        close = self.expect("}")
        return ast.Block(start.span.through(close.span), tuple(items))

    def local(self) -> ast.Local:
        start = self.expect("int")
        name = self.declared_name()
        initializer = self.expression() if self.accept("=") else None
        if self.current.kind == ",":
            self.fail("multiple declarators are outside C Minor", "UNSUPPORTED_FEATURE")
        end = self.expect(";")
        return ast.Local(start.span.through(end.span), name, initializer)

    def condition(self) -> ast.Expr:
        self.expect("(")
        condition = self.expression()
        self.expect(")")
        return condition

    def statement(self) -> ast.Statement:
        self.enter()
        try:
            return self.read_statement()
        finally:
            self.depth -= 1

    def read_statement(self) -> ast.Statement:
        start = self.current
        if start.kind == "{":
            return self.block()
        if self.accept("if"):
            condition = self.condition()
            then_branch = self.statement()
            else_branch = self.statement() if self.accept("else") else None
            return ast.If(start.span.through((else_branch or then_branch).span),
                          condition, then_branch, else_branch)
        if self.accept("while"):
            condition = self.condition()
            body = self.statement()
            return ast.While(start.span.through(body.span), condition, body)
        if self.accept("for"):
            return self.for_statement(start)
        if start.kind in {"break", "continue"}:
            self.advance()
            end = self.expect(";")
            return ast.Jump(start.span.through(end.span), start.kind)
        if self.accept("return"):
            expression = self.optional_expression(";")
            end = self.expect(";")
            return ast.Return(start.span.through(end.span), expression)
        expression = self.optional_expression(";")
        end = self.expect(";")
        return ast.ExpressionStatement(start.span.through(end.span), expression)

    def for_statement(self, start: Token) -> ast.For:
        self.expect("(")
        if self.current.kind == "int":
            initializer = self.local()
        else:
            initializer = self.optional_expression(";")
            self.expect(";")
        condition = self.optional_expression(";")
        self.expect(";")
        update = self.optional_expression(")")
        self.expect(")")
        body = self.statement()
        return ast.For(start.span.through(body.span), initializer, condition, update, body)

    def optional_expression(self, end: str) -> ast.Expr | None:
        return None if self.current.kind == end else self.expression()

    def expression(self, minimum: int = 1) -> ast.Expr:
        self.enter()
        try:
            left = self.prefix()
            while PRECEDENCE.get(self.current.kind, 0) >= minimum:
                operator = self.advance().kind
                precedence = PRECEDENCE[operator]
                # Equal precedence stays on the RHS only for assignment.
                right = self.expression(precedence if operator == "=" else precedence + 1)
                span = left.span.through(right.span)
                left = ast.Assignment(span, left, right) if operator == "=" else ast.Binary(span, operator, left, right)
            return left
        finally:
            self.depth -= 1

    def prefix(self) -> ast.Expr:
        start = self.advance()
        if start.kind in UNARY:
            operand = self.expression(max(PRECEDENCE.values()) + 1)
            return ast.Unary(start.span.through(operand.span), start.kind, operand)
        if start.kind == "integer":
            return ast.Integer(start.span, int(start.text))
        if start.kind == "identifier":
            name = ast.Name(start.span, start.text)
            if not self.accept("("):
                return name
            arguments = []
            if self.current.kind != ")":
                arguments.append(self.expression())
                while self.accept(","):
                    arguments.append(self.expression())
            end = self.expect(")")
            return ast.Call(start.span.through(end.span), name, tuple(arguments))
        if start.kind == "(":
            if self.current.kind in {"int", "void"}:
                self.fail("cast expressions are outside C Minor", "UNSUPPORTED_FEATURE")
            expression = self.expression()
            end = self.expect(")")
            return ast.Group(start.span.through(end.span), expression)
        if start.kind == "*":
            self.fail("pointer expressions are outside C Minor", "UNSUPPORTED_FEATURE", start)
        self.fail("expected an expression", token=start)


def parse(tokens: tuple[Token, ...]) -> ast.Program:
    return Parser(tokens).program()
