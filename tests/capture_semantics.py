"""Capture real M3 command outputs from the repository root."""

from pathlib import Path
import subprocess
import tempfile

from compiler.lexer import lex
from tests.test_frontend import capacity_source


def checked(command, expected_status):
    run = subprocess.run(command, capture_output=True, text=True, timeout=5)
    if run.returncode != expected_status:
        raise AssertionError(f"{command!r}: expected {expected_status}, got {run.returncode}: {run.stderr}")
    return run


def main():
    output = Path("evidence/m3")
    source = "examples/shadowing.cm"
    check = checked(["./cminorcc", "--check", source], 0)
    symbols = checked(["./cminorcc", "--dump-symbols", source], 0)
    invalid = checked(["./cminorcc", "--check", "examples/invalid-forward-call.cm"], 1)
    (output / "symbols.txt").write_text(symbols.stdout, encoding="utf-8")
    (output / "diagnostic.txt").write_text(invalid.stderr, encoding="utf-8")
    fixture = capacity_source()
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "boundary.cm"
        path.write_bytes(fixture.encode("ascii"))
        boundary = checked(["./cminorcc", "--check", str(path)], 0)
        assembly_present = path.with_suffix(".s").exists()

    def describe(run):
        return (f"exit={run.returncode}, stdout characters={len(run.stdout)}, "
                f"stderr characters={len(run.stderr)}")

    lines = [
        f"./cminorcc --check {source}",
        "Expected: exit 0, silent. Observed: " + describe(check),
        f"./cminorcc --dump-symbols {source}",
        "Expected: exit 0, symbol dump on stdout. Observed: " + describe(symbols),
        "./cminorcc --check examples/invalid-forward-call.cm",
        "Expected: exit 1, NAME_ERROR at 2:12 on stderr. Observed: " + describe(invalid),
        "./cminorcc --check <temporary-directory>/boundary.cm",
        "Expected: exit 0, silent, no .s. Observed: " + describe(boundary),
        f"Assembly present after check: {assembly_present}",
        f"Fixture: {len(fixture.encode('ascii'))} bytes, {len(lex(fixture)) - 1} non-EOF tokens, "
        f"{max(map(len, fixture.splitlines()))} characters on longest line.",
        "Fixture includes 32 definitions, six parameters per helper, 64 locals in main, "
        "and 16 nested blocks with 16 parenthesized expression levels.",
    ]
    (output / "cli.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
