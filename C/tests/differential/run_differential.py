"""Differential verification comparing C/build/cminorcc against Python/cminorcc."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

C_ROOT = Path(__file__).resolve().parents[2]
REPO_ROOT = C_ROOT.parent
sys.path.insert(0, str(C_ROOT))

from tests.acceptance.run_acceptance import ir_cases, negative_cases, positive_cases

DIAG_RE = re.compile(r"^([^:\n]+):([1-9]\d*):([1-9]\d*): error \[([A-Z_]+)\]")


def run_cmd(cmd, cwd, timeout=5):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)


def normalize_tokens(text):
    return "\n".join(line.rstrip() for line in text.splitlines())


def compile_and_exec(compiler_bin, source_name, work_dir, exe_name):
    s_file = f"{exe_name}.s"
    o_file = f"{exe_name}.o"
    r1 = run_cmd([str(compiler_bin), source_name, "-o", s_file], work_dir)
    if r1.returncode != 0:
        return None, r1.stderr
    r2 = run_cmd(["gcc", "-c", s_file, "-o", o_file], work_dir)
    if r2.returncode != 0:
        return None, r2.stderr
    r3 = run_cmd(["gcc", "-no-pie", o_file, "-o", exe_name], work_dir)
    if r3.returncode != 0:
        return None, r3.stderr
    r4 = run_cmd([f"./{exe_name}"], work_dir)
    return r4.returncode, ""


def compare_positive(c_bin, py_bin):
    results = []
    # Include all 59 positive cases plus raw ir_cases (which test non-zero exit statuses too)
    cases = list(positive_cases())
    seen_sources = {src for _, src in cases}
    for name, src, expected_ret in ir_cases():
        if src not in seen_sources:
            seen_sources.add(src)
            cases.append((f"ir-raw: {name} (exit {expected_ret & 0xff})", src))

    with tempfile.TemporaryDirectory(prefix="cminor-diff-pos-") as directory:
        work = Path(directory)
        for index, (name, source) in enumerate(cases):
            folder = work / str(index)
            folder.mkdir()
            src_name = "case.cm"
            (folder / src_name).write_bytes(source.encode("ascii"))

            stages = (
                ("tokens", "--dump-tokens"),
                ("ast", "--dump-ast"),
                ("symbols", "--dump-symbols"),
                ("ir", "--dump-ir"),
                ("llvm_ir", "--emit-backend-ir"),
            )
            stage_diffs = {}
            all_stages_match = True
            for stage_name, flag in stages:
                c_run = run_cmd([str(c_bin), flag, src_name], folder)
                py_run = run_cmd([str(py_bin), flag, src_name], folder)
                c_out = normalize_tokens(c_run.stdout) if stage_name == "tokens" else c_run.stdout
                py_out = normalize_tokens(py_run.stdout) if stage_name == "tokens" else py_run.stdout
                match = (
                    c_run.returncode == 0
                    and py_run.returncode == 0
                    and c_run.stderr == ""
                    and py_run.stderr == ""
                    and c_out == py_out
                )
                stage_diffs[stage_name] = match
                if not match:
                    all_stages_match = False

            c_exit, c_err = compile_and_exec(c_bin, src_name, folder, "c_exe")
            py_exit, py_err = compile_and_exec(py_bin, src_name, folder, "py_exe")
            native_match = (c_exit is not None and py_exit is not None and c_exit == py_exit)
            passed = all_stages_match and native_match
            results.append({
                "case": name,
                "kind": "positive",
                "stages": stage_diffs,
                "c_exit": c_exit,
                "py_exit": py_exit,
                "native_match": native_match,
                "error": c_err or py_err,
                "passed": passed,
            })
    return results


def parse_diag(stderr):
    m = DIAG_RE.search(stderr)
    if not m:
        return None
    return {"path": m.group(1), "line": int(m.group(2)), "column": int(m.group(3)), "code": m.group(4)}


def compare_negative(c_bin, py_bin):
    results = []
    cases = list(negative_cases())
    for ex_name in ("invalid-directive.cm", "invalid-forward-call.cm"):
        cases.append((f"example: {ex_name}", (C_ROOT / "examples" / ex_name).read_text(encoding="ascii"), None))

    with tempfile.TemporaryDirectory(prefix="cminor-diff-neg-") as directory:
        work = Path(directory)
        for index, (name, marked, _) in enumerate(cases):
            source = marked.replace("~", "", 1) if "~" in marked else marked
            folder = work / str(index)
            folder.mkdir()
            (folder / "case.cm").write_bytes(source.encode("ascii"))
            c_run = run_cmd([str(c_bin), "case.cm"], folder)
            py_run = run_cmd([str(py_bin), "case.cm"], folder)
            c_diag = parse_diag(c_run.stderr)
            py_diag = parse_diag(py_run.stderr)
            passed = (
                c_run.returncode == 1
                and py_run.returncode == 1
                and c_run.stdout == ""
                and py_run.stdout == ""
                and c_diag is not None
                and py_diag is not None
                and c_diag == py_diag
            )
            results.append({
                "case": name,
                "kind": "negative",
                "c_status": c_run.returncode,
                "py_status": py_run.returncode,
                "c_diag": c_diag,
                "py_diag": py_diag,
                "passed": passed,
            })
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--c-bin", type=Path, default=C_ROOT / "build/cminorcc")
    parser.add_argument("--py-bin", type=Path, default=REPO_ROOT / "Python/cminorcc")
    parser.add_argument("--json-out", type=Path, default=C_ROOT / "evidence/verification/differential.json")
    args = parser.parse_args()

    c_bin = args.c_bin.resolve()
    py_bin = args.py_bin.resolve()
    if not c_bin.is_file():
        raise SystemExit(f"C compiler binary not found: {c_bin}")
    if not py_bin.is_file():
        raise SystemExit(f"Python reference compiler not found: {py_bin}")

    pos = compare_positive(c_bin, py_bin)
    neg = compare_negative(c_bin, py_bin)
    all_cases = pos + neg
    passed = sum(1 for c in all_cases if c["passed"])
    payload = {
        "c_compiler": str(c_bin),
        "python_reference": str(py_bin),
        "total": len(all_cases),
        "positive": len(pos),
        "negative": len(neg),
        "passed": passed,
        "failed": len(all_cases) - passed,
        "cases": all_cases,
    }
    args.json_out.parent.mkdir(parents=True, exist_ok=True)
    args.json_out.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    print(
        f"Differential: {passed}/{len(all_cases)} matched "
        f"(positive {sum(c['passed'] for c in pos)}/{len(pos)}, "
        f"negative {sum(c['passed'] for c in neg)}/{len(neg)})",
        file=sys.stderr,
    )
    if passed != len(all_cases):
        for c in all_cases:
            if not c["passed"]:
                print(f"  DIFF FAIL: {c}", file=sys.stderr)
    return int(passed != len(all_cases))


if __name__ == "__main__":
    sys.exit(main())
