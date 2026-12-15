"""Deterministic malformed-source robustness suite (163 corpus + C memory-safety regressions)."""

import argparse
import base64
import json
import os
from pathlib import Path
import random
import re
import subprocess
import sys
import tempfile
import time

C_ROOT = Path(__file__).resolve().parents[2]
SEED = 20261207
TIMEOUT = 5
DIAGNOSTIC = re.compile(r"^case\.cm:[1-9]\d*:[1-9]\d*: error \[([A-Z_]+)\]", re.M)
SENTINEL = b"C8 previous assembly\x00\xff\n"


def corpus():
    cases = []

    def add(strategy, category, snippets):
        for snippet in snippets:
            data = snippet.encode("utf-8") if isinstance(snippet, str) else snippet
            cases.append((strategy, category, data))

    def main(body):
        return f"int main(void){{{body}}}"

    multiline = "int f(int a,int b){return a+b;}\nint main(void){int x=f(1,2);return x-3;}"
    add("truncated definition", "SYNTAX_ERROR", (multiline[:i] for i in (2, 6, 11, 17, 23, 28, 47, 55, 61, 68)))
    add("missing delimiter", "SYNTAX_ERROR", (
        "int main(void{return 0;}", "int main(void) return 0;}",
        main("int x=0 return x;"), main("return (1+2;"), main("return (1+) * 2;"),
        main("return f(1 2);"), main("return f(1,2;"), main("{int x=0;return x;"),
        "int f(int a int b); " + main("return 0;"), main("int x=0; x=1 return x;"),
    ))
    add("invalid expression", "SYNTAX_ERROR", (main("return " + part + ";") for part in (
        "=1", "1+", "+;", "1 / )", "f(,1)", "f(1,)", "( )", "1 2", "1 == == 2", "1 || ;",
    )))
    add("broken control flow", "SYNTAX_ERROR", (main(part + " return 0;") for part in (
        "if () ;", "if (1) else ;", "if (1) int v;", "else ;",
        "while () ;", "while (1) int v;", "for(i=0 i<1;i=i+1);",
        "for( ; ; i=i+1 ;);", "for( ; ) ;", "break 1;",
    )))
    add("invalid numeric literal", "UNSUPPORTED_FEATURE", (main(f"return {part};") for part in (
        "00", "012", "0x10", "0b11", "0X", "2147483648", "9999999999999999", "1.0",
        ".5", "1e-2", "0x1p+1", "4u", "3LL", "1'234", "42wb",
    )))
    add("unsupported keyword", "UNSUPPORTED_FEATURE", (main(f"int {word}=0; return 0;") for word in (
        "bool", "float", "do", "switch", "struct", "static", "sizeof", "typedef",
        "_BitInt", "typeof_unqual", "true", "nullptr",
    )))
    add("unsupported operator", "UNSUPPORTED_FEATURE", (main(f"int x=0; x{op};return x;") for op in (
        "++", "--", "+=1", "-=1", "*=1", "/=1", "%=1", "<<=1", ">>=1", "<<1", ">>1",
        "&1", "|1", "^1", "?1:0", "->x", "[0]", "&=1", "|=1", "^=1",
    )))
    add("invalid source character", "LEXICAL_ERROR", (main("return 0;" + char) for char in (
        "@", "`", "$", "\\", "\x00", "\x01", "\r", "\u00a0", "\u2603",
    )))
    add("unterminated comment", "LEXICAL_ERROR", (
        prefix + "/* unterminated" for prefix in ("", main("return 0;"), "int x ", "/* ok */\n",
                                                 "// ok\r\n", "int main(void) {\n")
    ))
    add("malformed parameter list", "SYNTAX_ERROR", (f"int f({params});\n" + main("return 0;") for params in (
        "", "int,", "void,int x", "int x,,int y", "int x int y", "int x=2", ",int", "void x", "int x,void",
    )))
    add("unnamed parameter definition", "SYNTAX_ERROR", (
        f"int f({params}){{return 0;}}\n" + main("return 0;") for params in ("int", "int a,int", "int,int b")
    ))
    add("excessive parentheses", "LIMIT_ERROR", (
        main("return " + "(" * n + "0" + ")" * n + ";") for n in (129, 180, 300, 800)
    ))
    add("excessive blocks", "LIMIT_ERROR", (
        main("{" * n + ";" + "}" * n + "return 0;") for n in (129, 200, 512)
    ))
    add("excessive unary nesting", "LIMIT_ERROR", (
        main("return " + op * n + "0;") for op, n in (("!", 128), ("+ ", 140), ("- ", 300), ("! ", 512))
    ))
    add("excessive assignment nesting", "LIMIT_ERROR", (
        main("int x; return " + "x=" * n + "0;") for n in (128, 200, 700)
    ))
    add("preprocessing directive", "UNSUPPORTED_PREPROCESSING_DIRECTIVE", (
        prefix + directive + "\r\n" + main("return 0;")
        for prefix, directive in (
            ("", "#include <stdio.h>"), ("  ", "#define X 1"), ("\t", "#if 1"),
            ("/* lead */ ", "#ifdef X"), ("\n ", "#pragma once"), ("", '#embed "x"'),
            (" \t", "%:define X 1"), ("/* first\n*/", "%:include <x>"),
        )
    ))
    add("line splice", "UNSUPPORTED_LINE_SPLICING", (
        "int " + "\\" + newline + "main(void){return 0;}" for newline in ("\n", "\r\n")
    ))
    add("invalid encoding", "LEXICAL_ERROR", (
        b"int main(void){return 0;}" + tail for tail in (
            b"\xff", b"\xc3", b"\x80", b"\xf0\x9f", b"\xc0\xaf", b"\xed\xa0\x80", b"\xfe\xff",
        )
    ))
    add("recovery between definitions", "SYNTAX_ERROR", (
        bad + " int ok(void){return 0;} " + other + main("return 0;")
        for bad, other in (
            ("int f(void){return +;}", " int g(void){return (;}"),
            ("int f(int,);", " int g(void){return = 2;}"),
            ("int f(void){if () ; return 0;}", " int g(void){return 1 2;}"),
            ("int f(void){for(;;) int j;return 0;}", " int g(void){return f(,1);}"),
            ("int f(void){return 0}", " int g(void){return (0;}"),
        )
    ))
    add("semantic deletion or substitution", "NAME_ERROR", (
        main("return x;"), main("return f();"), "int unresolved(void);" + main("return 0;"),
        main("int x=0; int x=1; return x;"), main("for(int i=0;i<1;i=i+1);return i;"),
        "int f(int x){int x=0;return x;}" + main("return 0;"),
    ))
    add("semantic control flow", "CONTROL_FLOW_ERROR", (main(x) for x in (
        "break;return 0;", "continue;return 0;", "while(0);break;return 0;",
    )))
    add("semantic return", "RETURN_ERROR", (main(x) for x in (
        "return;", "if(1)return 0;", "return 0; ;", "{ return 0; }",
    )))
    random.Random(SEED).shuffle(cases)
    assert len({source for _, _, source in cases}) == len(cases) == 163
    return cases


def c_memory_regressions():
    """C-specific boundary and memory-safety regressions."""
    main_ok = "int main(void){return 0;}\n"
    return [
        ("oversized source 1MiB+1", "LIMIT_ERROR", (main_ok + " " * (1048577 - len(main_ok))).encode("ascii")),
        ("huge integer literal 8192 digits", "UNSUPPORTED_FEATURE", ("int main(void){return " + "9" * 8192 + ";}").encode("ascii")),
        ("long identifier 8192 chars undefined", "NAME_ERROR", ("int main(void){return " + "a" * 8192 + ";}").encode("ascii")),
        ("embedded NUL inside block comment", "LEXICAL_ERROR", b"int main(void){/* \x00 */ return 0;}"),
        ("embedded NUL inside line comment", "LEXICAL_ERROR", b"int main(void){// \x00\nreturn 0;}"),
        ("embedded NUL at byte 0", "LEXICAL_ERROR", b"\x00int main(void){return 0;}"),
        ("deeply nested if-else 200", "LIMIT_ERROR", ("int main(void){" + "if(1)" * 200 + "return 0;}").encode("ascii")),
        ("deeply nested while 200", "LIMIT_ERROR", ("int main(void){" + "while(0)" * 200 + ";return 0;}").encode("ascii")),
        ("deeply nested for 200", "LIMIT_ERROR", ("int main(void){" + "for(;;)" * 200 + ";return 0;}").encode("ascii")),
        ("deeply nested binary parens 1024", "LIMIT_ERROR", ("int main(void){return " + "(" * 1024 + "0" + ")" * 1024 + ";}").encode("ascii")),
        ("unclosed 500 blocks", "LIMIT_ERROR", ("int main(void){" + "{" * 500).encode("ascii")),
        ("deep binary chain 4000 terms with error", "SYNTAX_ERROR", ("int main(void){return " + "+".join(["1"] * 4000) + "+;}").encode("ascii")),
        ("many broken prototypes recovery", "SYNTAX_ERROR", ("int f(int,);\n" * 64 + main_ok).encode("ascii")),
        ("quoted string literal", "UNSUPPORTED_FEATURE", b'int main(void){return "hello";}\n'),
        ("unterminated string literal", "LEXICAL_ERROR", b'int main(void){return "unterminated;}\n'),
        ("quoted char literal", "UNSUPPORTED_FEATURE", b"int main(void){return 'a';}\n"),
        ("high-bit UTF-8 BOM prefix", "LEXICAL_ERROR", b"\xef\xbb\xbfint main(void){return 0;}"),
    ]


def run_batch(compiler_bin, entries, prefix):
    cases = []
    with tempfile.TemporaryDirectory(prefix="cminor-c-robustness-") as directory:
        work = Path(directory)
        source_path = work / "case.cm"
        output = work / "case.s"
        for index, (strategy, expected, source) in enumerate(entries, 1):
            source_path.write_bytes(source)
            preexisting = index % 2 == 0
            if preexisting:
                output.write_bytes(SENTINEL)
            else:
                output.unlink(missing_ok=True)
            started = time.monotonic()
            timed_out = False
            try:
                process = subprocess.run(
                    [str(compiler_bin), "case.cm"],
                    cwd=work,
                    capture_output=True,
                    text=True,
                    errors="replace",
                    timeout=TIMEOUT,
                )
                status, stderr, stdout = process.returncode, process.stderr, process.stdout
            except subprocess.TimeoutExpired as error:
                timed_out = True
                status = None
                stderr = (error.stderr or b"").decode("utf-8", errors="replace")
                stdout = (error.stdout or b"").decode("utf-8", errors="replace")
            elapsed = time.monotonic() - started
            codes = DIAGNOSTIC.findall(stderr)
            crash = (
                (status is not None and status < 0)
                or "AddressSanitizer" in stderr
                or "UndefinedBehaviorSanitizer" in stderr
                or "LeakSanitizer" in stderr
                or "[INTERNAL_ERROR]" in stderr
            )
            intact = (output.is_file() and output.read_bytes() == SENTINEL) if preexisting else not output.exists()
            temporary_artifacts = sorted(
                path.name for path in work.iterdir() if path.name not in {"case.cm", "case.s"}
            )
            snippet_preview = source[:256] if len(source) > 256 else source
            cases.append({
                "id": f"{prefix}{index:03d}",
                "strategy": strategy,
                "source_bytes": len(source),
                "source_preview": snippet_preview.decode("utf-8", errors="backslashreplace"),
                "source_sha256_prefix": base64.b64encode(snippet_preview[:32]).decode("ascii"),
                "expected_category": expected,
                "status": status,
                "diagnostic": stderr[:1024],
                "stdout": stdout,
                "duration_seconds": round(elapsed, 6),
                "timeout": timed_out,
                "crash": crash,
                "output_expected": "preserved" if preexisting else "absent",
                "output_as_expected": intact,
                "temporary_artifacts": temporary_artifacts,
                "passed": (
                    status == 1
                    and not crash
                    and not timed_out
                    and bool(codes)
                    and codes[0] == expected
                    and not stdout
                    and intact
                    and not temporary_artifacts
                ),
            })
    return cases


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=Path(os.environ.get("CMINORCC_BIN", C_ROOT / "build/cminorcc")))
    parser.add_argument("--json-out", type=Path)
    args = parser.parse_args()
    compiler_bin = args.bin.resolve()
    if not compiler_bin.is_file():
        raise SystemExit(f"compiler binary not found: {compiler_bin}")

    known_cases = run_batch(compiler_bin, corpus(), "R")
    c_reg_cases = run_batch(compiler_bin, c_memory_regressions(), "CMEM")

    all_cases = known_cases + c_reg_cases
    report = {
        "compiler": str(compiler_bin),
        "seed": SEED,
        "timeout_seconds": TIMEOUT,
        "effective_uid": os.geteuid(),
        "total": len(known_cases),
        "passed": sum(c["passed"] for c in known_cases),
        "failures": sum(not c["passed"] for c in known_cases),
        "timeouts": sum(c["timeout"] for c in all_cases),
        "crashes": sum(c["crash"] for c in all_cases),
        "c_regressions": {
            "total": len(c_reg_cases),
            "passed": sum(c["passed"] for c in c_reg_cases),
            "failures": sum(not c["passed"] for c in c_reg_cases),
            "cases": c_reg_cases,
        },
        "cases": known_cases,
    }
    text = json.dumps(report, indent=2) + "\n"
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(text, encoding="utf-8")
    else:
        sys.stdout.write(text)

    print(
        f"Robustness: {report['passed']}/{report['total']} known-invalid passed, "
        f"{report['c_regressions']['passed']}/{report['c_regressions']['total']} C memory-safety passed, "
        f"{report['timeouts']} timeouts, {report['crashes']} crashes",
        file=sys.stderr,
    )
    ok = report["failures"] == 0 and report["c_regressions"]["failures"] == 0
    if not ok:
        for c in all_cases:
            if not c["passed"]:
                print(f"  FAIL {c['id']} ({c['strategy']}): expected={c['expected_category']} status={c['status']} diag={c['diagnostic']!r}", file=sys.stderr)
    return int(not ok)


if __name__ == "__main__":
    sys.exit(main())
