"""Checks for the standalone M2 stages. No native execution occurs here."""

import itertools
import unittest

from compiler import ast_nodes as ast
from compiler.diagnostics import SourceError
from compiler.lexer import RESERVED, lex
from compiler.parser import parse
from compiler.tokens import dump_tokens


def parse_text(source):
    return parse(lex(source, "example.cm"))


def capacity_source():
    definitions = "".join(f"int f{i}(int a,int b,int c,int d,int e,int f){{return a;}}\n"
                          for i in range(31))
    locals_ = "".join(f"int x{i}=0;" for i in range(64))
    expression = "(" * 16 + "0" + ")" * 16
    nested = "{" * 15 + expression + ";" + "}" * 15
    source = definitions + f"int main(void){{{locals_}\n{nested}\n" + ("0;" * 1000 + "\n") * 2
    source += "\nreturn 0;}\n"
    source += "//" + " " * 2046 + "\n"
    while 32768 - len(source) > 2049:
        source += "//" + " " * 2046 + "\n"
    source += "//" + " " * (32768 - len(source) - 2)
    return source


class FrontendTests(unittest.TestCase):
    def diagnostic(self, callback, code, line, column):
        with self.assertRaises(SourceError) as error:
            callback()
        diagnostic = error.exception.diagnostics[0]
        self.assertEqual((diagnostic.code, diagnostic.severity), (code, "error"))
        self.assertEqual(diagnostic.span.path, "example.cm")
        self.assertEqual((diagnostic.span.start.line, diagnostic.span.start.column), (line, column))
        return diagnostic

    def test_line_endings_comment_boundaries_and_spans(self):
        source = "a/**/b // #include\r\n\t/* %:define\n*/_c1\v\f0 /* \\ \n */"
        a, b, c, zero, eof = lex(source, "example.cm")
        self.assertEqual([token.text for token in (a, b, c, zero, eof)], ["a", "b", "_c1", "0", ""])
        self.assertEqual(
            [(t.span.start.line, t.span.start.column, t.span.end.column) for t in (a, b, c, zero, eof)],
            [(1, 1, 2), (1, 6, 7), (3, 3, 6), (3, 8, 9), (4, 4, 4)],
        )
        self.assertEqual(c.span.start.offset, source.index("_c1"))
        self.assertEqual(lex("// eof")[-1].kind, "EOF")
        self.assertEqual([t.text for t in lex("/* /* */a")], ["a", ""])

    def test_literals(self):
        for spelling in ("00", "012", "0x10", "0b10", "4u", "1.0", ".5", "2e-3",
                         "0x1p+2", "1'000", "2147483648", "9" * 4096):
            with self.subTest(spelling=spelling[:20]):
                diagnostic = self.diagnostic(lambda: lex(" " + spelling, "example.cm"),
                                             "UNSUPPORTED_FEATURE", 1, 2)
                self.assertEqual(diagnostic.span.end.offset, len(spelling) + 1)
        self.assertEqual([t.kind for t in lex("0 2147483647 -3 42")],
                         ["integer", "integer", "-", "integer", "integer", "EOF"])

    def test_reserved_keywords(self):
        for keyword in sorted(RESERVED):
            with self.subTest(keyword=keyword):
                self.diagnostic(lambda: lex(keyword, "example.cm"), "UNSUPPORTED_FEATURE", 1, 1)
        self.assertEqual([t.kind for t in lex("true_ cm_print_int _x09")],
                         ["identifier", "identifier", "identifier", "EOF"])

    def test_punctuators(self):
        accepted = "( ) { } ; , + - * / % < <= > >= == != ! && || ="
        self.assertEqual([t.kind for t in lex(accepted)], accepted.split() + ["EOF"])
        for spelling in ("++", "--", "+=", "<<=", ">>=", ">>", "->", "...", "?", "&=", "[", "]"):
            with self.subTest(spelling=spelling):
                diagnostic = self.diagnostic(lambda: lex(spelling, "example.cm"),
                                             "UNSUPPORTED_FEATURE", 1, 1)
                self.assertEqual(diagnostic.span.end.offset, len(spelling))

    def test_directives_and_splices(self):
        for spelling in ("#include", "%:define", "#if", "#ifdef", "#pragma", "#embed"):
            with self.subTest(spelling=spelling):
                self.diagnostic(lambda: lex("token /* line\r\n*/ " + spelling, "example.cm"),
                                "UNSUPPORTED_PREPROCESSING_DIRECTIVE", 2, 4)
        for spelling in ("#", "%:"):
            self.diagnostic(lambda: lex("x " + spelling, "example.cm"), "LEXICAL_ERROR", 1, 3)
        for newline in ("\n", "\r\n"):
            self.diagnostic(lambda: lex("x\\" + newline + "y", "example.cm"),
                            "UNSUPPORTED_LINE_SPLICING", 1, 2)
            self.assertEqual(lex("// \\" + newline + "y")[0].text, "y")

    def test_other_lexical_failures(self):
        cases = (
            ("/* missing", "LEXICAL_ERROR", 1),
            ("@", "LEXICAL_ERROR", 1),
            ("\r", "LEXICAL_ERROR", 1),
            ("xé", "LEXICAL_ERROR", 2),
            ("/*é*/", "LEXICAL_ERROR", 3),
            ('"missing', "LEXICAL_ERROR", 1),
            ('"hello"', "UNSUPPORTED_FEATURE", 1),
            ("u8'x'", "UNSUPPORTED_FEATURE", 1),
            ("'a'", "UNSUPPORTED_FEATURE", 1),
        )
        for source, code, column in cases:
            with self.subTest(source=source):
                self.diagnostic(lambda: lex(source, "example.cm"), code, 1, column)

    def test_functions_parameters_blocks_and_calls(self):
        source = """
        void f(int, int named);
        void f(int a, int b) { { int x; int y = 1; } return; }
        void noop(void) {}
        int main(void) { ; noop(); f(0, 1); return 0; }
        """
        prototype, definition, noop, main = parse_text(source).functions
        self.assertIsNone(prototype.body)
        self.assertIsNone(prototype.parameters[0].name)
        self.assertEqual(prototype.parameters[1].name.spelling, "named")
        self.assertEqual([p.name.spelling for p in definition.parameters], ["a", "b"])
        block, ret = definition.body.items
        self.assertIsNone(block.items[0].initializer)
        self.assertEqual(block.items[1].initializer.value, 1)
        self.assertIsNone(ret.expression)
        self.assertEqual(noop.body.items, ())
        empty, zero, two, ret = main.body.items
        self.assertIsNone(empty.expression)
        self.assertEqual(zero.expression.arguments, ())
        self.assertEqual([v.value for v in two.expression.arguments], [0, 1])
        self.assertEqual(ret.expression.value, 0)
        self.assertEqual(parse_text("").functions, ())

    def test_precedence_and_assignment(self):
        program = parse_text("int main(void){return (a) = b = 1 || 2 && 3 == 4 < 5 + 6 * !-+7;}")
        outer = program.functions[0].body.items[0].expression
        self.assertIsInstance(outer.target, ast.Group)
        self.assertEqual(outer.value.target.spelling, "b")
        node = outer.value.value
        for op in ("||", "&&", "==", "<", "+", "*"):
            self.assertEqual(node.operator, op)
            node = node.right
        for op in ("!", "-", "+"):
            self.assertEqual(node.operator, op)
            node = node.operand
        self.assertEqual(node.value, 7)

    def test_left_associativity(self):
        for op in ("+", "-", "*", "/", "%", "<", "<=", ">", ">=", "==", "!=", "&&", "||"):
            with self.subTest(op=op):
                program = parse_text(f"int main(void){{return a {op} b {op} c;}}")
                node = program.functions[0].body.items[0].expression
                self.assertEqual((node.operator, node.left.operator, node.right.spelling), (op, op, "c"))

    def test_dangling_else_and_loop_jumps(self):
        program = parse_text("int main(void){while(1) if(a) if(b) break; else continue; return 0;}")
        loop = program.functions[0].body.items[0]
        self.assertIsInstance(loop, ast.While)
        self.assertIsNone(loop.body.else_branch)
        inner = loop.body.then_branch
        self.assertEqual((inner.then_branch.kind, inner.else_branch.kind), ("break", "continue"))

    def test_for_alternatives(self):
        for init, cond, update in itertools.product(("", "i=0", "int i=0"), ("", "i<3"), ("", "i=i+1")):
            with self.subTest(init=init, cond=cond, update=update):
                program = parse_text(f"int main(void){{for({init};{cond};{update}) ; return 0;}}")
                loop = program.functions[0].body.items[0]
                self.assertEqual(tuple(item is not None for item in (loop.initializer, loop.condition, loop.update)),
                                 (bool(init), bool(cond), bool(update)))
                self.assertEqual(isinstance(loop.initializer, ast.Local), init.startswith("int"))
                self.assertIsInstance(loop.body, ast.ExpressionStatement)

    def test_syntax_errors(self):
        cases = (
            ("int f(){}", "SYNTAX_ERROR", 7),
            ("int f(int){}", "SYNTAX_ERROR", 7),
            ("int f(void){ if(1) int x; }", "SYNTAX_ERROR", 20),
            ("int f(void){return f(1,);}", "SYNTAX_ERROR", 24),
            ("int f(void){return", "SYNTAX_ERROR", 19),
            ("int x;", "UNSUPPORTED_FEATURE", 5),
            ("int *f(void);", "UNSUPPORTED_FEATURE", 5),
            ("int f(void){int x[2];}", "UNSUPPORTED_FEATURE", 18),
            ("int f(void){return (int)1;}", "UNSUPPORTED_FEATURE", 21),
            ("int f(void){(f)();}", "SYNTAX_ERROR", 16),
            ("int f(void){(1,2);}", "SYNTAX_ERROR", 15),
        )
        for source, code, column in cases:
            with self.subTest(source=source):
                self.diagnostic(lambda: parse_text(source), code, 1, column)

    def test_recovery_is_bounded_and_never_returns_ast(self):
        with self.assertRaises(SourceError) as failure:
            parse_text("\n".join(f"int f{i}(void) {{ return +; }}" for i in range(20)))
        self.assertEqual(len(failure.exception.diagnostics), 8)
        self.assertEqual([d.span.start.line for d in failure.exception.diagnostics], list(range(1, 9)))

    def test_dumps_and_ast_spans(self):
        source = "int main(void){\r\nreturn (1+2)*3;\r\n}"
        program = parse_text(source)
        product = program.functions[0].body.items[0].expression
        group = product.left
        self.assertEqual(source[group.span.start.offset:group.span.end.offset], "(1+2)")
        self.assertEqual((group.span.start.line, group.span.start.column), (2, 8))
        self.assertEqual(program.span.end.offset, len(source))
        self.assertEqual(ast.dump_ast(program), ast.dump_ast(parse_text(source)))
        self.assertIn("left Group @example.cm:2:8-2:13", ast.dump_ast(program))
        self.assertEqual(dump_tokens(lex(source)), dump_tokens(lex(source)))

    def test_frontend_capacity_minima(self):
        source = capacity_source()
        tokens = lex(source)
        program = parse(tokens)
        self.assertEqual(len(source), 32768)
        self.assertEqual(max(map(len, source.splitlines())), 2048)
        self.assertGreaterEqual(len(tokens) - 1, 4000)
        self.assertEqual(len(program.functions), 32)
        self.assertEqual(len(program.functions[0].parameters), 6)
        self.assertEqual(sum(isinstance(n, ast.Local) for n in program.functions[-1].body.items), 64)
        node = program.functions[-1].body
        for level in range(16):
            self.assertIsInstance(node, ast.Block)
            node = node.items[-1] if level else node.items[64]
        node = node.expression
        for _ in range(16):
            self.assertIsInstance(node, ast.Group)
            node = node.expression
        self.assertEqual(node.value, 0)
        self.assertTrue(ast.dump_ast(program))

    def test_controlled_depth_and_iterative_dump(self):
        source = "int main(void){return " + "(" * 300 + "1" + ")" * 300 + ";}"
        self.diagnostic(lambda: parse_text(source), "LIMIT_ERROR", 1, 150)
        chain = "int main(void){return " + "+".join(["0"] * 2200) + ";}"
        self.assertIn("[depth", ast.dump_ast(parse_text(chain)))


if __name__ == "__main__":
    unittest.main()
