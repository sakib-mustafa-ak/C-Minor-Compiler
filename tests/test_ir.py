"""Independent IR checks and malformed-IR validator regressions."""

from dataclasses import replace
from itertools import product
from pathlib import Path
import os
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from compiler import driver, ir
from compiler.ir_generator import generate_ir
from compiler.ir_validator import IRValidationError, validate_ir
from tests.ir_evaluator import evaluate
from tests.test_frontend import capacity_source
from tests.test_semantics import run_source

ROOT = Path(__file__).resolve().parents[1]


def lower(source):
    module = generate_ir(run_source(source))
    validate_ir(module)
    return module


def cases():
    yield "arithmetic", "int main(void){return +2+3*4-(7/3)+(-7%3);}", 11
    yield "signed comparison", "int main(void){return (-1<0)+(-2<=-2)+(1>2)+(1>=1)+(1!=2)+(1==2)+!0;}", 5
    yield "operand capture", "int main(void){int x=1; int y=x+(x=4); if(y!=5)return 1; return 0;}", 0
    yield "argument capture", """
int combine(int a,int b){return a*10+b;}
int main(void){int x=1; int y=combine(x,x=3); if(y!=13)return 1; return 0;}
""", 0
    yield "both operands and chained assignments", """
int main(void){int x=0; int y=0; int sum=(x=y=2)+(y=(x=4)+1); return sum*10+x+y;}
""", 79
    yield "nested calls", """
int add(int a,int b){return a+b;}
int main(void){int x=1; return add(add(x,x=2),add(x,x=3));}
""", 8
    yield "skipped assignments", """
int main(void){int x=0; 0&&(x=2); 1||(x=3); return x;}
""", 0
    yield "skipped calls", """
int forever(void){while(1);return 0;}
int main(void){return (0&&forever())+(8||forever());}
""", 1
    yield "taken calls", """
int nz(void){return -6;}
int main(void){return (3&&nz())+(0||nz());}
""", 2
    yield "nested logic as value and argument", """
int use(int a,int b){return a*10+b;}
int main(void){int x=0; int y=7&&(x=6)||0; return use(x+(0||y),2&&(x||0));}
""", 71
    yield "captured value across logical join", """
int main(void){int x=3; return x+(0||(x=7));}
""", 4
    yield "shadowing and for storage", (ROOT / "examples/shadowing.cm").read_text(), 0
    yield "nested loop jumps", """
int main(void){
    int score=0; int i=0;
    while(i<4){
        i=i+1;
        if(i==2)continue;
        for(int j=0;j<5;j=j+1){
            if(j==1)continue;
            if(j==3)break;
            score=score+1;
        }
        if(i==3)break;
    }
    return score;
}
""", 4
    yield "nested if, else and early returns", """
int f(int x){if(x){if(x==1)return 7; else return 8;} else return 9; return 99;}
int main(void){return f(1)+f(2)+f(0);}
""", 24
    yield "direct recursion", "int f(int x){if(x)return x*f(x-1);return 1;} int main(void){return f(5);}", 120
    yield "mutual recursion", """
int odd(int);
int even(int x){if(x)return odd(x-1);return 1;}
int odd(int x){if(x)return even(x-1);return 0;}
int main(void){return odd(7)*10+even(6);}
""", 11
    yield "six arguments", """
int f(int a,int b,int c,int d,int e,int f){return a+b+c+d+e+f;}
int main(void){return f(1,2,3,4,5,6);}
""", 21
    yield "void calls and fallthrough", """
void a(void){}
void b(void){return;}
int main(void){a(); (b());return 6;}
""", 6
    yield "boundary", capacity_source(), 0
    yield "long left chain", "int main(void){return " + "+".join(["0"] * 2200) + ";}", 0
    for init, condition, update in product(("", "i=0", "int i=0"), ("", "i<2"), ("", "i=i+1")):
        source = (f"int main(void){{int i=0; int n=0; for({init};{condition};{update})"
                  "{n=n+1;if(n==2)break;}return n;}")
        yield f"for({init};{condition};{update})", source, 2


def replacements():
    c = ir.Constant
    t = ir.Temp
    ret = ir.Return
    base = ir.Block("entry", (), ret(c(0)))

    def module(*blocks, slots=(), other=()):
        return ir.Module((ir.Function(1, "main", "int", (), slots, "entry", blocks), *other))

    yield "duplicate block", module(base, base)
    yield "unknown branch target", module(replace(base, terminator=ir.Jump("missing")))
    yield "missing or invalid terminator", module(replace(base, terminator=None))
    yield "misplaced terminator", module(replace(base, instructions=(ret(c(0)),)))
    yield "undefined temporary", module(replace(base, terminator=ret(t(1))))
    yield "temporary t1 is not available", module(replace(base, instructions=(
        ir.Unary(t(2), "+", t(1)), ir.Unary(t(1), "+", c(0)))))
    yield "duplicate temporary definition", module(replace(base, instructions=(
        ir.Unary(t(1), "+", c(1)), ir.Unary(t(1), "+", c(2)))))
    yield "unknown slot", module(replace(base, instructions=(ir.Write(7, c(1)),)))
    yield "unknown callee", module(replace(base, instructions=(ir.Call(t(1), 99, ()),)))
    yield "call arity", module(replace(base, instructions=(ir.Call(t(1), 1, (c(0),)),)))
    yield "call result", module(replace(base, instructions=(ir.Call(None, 1, ()),)))
    yield "return category", module(replace(base, terminator=ret(None)))
    yield "invalid integer operand", module(replace(base, terminator=ret("t1")))
    yield "constant outside", module(replace(base, terminator=ret(c(2**31))))
    yield "invalid binary operator", module(replace(base, instructions=(ir.Binary(t(1), "&&", c(1), c(0)),)))
    yield "invalid unary operator", module(replace(base, instructions=(ir.Unary(t(1), "bad", c(1)),)))
    yield "unreachable blocks", module(base, ir.Block("dead", (), ret(c(0))))
    yield "branch to function entry", module(replace(base, terminator=ir.Jump("entry")))
    yield "duplicate function", module(base, other=(ir.Function(1, "f", "int", (), (), "entry", (base,)),))
    yield "disagrees with parameter storage", module(base, slots=(ir.Slot(2, "p", "parameter"),))
    yield "reused declaration identity", module(base, slots=(ir.Slot(1, "x", "local"),))
    entry = replace(base, terminator=ir.Branch(c(1), "left", "join"))
    left = ir.Block("left", (ir.Unary(t(1), "+", c(1)),), ir.Jump("join"))
    yield "temporary t1 is not available", module(entry, left, ir.Block("join", (), ret(t(1))))
    left = replace(left, instructions=(ir.Write(-1, c(1)),))
    yield "may be read before a write", module(entry, left, ir.Block("join", (ir.Read(t(1), -1),), ret(t(1))),
                                                slots=(ir.Slot(-1, "logical result", "merge"),))


class IRTests(unittest.TestCase):
    def test_behavior_cases(self):
        fixtures = list(cases())
        self.assertEqual(len({source for _, source, _ in fixtures}), len(fixtures))
        for name, source, expected in fixtures:
            with self.subTest(name=name):
                self.assertEqual(evaluate(lower(source)), expected)

    def test_operand_capture_and_call_structure(self):
        fn = lower("int main(void){int x=1;return x+(x=4);}").functions[0]
        slot = fn.slots[0].identity
        code = fn.blocks[0].instructions
        self.assertEqual(code, (ir.Write(slot, ir.Constant(1)), ir.Read(ir.Temp(1), slot),
                                ir.Write(slot, ir.Constant(4)),
                                ir.Binary(ir.Temp(2), "+", ir.Temp(1), ir.Constant(4))))
        module = lower("int f(int a,int b){return a+b;} int main(void){int x=1;return f(x,x=3);}")
        callee, main = module.functions
        code = main.blocks[0].instructions
        self.assertEqual(code[-1], ir.Call(ir.Temp(2), callee.identity, (ir.Temp(1), ir.Constant(3))))
        self.assertIsInstance(code[-3], ir.Read)
        self.assertEqual(code[-2], ir.Write(main.slots[0].identity, ir.Constant(3)))

    def test_short_circuit_and_void_structure(self):
        callee, noop, main = lower(
            "int f(void){return 2;} void v(void){} int main(void){v();return 0&&f();}"
        ).functions
        self.assertEqual(noop.blocks[0].terminator, ir.Return(None))
        entry, rhs, skip, join = main.blocks
        self.assertEqual(entry.instructions, (ir.Call(None, noop.identity, ()),))
        self.assertEqual(entry.terminator, ir.Branch(ir.Constant(0), rhs.label, skip.label))
        self.assertEqual(rhs.instructions[0], ir.Call(ir.Temp(1), callee.identity, ()))
        self.assertEqual(rhs.instructions[1], ir.Unary(ir.Temp(2), "truth", ir.Temp(1)))
        self.assertEqual(skip.instructions, (ir.Write(-1, ir.Constant(0)),))
        self.assertEqual(rhs.terminator, ir.Jump(join.label))
        self.assertEqual(skip.terminator, ir.Jump(join.label))
        self.assertEqual(join.instructions, (ir.Read(ir.Temp(3), -1),))

    def test_loop_targets(self):
        fn = lower("int main(void){while(1){if(1)continue;for(;;){if(0)continue;break;}break;}return 0;}").functions[0]
        blocks = {block.label.rsplit(".", 1)[0]: block for block in fn.blocks if not block.label.startswith("if.")}
        targets = [block.terminator.target for block in fn.blocks
                   if block.label.startswith(("if.then", "if.end"))]
        self.assertEqual(targets, [blocks[name].label for name in
                                  ("while.cond", "for.cond", "for.update", "for.end")])
        self.assertEqual(blocks["for.update"].terminator, ir.Jump(blocks["for.cond"].label))
        self.assertEqual(blocks["for.cond"].terminator, ir.Jump(blocks["for.body"].label))
        self.assertEqual(blocks["for.end"].terminator, ir.Jump(blocks["while.end"].label))

    def test_storage_matches_semantics(self):
        model = run_source((ROOT / "examples/shadowing.cm").read_text())
        module = generate_ir(model)
        validate_ir(module)
        fn, main = module.functions
        definitions = [node for node in model.program.functions if node.body is not None]
        self.assertEqual(fn.parameters, tuple(model.declaration(p).identity for p in definitions[0].parameters))
        n_ids = {slot.identity for slot in main.slots if slot.name == "n"}
        self.assertEqual(n_ids, {symbol.identity for symbol in model.symbols
                                if symbol.kind == "local" and symbol.name == "n"})
        last = main.blocks[-1]
        outer = model.declaration(definitions[1].body.items[0]).identity
        self.assertEqual(last.instructions[0].slot, outer)

    def test_validator_rejections(self):
        fixtures = list(replacements())
        self.assertEqual(len({module for _, module in fixtures}), len(fixtures))
        for message, module in fixtures:
            with self.subTest(message=message):
                with self.assertRaisesRegex(IRValidationError, message):
                    validate_ir(module)

    def test_cli_dump_invalid_inputs_and_no_backend(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            valid = folder / "sample with spaces.cm"
            valid.write_text("int main(void){return 5;}")
            invalid = folder / "invalid.cm"
            invalid.write_text("int main(void){return missing;}")
            syntax = folder / "syntax.cm"
            syntax.write_text("int main(void){return +;}")
            backend = folder / "llc"
            backend.write_text('#!/bin/sh\ntouch llvm-invoked\nexit 92\n')
            backend.chmod(0o755)
            env = dict(os.environ, PATH=f"{folder}{os.pathsep}{os.environ['PATH']}")

            def dump(path):
                return subprocess.run([str(ROOT / "cminorcc"), "--dump-ir", path.name],
                                      cwd=folder, env=env, capture_output=True, text=True, timeout=5)

            first, second = dump(valid), dump(valid)
            self.assertEqual((first.returncode, first.stderr), (0, ""))
            self.assertEqual(first.stdout, second.stdout)
            self.assertIn("return 5", first.stdout)
            for path, code in ((invalid, "NAME_ERROR"), (syntax, "SYNTAX_ERROR")):
                result = dump(path)
                self.assertEqual((result.returncode, result.stdout), (1, ""))
                self.assertIn(f"{path.name}:1:", result.stderr)
                self.assertIn(f"[{code}]", result.stderr)
            self.assertFalse((folder / "llvm-invoked").exists())
            self.assertEqual(list(folder.glob("*.s")), [])
            with patch.object(driver, "validate_ir", side_effect=IRValidationError("defect")):
                with patch("sys.stderr") as stderr:
                    self.assertEqual(driver.main(["--dump-ir", str(valid)]), 1)
                    stderr.write.assert_any_call("cminorcc: error [INTERNAL_ERROR]: defect")


if __name__ == "__main__":
    unittest.main()
