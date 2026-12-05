"""Reproduce M4 CLI evidence and test-only IR evaluation results."""

import json
from pathlib import Path
import subprocess
import tempfile

from compiler import ir
from compiler.ir_validator import IRValidationError, validate_ir
from compiler.lexer import lex
from tests.ir_evaluator import evaluate
from tests.test_frontend import capacity_source
from tests.test_ir import cases, lower, replacements


def cli(source):
    return subprocess.run(["./cminorcc", "--dump-ir", str(source)],
                          text=True, capture_output=True, timeout=5)


def main():
    output = Path("evidence/m4")
    behavior = []
    for name, source, expected in cases():
        observed = evaluate(lower(source))
        behavior.append({"case": name, "expected": expected, "observed": observed, "passed": expected == observed})
    malformed = []
    for index, (expected, module) in enumerate(replacements(), 1):
        try:
            validate_ir(module)
        except IRValidationError as error:
            observed = str(error)
        else:
            observed = "unexpectedly accepted"
        malformed.append({"case": index, "expected_message_contains": expected,
                          "observed": observed, "passed": expected in observed})
    results = {"test_only_evaluation": behavior, "validator_rejections": malformed}
    (output / "cases.json").write_text(json.dumps(results, indent=2) + "\n")
    if not all(result["passed"] for group in results.values() for result in group):
        raise AssertionError("IR evidence contains failed cases")

    for example in ("showcase", "frontend", "shadowing"):
        source = Path("examples", f"{example}.cm")
        run = cli(source)
        if run.returncode or run.stderr or run.stdout != cli(source).stdout:
            raise AssertionError(f"{source}: unsuccessful or non-deterministic dump")
        (output / f"{example}.ir.txt").write_text(run.stdout)
    bad = cli("examples/invalid-forward-call.cm")
    if bad.returncode != 1 or bad.stdout or "NAME_ERROR" not in bad.stderr:
        raise AssertionError("semantic failure was not propagated")
    (output / "diagnostic.txt").write_text(bad.stderr)

    fixture = capacity_source()
    module = lower(fixture)
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory, "boundary.cm")
        path.write_bytes(fixture.encode("ascii"))
        checked = cli(path)
        if (checked.returncode != 0 or checked.stderr or checked.stdout != ir.dump_ir(module)
                or path.with_suffix(".s").exists()):
            raise AssertionError("boundary CLI dump failed")
    showcase = evaluate(lower(Path("examples/showcase.cm").read_text()))
    if showcase != 0:
        raise AssertionError("showcase IR did not return 0")
    (output / "verification.txt").write_text(
        f"Test-only evaluator: {len(behavior)} passed, 0 failed.\n"
        f"Malformed IR validator: {len(malformed)} rejected, 0 unexpectedly accepted.\n"
        "Repeated CLI IR dumps matched for showcase.cm, frontend.cm and shadowing.cm.\n"
        f"Showcase expected 0, test-only evaluator observed {showcase}.\n"
        f"Invalid example: expected exit 1, observed {bad.returncode}, empty stdout.\n"
        f"Boundary: {len(fixture)} ASCII bytes, {len(lex(fixture)) - 1} non-EOF tokens,"
        f" {len(module.functions)} definitions.\n"
        "Fixture also contains six parameters per helper, 64 locals in one block, 16 block and expression"
        " nesting levels and a 2048-character line.\n"
        f"Boundary CLI: expected exit 0, observed {checked.returncode}, no .s file.\n"
    )


if __name__ == "__main__":
    main()
