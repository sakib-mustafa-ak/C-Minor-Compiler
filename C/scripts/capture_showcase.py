"""Capture genuine C17 showcase, boundary, and determinism evidence."""

import argparse
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

C_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(C_ROOT))

from tests.acceptance.run_acceptance import capacity_source


def record(command, cwd, *, expected=0, timeout=5):
    run = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=timeout)
    if run.returncode != expected:
        raise AssertionError(f"{command!r}: expected {expected}, got {run.returncode}: {run.stderr}")
    return run


def native_pipeline(cminorcc_rel, source, assembly, obj, executable, cwd):
    commands = [
        [cminorcc_rel, source, "-o", assembly],
        ["gcc", "-c", assembly, "-o", obj],
        ["gcc", "-no-pie", obj, "-o", executable],
        [f"./{executable}"],
    ]
    lines = []
    for command in commands:
        run = record(command, cwd)
        lines.extend((f"$ {shlex.join(command)}", f"Expected exit: 0; observed exit: {run.returncode}"))
        if run.stdout:
            lines.append(run.stdout.rstrip())
        if run.stderr:
            lines.append(run.stderr.rstrip())
    return commands, lines


def inspect_elf(executable, cwd):
    commands = [["file", executable], ["readelf", "-h", "-s", "-d", executable]]
    lines = []
    for command in commands:
        lines.extend((
            f"$ {shlex.join(command)}",
            "\n".join(line.rstrip() for line in record(command, cwd).stdout.splitlines()),
        ))
    return commands, lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=Path(os.environ.get("CMINORCC_BIN", C_ROOT / "build/cminorcc")))
    parser.add_argument("--with-verification", action="store_true",
                        help="Also generate evidence/verification/boundary.txt and determinism.txt")
    args = parser.parse_args()

    cminorcc_abs = args.bin.resolve()
    if not cminorcc_abs.is_file():
        raise SystemExit(f"compiler binary not found: {cminorcc_abs}")
    cminorcc_rel = "./" + str(cminorcc_abs.relative_to(C_ROOT)) if cminorcc_abs.is_relative_to(C_ROOT) else str(cminorcc_abs)

    evidence = C_ROOT / "evidence/showcase"
    evidence.mkdir(parents=True, exist_ok=True)
    build = C_ROOT / "build"
    build.mkdir(exist_ok=True)

    source_rel = "evidence/showcase/source.cm"
    shutil.copyfile(C_ROOT / "examples/showcase.cm", C_ROOT / source_rel)
    commands = [["cp", "examples/showcase.cm", source_rel]]

    dump_outputs = {}
    for flag, name in (
        ("--dump-tokens", "tokens.txt"),
        ("--dump-ast", "ast.txt"),
        ("--dump-symbols", "symbols.txt"),
        ("--dump-ir", "student-ir.txt"),
        ("--emit-backend-ir", "backend.ll"),
    ):
        command = [cminorcc_rel, flag, source_rel]
        r1 = record(command, C_ROOT)
        r2 = record(command, C_ROOT)
        if r1.stderr or r1.stdout != r2.stdout:
            raise AssertionError(f"{flag}: unexpected diagnostic or nonreproducible output")
        (evidence / name).write_text(r1.stdout, encoding="utf-8")
        dump_outputs[flag] = r1.stdout
        commands.append(f"{shlex.join(command)} > evidence/showcase/{name}")

    assembly = "evidence/showcase/output.s"
    obj = "evidence/showcase/output.o"
    executable = "evidence/showcase/executable"
    pipeline, stages = native_pipeline(cminorcc_rel, source_rel, assembly, obj, executable, C_ROOT)
    (evidence / "execution-result.txt").write_text("\n".join(stages) + "\n", encoding="utf-8")
    inspected, inspection = inspect_elf(executable, C_ROOT)
    (evidence / "executable-inspection.txt").write_text("\n".join(inspection) + "\n", encoding="utf-8")
    commands.extend(pipeline + inspected)

    second = "build/showcase-repeat.s"
    record([cminorcc_rel, source_rel, "-o", second], C_ROOT)
    if (C_ROOT / assembly).read_bytes() != (C_ROOT / second).read_bytes():
        raise AssertionError("assembly differs on identical source")
    commands.extend(([cminorcc_rel, source_rel, "-o", second], ["cmp", assembly, second]))

    bad_command = [cminorcc_rel, "--check", "examples/invalid-forward-call.cm"]
    bad = record(bad_command, C_ROOT, expected=1)
    (evidence / "diagnostics.txt").write_text(
        f"$ {shlex.join(bad_command)}\nExit: {bad.returncode}\n{bad.stderr}",
        encoding="utf-8",
    )
    commands.append(bad_command)

    (evidence / "reproduction-commands.txt").write_text(
        "From C/: python3 scripts/capture_showcase.py\n"
        "The capture runner asserts exit 0 except for the diagnostic example (exit 1).\n"
        "Compiler invokes: llc -O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm <staging>/input.ll -o <staging>/output.s\n"
        "Publication preflight: as --64 <staging>/output.s -o <staging>/verify.o\n"
        + "\n".join(cmd if isinstance(cmd, str) else shlex.join(cmd) for cmd in commands)
        + "\n",
        encoding="utf-8",
    )

    if args.with_verification:
        verif = C_ROOT / "evidence/verification"
        verif.mkdir(parents=True, exist_ok=True)
        fixture = capacity_source()
        (build / "boundary.cm").write_bytes(fixture.encode("ascii"))
        _, boundary_lines = native_pipeline(
            cminorcc_rel, "build/boundary.cm", "build/boundary.s", "build/boundary.o", "build/boundary", C_ROOT
        )
        tok_out = record([cminorcc_rel, "--dump-tokens", "build/boundary.cm"], C_ROOT).stdout
        non_eof_tokens = sum(1 for line in tok_out.splitlines() if line.strip() and " EOF ''" not in line)
        boundary_lines.extend((
            f"Bytes: {len(fixture)}; non-EOF tokens: {non_eof_tokens}.",
            "32 definitions; 6 parameters per helper; 64 declarations in one block.",
            "16 nested block and expression levels; 2048-character longest line.",
        ))
        (verif / "boundary.txt").write_text("\n".join(boundary_lines) + "\n", encoding="utf-8")

        (verif / "determinism.txt").write_text(
            f"Compiler: {cminorcc_rel}\n"
            f"Stable source path: {source_rel}\n"
            "Repeated --dump-tokens, --dump-ast, --dump-symbols, --dump-ir and --emit-backend-ir dumps compared byte-for-byte equal.\n"
            f"Assembly files compared byte-for-byte: {assembly} and {second} ({(C_ROOT / assembly).stat().st_size} bytes).\n",
            encoding="utf-8",
        )


if __name__ == "__main__":
    main()
