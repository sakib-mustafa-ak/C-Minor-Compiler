"""Validate source semantics and retain bindings for later IR generation."""

from . import ast_nodes as ast
from .diagnostics import Diagnostic, SourceError, Span
from .symbols import ExpressionInfo, Reference, Scope, SemanticModel, Signature, Symbol, location

INT_VALUE = ExpressionInfo("int")


class Analyzer:
    def __init__(self, program: ast.Program):
        self.model = SemanticModel(program)
        self.file = self.new_scope("file", program.span, None)
        self.loops: list[ast.For | ast.While] = []

    def new_scope(self, kind: str, span: Span, parent: Scope | None) -> Scope:
        scope = Scope(len(self.model.scopes), kind, span, parent)
        self.model.scopes.append(scope)
        return scope

    def new_symbol(self, name, kind, declared_type, scope, signature=None) -> Symbol:
        symbol = Symbol(len(self.model.symbols) + 1, name.spelling, kind, declared_type,
                        scope, name.span, signature)
        scope.bindings[symbol.name] = symbol
        self.model.symbols.append(symbol)
        return symbol

    @staticmethod
    def fail(code: str, span: Span, message: str, related: Span | None = None) -> None:
        if related is not None:
            message += f" (related declaration at {location(related)})"
        raise SourceError(Diagnostic(code, span, message))

    def run(self) -> SemanticModel:
        program = self.model.program
        # Register only one external at a time. Its own body sees that declaration.
        for function in program.functions:
            self.function(function)

        main = self.file.bindings.get("main")
        if main is None or main.definition is None:
            self.fail("NAME_ERROR", main.span if main else program.span,
                      "missing definition of int main(void)")
        for symbol in self.file.bindings.values():
            if symbol.definition is None:
                self.fail("NAME_ERROR", symbol.span, f"function {symbol.name!r} has no definition")
        return self.model

    def function(self, node: ast.Function) -> None:
        name = node.name
        signature = Signature(node.return_type, len(node.parameters))
        if signature.arity > 6:
            self.fail("CALL_ERROR", node.parameters[6].span, "functions may have at most six parameters")
        if name.spelling == "main" and signature != Signature("int", 0):
            self.fail("TYPE_ERROR", name.span, "main must have signature int main(void)")
        symbol = self.file.bindings.get(name.spelling)
        if symbol is None:
            symbol = self.new_symbol(name, "function", node.return_type, self.file, signature)
        elif symbol.signature != signature:
            self.fail("TYPE_ERROR", name.span,
                      f"conflicting signature for {name.spelling!r}: {signature}, expected {symbol.signature}",
                      symbol.span)
        if node.body is not None and symbol.definition is not None:
            self.fail("NAME_ERROR", name.span, f"duplicate definition of {name.spelling!r}",
                      symbol.definition.name.span)
        symbol.declarations.append(node)
        self.model.declarations[id(node)] = symbol
        scope = self.new_scope("prototype" if node.body is None else "function", node.span, self.file)
        for parameter in node.parameters:
            if parameter.name is not None:
                self.variable(parameter, parameter.name, "parameter", scope)
        if node.body is None:
            return

        symbol.definition = node
        self.block(node.body, scope, node.return_type)
        if node.return_type == "int":
            final = node.body.items[-1] if node.body.items else None
            if not isinstance(final, ast.Return):
                self.fail("RETURN_ERROR", final.span if final is not None else node.body.span,
                          "int function requires an explicit final top-level return expression")

    def variable(self, node, name, kind, scope) -> None:
        previous = scope.bindings.get(name.spelling)
        if previous is not None:
            self.fail("NAME_ERROR", name.span, f"duplicate declaration of {name.spelling!r}", previous.span)
        self.model.declarations[id(node)] = self.new_symbol(name, kind, "int", scope)

    def local(self, node: ast.Local, scope: Scope) -> None:
        self.variable(node, node.name, "local", scope)
        if node.initializer is not None:
            self.expression(node.initializer, scope)
            self.require_int(node.initializer, "initializer")

    def block(self, node: ast.Block, scope: Scope, result: str) -> None:
        for item in node.items:
            if isinstance(item, ast.Local):
                self.local(item, scope)
            else:
                self.statement(item, scope, result)

    def statement(self, node: ast.Statement, scope: Scope, result: str) -> None:
        match node:
            case ast.Block():
                self.block(node, self.new_scope("block", node.span, scope), result)
            case ast.ExpressionStatement(expression=expression):
                if expression is not None:
                    self.expression(expression, scope)
            case ast.If(condition=condition, then_branch=then, else_branch=otherwise):
                self.condition(condition, scope)
                self.statement(then, scope, result)
                if otherwise is not None:
                    self.statement(otherwise, scope, result)
            case ast.While(condition=condition, body=body):
                self.condition(condition, scope)
                self.loop_body(node, body, scope, result)
            case ast.For(initializer=init, condition=condition, update=update, body=body):
                loop_scope = self.new_scope("for", node.span, scope)
                if isinstance(init, ast.Local):
                    self.local(init, loop_scope)
                elif init is not None:
                    self.expression(init, loop_scope)
                if condition is not None:
                    self.condition(condition, loop_scope)
                if update is not None:
                    self.expression(update, loop_scope)
                self.loop_body(node, body, loop_scope, result)
            case ast.Jump(kind=kind):
                if not self.loops:
                    self.fail("CONTROL_FLOW_ERROR", node.span, f"{kind} is only valid inside a loop")
                self.model.jump_targets[id(node)] = self.loops[-1]
            case ast.Return(expression=expression):
                if result == "void":
                    if expression is not None:
                        self.fail("RETURN_ERROR", node.span, "void function requires return without an expression")
                elif expression is None:
                    self.fail("RETURN_ERROR", node.span, "int function requires a return expression")
                else:
                    self.expression(expression, scope)
                    self.require_int(expression, "return value", "RETURN_ERROR")
            case _:
                raise AssertionError(f"unhandled statement {type(node).__name__}")

    def loop_body(self, node, body, scope, result) -> None:
        self.loops.append(node)
        self.statement(body, scope, result)
        self.loops.pop()

    def condition(self, expression, scope) -> None:
        self.expression(expression, scope)
        self.require_int(expression, "condition")

    def require_int(self, node, context, code="TYPE_ERROR") -> None:
        if self.model.expression(node).category != "int":
            self.fail(code, node.span, f"{context} requires int, found void")

    def resolve(self, name: ast.Name, scope: Scope, role) -> Symbol:
        symbol = scope.lookup(name.spelling)
        if symbol is None:
            kind = "function" if role == "call" else "identifier"
            self.fail("NAME_ERROR", name.span, f"{kind} {name.spelling!r} is not declared before use")
        self.model.references[id(name)] = Reference(name, symbol, scope, role)
        return symbol

    def bind_call(self, node: ast.Call, scope: Scope) -> None:
        symbol = self.resolve(node.callee, scope, "call")
        signature = symbol.signature
        if signature is None:
            self.fail("CALL_ERROR", node.callee.span, f"{symbol.name!r} resolves to a {symbol.kind}, not a function",
                      symbol.span)
        if len(node.arguments) != signature.arity:
            self.fail("CALL_ERROR", node.callee.span,
                      f"{symbol.name!r} expects {signature.arity} argument(s), got {len(node.arguments)}", symbol.span)

    def expression(self, root: ast.Expr, scope: Scope) -> None:
        # Postorder work stack also handles long left-associated trees from valid input.
        pending = [(root, False)]
        while pending:
            node, children_checked = pending.pop()
            if children_checked:
                self.model.expressions[id(node)] = self.classify(node, scope)
                continue
            pending.append((node, True))
            match node:
                case ast.Group(expression=inner) | ast.Unary(operand=inner):
                    pending.append((inner, False))
                case ast.Binary(left=left, right=right) | ast.Assignment(target=left, value=right):
                    pending.extend(((right, False), (left, False)))
                case ast.Call(arguments=arguments):
                    self.bind_call(node, scope)
                    pending.extend((arg, False) for arg in reversed(arguments))

    def classify(self, node: ast.Expr, scope: Scope) -> ExpressionInfo:
        match node:
            case ast.Integer():
                return INT_VALUE
            case ast.Name():
                symbol = self.resolve(node, scope, "variable")
                if symbol.kind == "function":
                    self.fail("TYPE_ERROR", node.span, "function names are only valid in direct calls", symbol.span)
                return ExpressionInfo("int", True, symbol)
            case ast.Group(expression=inner):
                return self.model.expression(inner)
            case ast.Unary(operand=operand):
                self.require_int(operand, "unary operand")
            case ast.Binary(left=left, right=right):
                self.require_int(left, "left operand")
                self.require_int(right, "right operand")
            case ast.Assignment(target=target, value=value):
                if not self.model.expression(target).modifiable_lvalue:
                    self.fail("TYPE_ERROR", target.span, "assignment target must be a modifiable int identifier")
                self.require_int(value, "assignment value")
            case ast.Call(callee=callee, arguments=arguments):
                for argument in arguments:
                    self.require_int(argument, "function argument", "CALL_ERROR")
                symbol = self.model.references[id(callee)].symbol
                return ExpressionInfo(symbol.declared_type)
            case _:
                raise AssertionError(f"unhandled expression {type(node).__name__}")
        return INT_VALUE


def analyze(program: ast.Program) -> SemanticModel:
    return Analyzer(program).run()
