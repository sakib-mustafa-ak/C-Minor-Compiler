"""Self-contained C17 acceptance suite (59 positive native + 59 negative = 118 cases)."""

import argparse
from itertools import product
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

C_ROOT = Path(__file__).resolve().parents[2]
SENTINEL = b"previous output\x00\xff\n"
MAIN = "int main(void){return 0;}"
VOID = "void v(void){} "
INT_FN = "int f(int n){return n;} "


def capacity_source():
    definitions = "".join(
        f"int f{i}(int a,int b,int c,int d,int e,int f){{return a;}}\n"
        for i in range(31)
    )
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


APPENDIX_B_POSITIVE = (
    ("B.1 precedence and comments", """int main(void) {
    // A directive-looking #include is just a comment.
    int a = 10; /* a non-nested block comment */
    int/**/b = 2;
    int total = a + b * 3;
    if (total != 16) return 1;
    return 0;
}
"""),
    ("B.2 prototype and recursion", """int fact(int n);
int main(void) {
    if (fact(5) != 120) return 1;
    return 0;
}
int fact(int n) {
    if (n <= 1) return 1;
    return n * fact(n - 1);
}
"""),
    ("B.3 loops and shadowing", """int main(void) {
    int sum = 0;
    int touched = 0;
    for (int i = 1; i <= 5; i = i + 1) {
        if (i == 3) continue;
        { int sum = 9; sum = sum + 1; }
        sum = sum + i;
    }
    if (0 && (touched = 1)) return 1;
    if (1 || (touched = 2)) { ; }
    if (sum != 12) return 1;
    if (touched != 0) return 1;
    return 0;
}
"""),
    ("B.4 void calls and arguments", """void noop(void) { return; }
int add(int a, int b) { return a + b; }
int main(void) {
    noop();
    if (add(19, 23) != 42) return 1;
    return 0;
}
"""),
)


def ir_cases():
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
    yield "shadowing and for storage", (C_ROOT / "examples/shadowing.cm").read_text(encoding="ascii"), 0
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
        source = (
            f"int main(void){{int i=0; int n=0; for({init};{condition};{update})"
            "{n=n+1;if(n==2)break;}return n;}"
        )
        yield f"for({init};{condition};{update})", source, 2


def positive_cases():
    yield from APPENDIX_B_POSITIVE
    for name, source, expected in ir_cases():
        if expected != 0:
            header = "int main(void)"
            assert source.count(header) == 1
            source = source.replace(header, "int native_check(void)", 1)
            source += f"\nint main(void){{return native_check() != {expected};}}"
        yield name, source
    for file in ("arithmetic", "showcase", "frontend"):
        yield file, (C_ROOT / "examples" / f"{file}.cm").read_text(encoding="ascii")
    yield "grouped assignment and restored variable", """
int main(void) {
    int x = 1;
    { int x = 2; ((x)) = 7; if (x != 7) return 1; }
    return x != 1;
}
"""
    yield "ABI symbol collision avoidance", """
void _start(void) {}
int exit(int x) {return x;}
int puts(int x) {return exit(x);}
int main(void){_start();return puts(12)!=12;}
"""
    yield "signed quotients and remainders", """
int main(void) {
    if (-7 / 3 != -2 || -7 % 3 != -1) return 1;
    if (7 / -3 != -2 || 7 % -3 != 1) return 2;
    if (-7 / -3 != 2 || -7 % -3 != -1) return 3;
    return 0;
}
"""
    for arity in range(7):
        params = ", ".join(f"int a{i}" for i in range(arity)) or "void"
        args = ", ".join(str(i + 1) for i in range(arity))
        expression = " + ".join(f"a{i} * {i + 1}" for i in range(arity)) or "0"
        expected = sum(i * i for i in range(1, arity + 1))
        yield f"native ABI arity {arity}", (
            f"int weight({params}) {{ return {expression}; }}\n"
            f"int main(void) {{ return weight({args}) != {expected}; }}\n"
        )
    yield "CRLF, maximum literal and derived INT_MIN", (
        "int main(void) {\r\n"
        "  int max = 2147483647;\r\n"
        "  int min = -max - 1;\r\n"
        "  return min + max != -1;\r\n"
        "}\r\n"
    )
    main = "int main(void){return 0;}\n"
    for length in (32768, 1048576):
        yield f"source size {length} bytes", main + "//" + " " * (length - len(main) - 3) + "\n"
    yield "4000 or more tokens alone", "int main(void){" + ";\n" * 4000 + "return 0;}"
    yield "16 nested blocks alone", "int main(void){" + "{" * 15 + ";" + "}" * 15 + "return 0;}"
    for depth in (16, 126):
        yield f"{depth} nested parenthesized expressions alone", (
            "int main(void){return " + "(" * depth + "0" + ")" * depth + ";}"
        )
    yield "32 definitions alone", "".join(f"void leaf{i}(void){{}}\n" for i in range(31)) + main
    yield "64 locals alone", (
        "int main(void){\n" + "".join(f"int local{i}=0;\n" for i in range(64)) + "return local63;}"
    )
    yield "2048-character line alone", "//" + " " * 2046 + "\n" + main


def semantic_negative_cases():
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


def appendix_b5():
    declaration = "int main(void) { "
    final = " return 0; }"
    return (
        ("B.5 include", "~#include <stdio.h>\n" + declaration + final, "UNSUPPORTED_PREPROCESSING_DIRECTIVE"),
        ("B.5 digraph directive", "~%:define X 5\n" + declaration + final, "UNSUPPORTED_PREPROCESSING_DIRECTIVE"),
        ("B.5 unterminated comment", declaration + "int x ~/* unterminated", "LEXICAL_ERROR"),
        ("B.5 hexadecimal literal", declaration + "int x = ~0x10;" + final, "UNSUPPORTED_FEATURE"),
        ("B.5 literal range", declaration + "int x = ~2147483648;" + final, "UNSUPPORTED_FEATURE"),
        ("B.5 leading zero", declaration + "int x = ~012;" + final, "UNSUPPORTED_FEATURE"),
        ("B.5 array", declaration + "int x~[2];" + final, "UNSUPPORTED_FEATURE"),
        ("B.5 float", declaration + "~float x;" + final, "UNSUPPORTED_FEATURE"),
        ("B.5 pointer", declaration + "int ~*p;" + final, "UNSUPPORTED_FEATURE"),
        ("B.5 increment", declaration + "int x = 2; x~++;" + final, "UNSUPPORTED_FEATURE"),
        ("B.5 duplicate initialized local", declaration + "int x = 5; int ~x = 6;" + final, "NAME_ERROR"),
    )


def negative_cases():
    return (*semantic_negative_cases(), *appendix_b5())


def run_native(compiler_bin):
    cases = list(positive_cases())
    assert len({source for _, source in cases}) == len(cases)
    report = []
    with tempfile.TemporaryDirectory(prefix="cminor-c-native-") as directory:
        work = Path(directory)
        for index, (name, source) in enumerate(cases):
            folder = work / str(index)
            folder.mkdir()
            (folder / "case.cm").write_bytes(source.encode("ascii"))
            stages = (
                [str(compiler_bin), "case.cm", "-o", "case.s"],
                ["gcc", "-c", "case.s", "-o", "case.o"],
                ["gcc", "-no-pie", "case.o", "-o", "case"],
                ["./case"],
            )
            runs = []
            for command in stages:
                try:
                    result = subprocess.run(command, cwd=folder, text=True, capture_output=True, timeout=5)
                except subprocess.TimeoutExpired:
                    runs.append({"command": command, "exit": None, "error": "timeout after 5 seconds"})
                    break
                runs.append({"command": command, "exit": result.returncode, "stderr": result.stderr})
                if result.returncode:
                    break
            report.append({
                "case": name,
                "bytes": len(source),
                "expected_exit": 0,
                "runs": runs,
                "passed": len(runs) == len(stages) and all(r["exit"] == 0 for r in runs),
            })
    return report


def run_negative(compiler_bin):
    fixtures = negative_cases()
    positive = {source for _, source in positive_cases()}
    seen = set()
    results = []
    with tempfile.TemporaryDirectory(prefix="cminor-c-accept-neg-") as directory:
        work = Path(directory)
        for name, marked, category in fixtures:
            before = marked.split("~", 1)[0]
            line = before.count("\n") + 1
            column = len(before.rsplit("\n", 1)[-1]) + 1
            source = marked.replace("~", "", 1)
            assert source not in positive and source not in seen
            seen.add(source)
            (work / "case.cm").write_bytes(source.encode("ascii"))
            output = work / "case.s"
            output.write_bytes(SENTINEL)
            command = [str(compiler_bin), "case.cm"]
            try:
                run = subprocess.run(command, cwd=work, capture_output=True, text=True, timeout=5)
                status, stdout, stderr = run.returncode, run.stdout, run.stderr
                timed_out = False
            except subprocess.TimeoutExpired:
                status, stdout, stderr = None, "", "timeout after 5 seconds"
                timed_out = True
            expected = f"case.cm:{line}:{column}: error [{category}]"
            preserved = output.is_file() and output.read_bytes() == SENTINEL
            clean = {p.name for p in work.iterdir()} == {"case.cm", "case.s"}
            results.append({
                "name": name,
                "source": source,
                "expected": expected,
                "status": status,
                "diagnostic": stderr,
                "preserved": preserved,
                "clean": clean,
                "timeout": timed_out,
                "passed": (
                    not timed_out
                    and status == 1
                    and stderr.startswith(expected)
                    and not stdout
                    and preserved
                    and clean
                ),
            })
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=Path(os.environ.get("CMINORCC_BIN", C_ROOT / "build/cminorcc")))
    parser.add_argument("--json-out", type=Path)
    args = parser.parse_args()
    compiler_bin = args.bin.resolve()
    if not compiler_bin.is_file():
        raise SystemExit(f"compiler binary not found: {compiler_bin}")

    positive = run_native(compiler_bin)
    negative = run_negative(compiler_bin)
    total = len(positive) + len(negative)
    passed = sum(case["passed"] for case in (*positive, *negative))
    payload = {
        "compiler": str(compiler_bin),
        "total": total,
        "positive": len(positive),
        "negative": len(negative),
        "passed": passed,
        "failed": total - passed,
        "native": positive,
        "rejections": negative,
    }
    text = json.dumps(payload, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(text, encoding="utf-8")
    else:
        sys.stdout.write(text)

    pos_ok = sum(c["passed"] for c in positive)
    neg_ok = sum(c["passed"] for c in negative)
    print(f"Acceptance: {passed}/{total} passed (positive {pos_ok}/{len(positive)}, negative {neg_ok}/{len(negative)})", file=sys.stderr)
    if passed != total:
        for c in positive:
            if not c["passed"]:
                print(f"  FAIL positive: {c['case']} -> {c['runs']}", file=sys.stderr)
        for c in negative:
            if not c["passed"]:
                print(f"  FAIL negative: {c['name']} expected={c['expected']!r} got={c['diagnostic']!r} status={c['status']}", file=sys.stderr)
    return int(passed != total)


if __name__ == "__main__":
    sys.exit(main())
