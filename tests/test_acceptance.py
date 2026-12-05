"""Negative functional acceptance through the public compiler, including Appendix B.5."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from tests.test_native import native_cases, run_native
from tests.test_semantics import negative_cases

ROOT = Path(__file__).resolve().parents[1]
SENTINEL = b"previous output\x00\xff\n"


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


def negative_acceptance():
    # The Appendix B.5 initialized declaration is the canonical redeclaration case.
    semantic = (case for case in negative_cases() if case[0] != "local redeclared")
    fixtures = (*semantic, *appendix_b5())
    positive = {source for _, source in native_cases()}
    seen = set()
    results = []
    with tempfile.TemporaryDirectory(prefix="cminor-acceptance-") as directory:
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
            command = [str(ROOT / "cminorcc"), "case.cm"]
            run = subprocess.run(command, cwd=work, capture_output=True, text=True, timeout=5)
            expected = f"case.cm:{line}:{column}: error [{category}]"
            preserved = output.is_file() and output.read_bytes() == SENTINEL
            clean = {p.name for p in work.iterdir()} == {"case.cm", "case.s"}
            results.append({
                "name": name, "source": source, "expected": expected, "status": run.returncode,
                "diagnostic": run.stderr, "preserved": preserved, "clean": clean,
                "passed": run.returncode == 1 and run.stderr.startswith(expected)
                and not run.stdout and "Traceback (" not in run.stderr and preserved and clean,
            })
    return results


class AcceptanceTests(unittest.TestCase):
    def test_rejected_sources_through_default_compilation(self):
        for case in negative_acceptance():
            with self.subTest(case=case["name"]):
                self.assertTrue(case["passed"], case)


if __name__ == "__main__":
    positive = run_native()
    negative = negative_acceptance()
    print(json.dumps({
        "total": len(positive) + len(negative), "positive": len(positive), "negative": len(negative),
        "passed": sum(case["passed"] for case in (*positive, *negative)),
        "native": positive, "rejections": negative,
    }, indent=2))
    sys.exit(int(not all(case["passed"] for case in (*positive, *negative))))
