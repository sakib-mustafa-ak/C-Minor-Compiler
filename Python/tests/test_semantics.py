"""M3 semantic cases with independent expected outcomes and source locations."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from compiler.diagnostics import SourceError
from compiler.lexer import lex
from compiler.parser import parse
from compiler.semantics import analyze
from compiler.symbols import dump_symbols
from tests.test_frontend import capacity_source

ROOT = Path(__file__).resolve().parents[1]
MAIN = "int main(void){return 0;}"
VOID = "void v(void){} "
INT_FN = "int f(int n){return n;} "


def run_source(source, path="semantic.cm"):
    return analyze(parse(lex(source, path)))


def positive_cases():
    yield "earlier prototype", "int f(void); int main(void){return f();} int f(void){return 0;}"
    yield "direct recursion", "int f(int n){if(n) return f(n-1); return 0;} int main(void){return f(2);}"
    yield "mutual recursion", """
int a(int); int b(int);
int a(int n){if(n) return b(n-1); return 0;}
int b(int n){if(n) return a(n-1); return 0;}
int main(void){return a(2);}
"""
    yield "repeated prototypes", "int f(int); int f(int x); int f(int y){return y;} int f(int z); " + MAIN
    yield "parameter shadow", "int f(int x){{int x=1; x=x+2;} return x;} " + MAIN
    yield "outer restored", "int main(void){int x=1; {int x=2; x=x+1;} return x-1;}"
    yield "local shadows function", INT_FN + "int main(void){{int f=1; f=f+1;} return f(0);}"
    yield "for lifetime", "int main(void){int i=2; for(int i=0;i<3;i=i+1){int j=i; j=j+1;} return i-2;}"
    yield "grouped assignment", "int main(void){int x=0; ((x))=1; return x-1;}"
    yield "chained assignment", "int main(void){int a=0; int b=0; return (a=b=5)-5;}"
    yield "discard void", VOID + "int main(void){(v()); for(v();0;v()) ; return 0;}"
    yield "void return", "void v(void){return;} " + MAIN
    yield "nested jumps", "int main(void){while(1){for(;;){continue; break;} break;} return 0;}"
    yield "early and final int returns", "int main(void){if(1) return 0; return 1;}"
    yield "uninitialized accepted statically", "int main(void){int x; return x;}"
    yield "initializer declaration already visible", "int main(void){int x=(x=0); return x;}"
    yield "boundary", capacity_source()
    yield "long left-associated expression", "int main(void){return " + "+".join(["0"] * 2200) + ";}"
    for count in range(7):
        params = ",".join(f"int p{i}" for i in range(count)) or "void"
        args = ",".join("0" for _ in range(count))
        yield f"arity {count}", f"int f({params}){{return 0;}} int main(void){{return f({args});}}"


def negative_cases():
    # Mark the independently expected diagnostic start with a tilde.
    return (
        ("forward call", "int main(void){return ~f();} int f(void){return 0;}", "NAME_ERROR"),
        ("mutual recursion without prototype", "int f(void){return ~g();} int g(void){return f();} " + MAIN, "NAME_ERROR"),
        ("return type conflict", "int f(void); void ~f(void){} " + MAIN, "TYPE_ERROR"),
        ("arity conflict", "int f(int); int ~f(void){return 0;} " + MAIN, "TYPE_ERROR"),
        ("duplicate definition", "int f(void){return 0;} int ~f(void){return 1;} " + MAIN, "NAME_ERROR"),
        ("unresolved prototype", "int ~f(void); " + MAIN, "NAME_ERROR"),
        ("unknown ordinary call", "int main(void){return ~missing();}", "NAME_ERROR"),
        ("local before declaration", "int main(void){~x=0; int x; return 0;}", "NAME_ERROR"),
        ("duplicate parameters", "int f(int x,int ~x){return x;} " + MAIN, "NAME_ERROR"),
        ("duplicate prototype names", "int f(int x,int ~x); " + MAIN, "NAME_ERROR"),
        ("parameter redeclared", "int f(int x){int ~x; return 0;} " + MAIN, "NAME_ERROR"),
        ("local redeclared", "int main(void){int x; int ~x; return 0;}", "NAME_ERROR"),
        ("inner binding gone", "int main(void){{int x=0;} return ~x;}", "NAME_ERROR"),
        ("for binding gone", "int main(void){for(int i=0;i<1;i=i+1) ; return ~i;}", "NAME_ERROR"),
        ("for body local unavailable in update", "int main(void){for(;0;~i=1){int i;} return 0;}", "NAME_ERROR"),
        ("local hides callee", INT_FN + "int main(void){int f=0; return ~f(0);}", "CALL_ERROR"),
        ("parameter hides callee", INT_FN + "int g(int f){return ~f(0);} " + MAIN, "CALL_ERROR"),
        ("arithmetic assignment target", "int main(void){int x=0; ~(x+1)=0; return 0;}", "TYPE_ERROR"),
        ("literal assignment target", "int main(void){~3=0; return 0;}", "TYPE_ERROR"),
        ("function assignment target", INT_FN + "int main(void){~f=1; return 0;}", "TYPE_ERROR"),
        ("call assignment target", INT_FN + "int main(void){~f(0)=1; return 0;}", "TYPE_ERROR"),
        ("assignment result is not lvalue", "int main(void){int x=0; ~(x=1)=2; return 0;}", "TYPE_ERROR"),
        ("function as value", INT_FN + "int main(void){return ~f;}", "TYPE_ERROR"),
        ("void right operand", VOID + "int main(void){return 1 + ~v();}", "TYPE_ERROR"),
        ("void unary operand", VOID + "int main(void){return !~v();}", "TYPE_ERROR"),
        ("void logical operand", VOID + "int main(void){return 0 && ~v();}", "TYPE_ERROR"),
        ("void if condition", VOID + "int main(void){if(~v()) ; return 0;}", "TYPE_ERROR"),
        ("void while condition", VOID + "int main(void){while(~v()) ; return 0;}", "TYPE_ERROR"),
        ("void for condition", VOID + "int main(void){for(;~v();) ; return 0;}", "TYPE_ERROR"),
        ("void initializer", VOID + "int main(void){int x=~v(); return 0;}", "TYPE_ERROR"),
        ("void assignment value", VOID + "int main(void){int x; x=~v(); return 0;}", "TYPE_ERROR"),
        ("void argument", VOID + INT_FN + "int main(void){return f(~v());}", "CALL_ERROR"),
        ("void return value", VOID + "int main(void){return ~v();}", "RETURN_ERROR"),
        ("too few arguments", INT_FN + "int main(void){return ~f();}", "CALL_ERROR"),
        ("too many arguments", INT_FN + "int main(void){return ~f(0,1);}", "CALL_ERROR"),
        ("seven parameters", "int f(int a,int b,int c,int d,int e,int f,~int g); " + MAIN, "CALL_ERROR"),
        ("break outside", "int main(void){~break; return 0;}", "CONTROL_FLOW_ERROR"),
        ("continue after loop", "int main(void){while(0) ; ~continue; return 0;}", "CONTROL_FLOW_ERROR"),
        ("int bare return", "int main(void){~return;}", "RETURN_ERROR"),
        ("void valued return", "void v(void){~return 1;} " + MAIN, "RETURN_ERROR"),
        ("void return with void expression", "void v(void){~return v();} " + MAIN, "RETURN_ERROR"),
        ("int empty body", "int main(void)~{}", "RETURN_ERROR"),
        ("int body ends in if", "int main(void){~if(1) return 0; else return 1;}", "RETURN_ERROR"),
        ("int body ends in empty statement", "int main(void){return 0;~;}", "RETURN_ERROR"),
        ("missing main", "~int f(void){return 0;}", "NAME_ERROR"),
        ("main prototype only", "int ~main(void);", "NAME_ERROR"),
        ("main wrong return", "void ~main(void){}", "TYPE_ERROR"),
        ("main has parameters", "int ~main(int x){return x;}", "TYPE_ERROR"),
        ("duplicate main", MAIN + " int ~main(void){return 0;}", "NAME_ERROR"),
    )


def run_cases():
    cases = [(name, source, None) for name, source in positive_cases()]
    for name, marked, code in negative_cases():
        offset = marked.index("~")
        before = marked[:offset]
        cases.append((name, marked.replace("~", "", 1), {
            "code": code, "path": "semantic.cm", "severity": "error",
            "line": before.count("\n") + 1, "column": len(before.rsplit("\n", 1)[-1]) + 1,
        }))
    results = []
    for name, source, expected in cases:
        observed = None
        message = None
        try:
            run_source(source)
        except SourceError as error:
            item = error.diagnostics[0]
            observed = {"code": item.code, "path": item.span.path, "severity": item.severity,
                        "line": item.span.start.line, "column": item.span.start.column}
            message = item.message
        results.append({"case": name, "source": source, "expected": expected, "observed": observed,
                        "message": message, "passed": expected == observed})
    return results


class SemanticTests(unittest.TestCase):
    def test_semantic_cases(self):
        results = run_cases()
        self.assertEqual(len({case["source"] for case in results}), len(results))
        for case in results:
            with self.subTest(case=case["case"]):
                self.assertEqual(case["expected"], case["observed"])

    def test_group_assignment_annotations(self):
        model = run_source("int main(void){int x; int y; return ((x))=y=3;}")
        x, y, ret = model.program.functions[0].body.items
        assignment = ret.expression
        for node in (assignment, assignment.value):
            info = model.expression(node)
            self.assertEqual((info.category, info.modifiable_lvalue), ("int", False))
        grouped = model.expression(assignment.target)
        self.assertEqual((grouped.category, grouped.modifiable_lvalue), ("int", True))
        self.assertIs(grouped.symbol, model.declaration(x))
        self.assertIs(model.expression(assignment.value.target).symbol, model.declaration(y))

    def test_void_annotation_and_callee_binding(self):
        model = run_source(VOID + "int main(void){(v()); return 0;}")
        v, main = model.program.functions
        group = main.body.items[0].expression
        for node in (group, group.expression):
            info = model.expression(node)
            self.assertEqual((info.category, info.modifiable_lvalue), ("void", False))
        ref = model.references[id(group.expression.callee)]
        self.assertIs(ref.symbol, model.declaration(v))

    def test_shadowing_identities_references_and_determinism(self):
        example = ROOT / "examples/shadowing.cm"
        source = example.read_text()
        model = run_source(source)
        prototype, definition, main = model.program.functions
        self.assertIs(model.declaration(prototype), model.declaration(definition))
        outer, inner, loop, ret = main.body.items
        inner_var = inner.items[0]
        loop_var = loop.body.items[0]
        symbols = [model.declaration(item) for item in (outer, inner_var, loop_var)]
        self.assertEqual(len({symbol.identity for symbol in symbols}), 3)
        self.assertIs(model.expression(inner.items[1].expression.target).symbol, symbols[1])
        self.assertIs(model.expression(ret.expression.left).symbol, symbols[0])
        outer_i = model.declaration(loop.initializer)
        i_refs = [ref for ref in model.references.values() if ref.name.spelling == "i"]
        self.assertEqual(len(i_refs), 4)
        self.assertTrue(all(ref.symbol is outer_i for ref in i_refs))
        self.assertEqual(dump_symbols(model), dump_symbols(run_source(source)))

    def test_nested_jump_targets(self):
        model = run_source("int main(void){while(1){for(;;){continue; break;} break;} return 0;}")
        outer = model.program.functions[0].body.items[0]
        inner, outer_break = outer.body.items
        for jump in inner.body.items:
            self.assertIs(model.jump_targets[id(jump)], inner)
        self.assertIs(model.jump_targets[id(outer_break)], outer)

    def test_related_declaration(self):
        with self.assertRaisesRegex(SourceError, "related declaration at semantic.cm:1:11"):
            run_source("int f(int x){int x; return 0;} " + MAIN)
        with self.assertRaisesRegex(SourceError, "related declaration at semantic.cm:1:5"):
            run_source("int f(int); void f(int x){} " + MAIN)

    def test_cli_semantic_actions_without_llvm_or_assembly(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            sentinel = folder / "llc-ran"
            backend = folder / "llc"
            backend.write_text('#!/bin/sh\n: > "$LLC_SENTINEL"\nexit 90\n')
            backend.chmod(0o755)
            env = dict(os.environ, PATH=f"{folder}{os.pathsep}{os.environ['PATH']}",
                       LLC_SENTINEL=str(sentinel))
            positive = folder / "good file.c"
            positive.write_text(MAIN)
            negative = folder / "bad.cm"
            negative.write_bytes(b"int main(void){\r\nreturn later();\r\n}\r\n")
            prior = negative.with_suffix(".s")
            prior.write_bytes(b"existing assembly")

            def invoke(*args):
                return subprocess.run([str(ROOT / "cminorcc"), *args], cwd=folder, env=env,
                                      text=True, capture_output=True, timeout=5)

            check = invoke("--check", positive.name)
            self.assertEqual((check.returncode, check.stdout, check.stderr), (0, "", ""))
            symbols = invoke("--dump-symbols", positive.name)
            self.assertEqual((symbols.returncode, symbols.stderr), (0, ""))
            self.assertIn("signature=int (void)", symbols.stdout)
            self.assertEqual(symbols.stdout, invoke("--dump-symbols", positive.name).stdout)
            for mode in ("--check", "--dump-symbols"):
                result = invoke(mode, negative.name)
                self.assertEqual((result.returncode, result.stdout), (1, ""))
                self.assertIn("bad.cm:2:8: error [NAME_ERROR]", result.stderr)
            missing = invoke("--check", "missing.cm")
            self.assertEqual((missing.returncode, missing.stdout), (1, ""))
            self.assertIn("[IO_ERROR]", missing.stderr)
            malformed = folder / "malformed.cm"
            malformed.write_text("int main(void){return +;}")
            invalid_syntax = invoke("--dump-symbols", malformed.name)
            self.assertEqual((invalid_syntax.returncode, invalid_syntax.stdout), (1, ""))
            self.assertIn("malformed.cm:1:24: error [SYNTAX_ERROR]", invalid_syntax.stderr)
            for options in (("--check", "--dump-symbols"), ("--check", "--backend=qbe"),
                            ("--check", "-o", "out.s")):
                result = invoke(*options, positive.name)
                self.assertEqual((result.returncode, result.stdout), (2, ""))
                self.assertIn("[COMMAND_ERROR]", result.stderr)
            self.assertFalse(sentinel.exists())
            self.assertEqual(list(folder.glob("*.s")), [prior])
            self.assertEqual(prior.read_bytes(), b"existing assembly")


if __name__ == "__main__":
    results = run_cases()
    json.dump({
        "distinct_inputs": len({case["source"] for case in results}),
        "positive": sum(case["expected"] is None for case in results),
        "negative": sum(case["expected"] is not None for case in results),
        "passed": sum(case["passed"] for case in results),
        "failed": sum(not case["passed"] for case in results),
        "cases": results,
    }, sys.stdout, indent=2)
    print()
    sys.exit(int(not all(case["passed"] for case in results)))
