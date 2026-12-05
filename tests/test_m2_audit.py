"""Targeted M2 audit. Run as a module to emit comparison evidence as JSON."""

import itertools
import json
import sys
import unittest

from compiler import ast_nodes as ast
from compiler.diagnostics import SourceError
from compiler.lexer import lex
from compiler.parser import parse

PATH = "audit.cm"
DIRECTIVE = "UNSUPPORTED_PREPROCESSING_DIRECTIVE"
FEATURE = "UNSUPPORTED_FEATURE"
LEXICAL = "LEXICAL_ERROR"
SPLICE = "UNSUPPORTED_LINE_SPLICING"
SYNTAX = "SYNTAX_ERROR"


def diagnostic(code, line, column, end_column, end_line=None):
    return [[code, "error", PATH, line, column, end_line or line, end_column]]


def expression_shape(node):
    match node:
        case ast.Name(spelling=name):
            return name
        case ast.Integer(value=value):
            return value
        case ast.Group(expression=expression):
            return ["group", expression_shape(expression)]
        case ast.Unary(operator=op, operand=operand):
            return [op, expression_shape(operand)]
        case ast.Binary(operator=op, left=left, right=right):
            return [op, expression_shape(left), expression_shape(right)]
        case ast.Assignment(target=target, value=value):
            return ["=", expression_shape(target), expression_shape(value)]
        case ast.Call(callee=callee, arguments=arguments):
            return ["call", expression_shape(callee), *map(expression_shape, arguments)]
        case _:
            raise AssertionError(f"unexpected expression {node!r}")


def token_shapes(tokens):
    return [
        [t.kind, t.text, t.span.start.line, t.span.start.column,
         t.span.end.line, t.span.end.column]
        for t in tokens if t.kind != "EOF"
    ]


def for_shape(program):
    loop = program.functions[0].body.items[0]
    initializer = loop.initializer
    return [
        type(initializer).__name__,
        loop.condition is not None,
        loop.update is not None,
        isinstance(loop.body, ast.ExpressionStatement) and loop.body.expression is None,
    ]


def function_shapes(program):
    return [
        [fn.name.spelling, [p.name.spelling if p.name else None for p in fn.parameters],
         fn.body is not None]
        for fn in program.functions
    ]


def dangling_else(program):
    outer = program.functions[0].body.items[0].body
    return [outer.then_branch.then_branch.kind, outer.then_branch.else_branch.kind,
            outer.else_branch is None]


def cases():
    for source, code, line, column, end in (
        ("#include <stdio.h>", DIRECTIVE, 1, 1, 2),
        ("  \t#define N 1", DIRECTIVE, 1, 4, 5),
        ("/* hi */#if 0", DIRECTIVE, 1, 9, 10),
        ("x /* hi */ #endif", LEXICAL, 1, 12, 13),
        ("x /*\n*/#pragma once", DIRECTIVE, 2, 3, 4),
        ("x /*\r\n*/%:define N 1", DIRECTIVE, 2, 3, 5),
        ("%:define N 1", DIRECTIVE, 1, 1, 3),
        ("x %:define X", LEXICAL, 1, 3, 5),
        ("x ##", LEXICAL, 1, 3, 5),
        ("x %:%:", LEXICAL, 1, 3, 7),
        ("x\n  @", LEXICAL, 2, 3, 4),
        ("x\r\n  @", LEXICAL, 2, 3, 4),
        ("int bool;", FEATURE, 1, 5, 9),
        ("int typeof_unqual;", FEATURE, 1, 5, 18),
        ("int _BitInt;", FEATURE, 1, 5, 12),
        ("int naïve;", LEXICAL, 1, 7, 8),
        ("/*é*/", LEXICAL, 1, 3, 4),
    ):
        yield "lex", source, diagnostic(code, line, column, end), None
    for newline in ("\n", "\r\n"):
        yield "lex", "x\\" + newline + "y", diagnostic(SPLICE, 1, 2, 1, 2), None
        yield "lex", '"' + "\\" * 2 + newline + '"', diagnostic(SPLICE, 1, 3, 1, 2), None
    for form in ("++", "--", "+=", "-=", "*=", "/=", "%=", "<<", ">>", "<<=", ">>=", "->", "&=", "|=", "^=",
                 "00", "012", "0x10", "0b10", "1.0", ".1", "1e-3", "0x1p+2", "4u", "1'000", "2147483648"):
        yield "lex", "x " + form, diagnostic(FEATURE, 1, 3, 3 + len(form)), None
    for source, wanted in (
        ("a/**/b", [["identifier", "a", 1, 1, 1, 2], ["identifier", "b", 1, 6, 1, 7]]),
        ("// #include %:define\nx", [["identifier", "x", 2, 1, 2, 2]]),
        ("/* #if %:define */x", [["identifier", "x", 1, 19, 1, 20]]),
        ("// \\\r\nx", [["identifier", "x", 2, 1, 2, 2]]),
        ("/* \\\nx */y", [["identifier", "y", 2, 5, 2, 6]]),
    ):
        yield "lex", source, wanted, token_shapes
    for expression, wanted in (
        ("a = b = 5", ["=", "a", ["=", "b", 5]]),
        ("a - b - c", ["-", ["-", "a", "b"], "c"]),
        ("a + b * c", ["+", "a", ["*", "b", "c"]]),
        ("(a + b) * c", ["*", ["group", ["+", "a", "b"]], "c"]),
        ("a || b && c", ["||", "a", ["&&", "b", "c"]]),
        ("!a == b", ["==", ["!", "a"], "b"]),
        ("a = (b = c)", ["=", "a", ["group", ["=", "b", "c"]]]),
        ("f(g(1), h(2))", ["call", "f", ["call", "g", 1], ["call", "h", 2]]),
        ("(a + b) = 5", ["=", ["group", ["+", "a", "b"]], 5]),
        ("f() = 5", ["=", ["call", "f"], 5]),
    ):
        yield ("parse", f"int main(void){{return {expression};}}", wanted,
               lambda program: expression_shape(program.functions[0].body.items[0].expression))
    for init, cond, update in itertools.product(("", "i=0", "int i=0"), ("", "i<3"), ("", "i=i+1")):
        initializer = {"": "NoneType", "i=0": "Assignment", "int i=0": "Local"}[init]
        yield ("parse", f"int main(void){{for({init};{cond};{update}); return 0;}}",
               [initializer, bool(cond), bool(update), True], for_shape)
    yield ("parse", "int f(int, int named); void g(void); void g(void){}",
           [["f", [None, "named"], False], ["g", [], False], ["g", [], True]], function_shapes)
    yield ("parse", "int main(void){while(1) if(a) if(b) break; else continue; return 0;}",
           ["break", "continue", True], dangling_else)
    yield "parse", "int f();", diagnostic(SYNTAX, 1, 7, 8), None
    yield "parse", "int f(int){}", diagnostic(SYNTAX, 1, 7, 10), None
    yield ("parse", "int bad(void){return +;}\nint good(void){return 0;}\nint bad2(void){return !;}",
           diagnostic(SYNTAX, 1, 23, 24) + diagnostic(SYNTAX, 3, 24, 25), None)


def run_audit():
    results = []
    for stage, source, expected, inspect in cases():
        try:
            tokens = lex(source, PATH)
            value = parse(tokens) if stage == "parse" else tokens
            observed = inspect(value) if inspect else "unexpectedly succeeded"
        except SourceError as error:
            observed = []
            for item in error.diagnostics:
                start, end = item.span.start, item.span.end
                observed.extend(diagnostic(item.code, start.line, start.column, end.column, end.line))
                observed[-1][1:3] = [item.severity, item.span.path]
        results.append({
            "stage": stage, "source": source, "expected": expected, "observed": observed,
            "passed": expected == observed,
        })
    return results


class M2AuditTests(unittest.TestCase):
    def test_targeted_source_cases(self):
        for result in run_audit():
            with self.subTest(stage=result["stage"], source=result["source"]):
                self.assertEqual(result["expected"], result["observed"])


if __name__ == "__main__":
    results = run_audit()
    json.dump({
        "distinct_inputs": len({result["source"] for result in results}),
        "passed": sum(result["passed"] for result in results),
        "failed": sum(not result["passed"] for result in results),
        "cases": results,
    }, sys.stdout, indent=2)
    print()
    sys.exit(int(not all(result["passed"] for result in results)))
