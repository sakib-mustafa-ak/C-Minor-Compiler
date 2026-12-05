"""Reproduce the M5 arithmetic and showcase artifacts from the repository root."""

from pathlib import Path
import os
import shlex
import shutil
import subprocess
import sys

from compiler.lexer import lex
from tests.test_frontend import capacity_source


def record(command, *, expected=0, timeout=5):
    run = subprocess.run(command, capture_output=True, text=True, timeout=timeout)
    if run.returncode != expected:
        raise AssertionError(f"{command!r}: expected {expected}, got {run.returncode}: {run.stderr}")
    return run


def native_pipeline(source, assembly, obj, executable):
    commands = [
        ["./cminorcc", source, "-o", assembly],
        ["gcc", "-c", assembly, "-o", obj],
        ["gcc", "-no-pie", obj, "-o", executable],
        [f"./{executable}"],
    ]
    lines = []
    for command in commands:
        run = record(command)
        lines.extend((f"$ {shlex.join(command)}", f"Expected exit: 0; observed exit: {run.returncode}"))
        if run.stdout:
            lines.append(run.stdout.rstrip())
        if run.stderr:
            lines.append(run.stderr.rstrip())
    return commands, lines


def inspect(executable):
    commands = [["file", executable], ["readelf", "-h", "-s", "-d", executable]]
    lines = []
    for command in commands:
        lines.extend((f"$ {shlex.join(command)}", "\n".join(line.rstrip() for line in record(command).stdout.splitlines())))
    return commands, lines


def main():
    evidence = Path("evidence/showcase")
    evidence.mkdir(parents=True, exist_ok=True)
    build = Path("build")
    build.mkdir(exist_ok=True)
    summary = Path("evidence/m5")
    summary.mkdir(parents=True, exist_ok=True)
    source = "evidence/showcase/source.cm"
    shutil.copyfile("examples/showcase.cm", source)
    commands = [["cp", "examples/showcase.cm", source]]
    for flag, name in (
        ("--dump-tokens", "tokens.txt"), ("--dump-ast", "ast.txt"),
        ("--dump-symbols", "symbols.txt"), ("--dump-ir", "student-ir.txt"),
        ("--emit-backend-ir", "backend.ll"),
    ):
        command = ["./cminorcc", flag, source]
        result = record(command)
        if result.stderr or result.stdout != record(command).stdout:
            raise AssertionError(f"{flag}: unexpected diagnostic or nonreproducible output")
        (evidence / name).write_text(result.stdout, encoding="utf-8")
        commands.append(f"{shlex.join(command)} > {evidence / name}")
    assembly, obj, executable = (str(evidence / name) for name in ("output.s", "output.o", "executable"))
    pipeline, stages = native_pipeline(source, assembly, obj, executable)
    (evidence / "execution-result.txt").write_text("\n".join(stages) + "\n")
    inspected, inspection = inspect(executable)
    (evidence / "executable-inspection.txt").write_text("\n".join(inspection) + "\n")
    commands.extend(pipeline + inspected)

    second = str(build / "m5-showcase-repeat.s")
    record(["./cminorcc", source, "-o", second])
    if Path(assembly).read_bytes() != Path(second).read_bytes():
        raise AssertionError("assembly differs on identical source")
    commands.extend((["./cminorcc", source, "-o", second], ["cmp", assembly, second]))
    bad_command = ["./cminorcc", "--check", "examples/invalid-forward-call.cm"]
    bad = record(bad_command, expected=1)
    (evidence / "diagnostics.txt").write_text(f"$ {shlex.join(bad_command)}\nExit: {bad.returncode}\n{bad.stderr}")
    commands.append(bad_command)
    (evidence / "reproduction-commands.txt").write_text(
        "From the repository root: python3 -m tests.capture_native\n"
        "The capture runner asserts exit 0 except for the diagnostic example (exit 1).\n"
        "Compiler invokes: llc -O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm <staging>/input.ll -o <staging>/output.s\n"
        "Publication preflight: as --64 <staging>/output.s -o <staging>/verify.o\n"
        "\n".join(command if isinstance(command, str) else shlex.join(command) for command in commands) + "\n"
    )
    _, arithmetic = native_pipeline("examples/arithmetic.cm", "build/arithmetic.s",
                                    "build/arithmetic.o", "build/arithmetic")
    _, arithmetic_inspection = inspect("build/arithmetic")
    (summary / "arithmetic.txt").write_text("\n".join(arithmetic + arithmetic_inspection) + "\n")

    fixture = capacity_source()
    (build / "m5-boundary.cm").write_bytes(fixture.encode("ascii"))
    _, boundary = native_pipeline("build/m5-boundary.cm", "build/m5-boundary.s",
                                  "build/m5-boundary.o", "build/m5-boundary")
    boundary.extend((f"Bytes: {len(fixture)}; non-EOF tokens: {len(lex(fixture)) - 1}.",
                     "32 definitions; six parameters per helper; 64 declarations in one block.",
                     "16 nested block and expression levels; 2048-character longest line."))
    (summary / "boundary.txt").write_text("\n".join(boundary) + "\n")

    versions = [f"Python {sys.version.split()[0]}", f"Effective UID: {os.geteuid()}"]
    for tool in ("llc", "gcc", "as", "readelf", "file"):
        output = record([tool, "--version"]).stdout.splitlines()
        versions.append(f"{tool}: {output[0]}")
    versions.append(record(["./cminorcc", "--capabilities"]).stdout.rstrip())
    (summary / "environment.txt").write_text("\n".join(versions) + "\n")
    (summary / "determinism.txt").write_text(
        f"Stable source path: {source}\n"
        "Repeated token, AST, symbol, student IR and LLVM dumps compared equal.\n"
        f"Assembly files compared byte-for-byte: {assembly} and {second}.\n"
    )


if __name__ == "__main__":
    main()
