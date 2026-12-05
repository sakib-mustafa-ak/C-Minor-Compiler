"""Native acceptance cases with fixed source-level expected results."""

from pathlib import Path
import json
import subprocess
import sys
import tempfile
import unittest

from tests.test_ir import cases as ir_cases

ROOT = Path(__file__).resolve().parents[1]
APPENDIX_B = (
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


def native_cases():
    yield from APPENDIX_B
    for name, source, expected in ir_cases():
        if expected != 0:
            # Compare full int results in the tested program, before the OS narrows the exit status.
            header = "int main(void)"
            assert source.count(header) == 1
            source = source.replace(header, "int native_check(void)", 1)
            source += f"\nint main(void){{return native_check() != {expected};}}"
        yield name, source
    for file in ("arithmetic", "showcase", "frontend"):
        yield file, (ROOT / "examples" / f"{file}.cm").read_text()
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


def run_native():
    cases = list(native_cases())
    assert len({source for _, source in cases}) == len(cases)
    report = []
    with tempfile.TemporaryDirectory(prefix="cminor-native-") as directory:
        work = Path(directory)
        for index, (name, source) in enumerate(cases):
            folder = work / str(index)
            folder.mkdir()
            (folder / "case.cm").write_bytes(source.encode("ascii"))
            stages = (
                [str(ROOT / "cminorcc"), "case.cm", "-o", "case.s"],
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
            report.append({"case": name, "bytes": len(source), "expected_exit": 0, "runs": runs,
                           "passed": len(runs) == len(stages) and all(run["exit"] == 0 for run in runs)})
    return report


class NativeTests(unittest.TestCase):
    def test_native_cases(self):
        for case in run_native():
            with self.subTest(case=case["case"]):
                self.assertTrue(case["passed"], case["runs"])


if __name__ == "__main__":
    results = run_native()
    print(json.dumps({"distinct_inputs": len(results), "cases": results}, indent=2))
    sys.exit(int(not all(case["passed"] for case in results)))
