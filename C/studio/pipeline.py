"""Optional Studio pipeline adapter invoking the standalone C17 compiler binaries.

All lexing, parsing, semantic analysis, student IR generation/validation,
LLVM IR lowering, assembly emission, and diagnostics are executed in C via
`build/cminor-studio-inspect` and `build/cminorcc`.
"""

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]


def _resolve_bin(env_name, default_path):
    raw = os.environ.get(env_name)
    if not raw:
        return default_path
    candidate = Path(raw)
    if candidate.is_absolute():
        return candidate
    cwd_candidate = candidate.resolve()
    if cwd_candidate.exists():
        return cwd_candidate
    return (ROOT / candidate).resolve()


CMINORCC_BIN = _resolve_bin("CMINORCC_BIN", ROOT / "build" / "cminorcc")
INSPECT_BIN = _resolve_bin("CMINOR_INSPECT_BIN", ROOT / "build" / "cminor-studio-inspect")
STAGES = ("lex", "parse", "semantic", "ir", "llvm", "assembly", "link", "execute")
TRUSTED_MANIFEST = Path(__file__).with_name("trusted-examples.json")

_DIAG_RE = re.compile(r"^(.*?):(\d+):(\d+):\s*(error|warning|note)\s*\[([A-Z0-9_]+)\]:\s*(.*)$")
_SIMPLE_DIAG_RE = re.compile(r"^(.*?):\s*(error|warning|note)\s*\[([A-Z0-9_]+)\]:\s*(.*)$")


def examples():
    menu = (
        ("showcase", "Complete showcase", "examples/showcase.cm", True),
        ("arithmetic", "Arithmetic & precedence", "examples/arithmetic.cm", True),
        ("factorial", "Factorial recursion", "studio/examples/factorial.cm", True),
        ("calls", "Direct calls", "examples/frontend.cm", True),
        ("loops", "Loops & jumps", "studio/examples/loops.cm", True),
        ("shadowing", "Variable shadowing", "examples/shadowing.cm", True),
        ("short-circuit", "Short-circuit logic", "studio/examples/short-circuit.cm", True),
        ("evaluation-order", "Evaluation order", "studio/examples/evaluation-order.cm", True),
        ("mutual-recursion", "Mutual recursion", "studio/examples/mutual-recursion.cm", True),
        ("semantic-error", "Undeclared function", "examples/invalid-forward-call.cm", False),
        ("lexical-error", "Unsupported directive", "examples/invalid-directive.cm", False),
    )
    digests = json.loads(TRUSTED_MANIFEST.read_text(encoding="ascii"))
    entries = {}
    for key, label, path, runnable in menu:
        raw = (ROOT / path).read_bytes()
        trusted = runnable and hashlib.sha256(raw).hexdigest() == digests.get(key)
        entries[key] = {
            "id": key,
            "label": label,
            "filename": Path(path).name,
            "source": raw.decode("ascii").replace("\r\n", "\n"),
            "runnable": trusted,
        }
    return entries


def _safe_source_name(filename):
    name = Path(filename or "workspace.cm").name
    if not name.endswith((".cm", ".c")) or name in (".cm", ".c"):
        return "workspace.cm"
    return name


def _parse_cminorcc_diagnostics(stderr_text, returncode):
    diags = []
    for line in stderr_text.splitlines():
        m = _DIAG_RE.match(line)
        if m:
            path, line_no, col_no, severity, code, msg = m.groups()
            ln = int(line_no)
            col = int(col_no)
            diags.append({
                "code": code,
                "severity": severity,
                "message": msg,
                "span": {
                    "path": path,
                    "start": {"offset": 0, "line": ln, "column": col},
                    "end": {"offset": 0, "line": ln, "column": col},
                },
            })
            continue
        m_simple = _SIMPLE_DIAG_RE.match(line)
        if m_simple:
            _, severity, code, msg = m_simple.groups()
            diags.append({"code": code, "severity": severity, "message": msg})
    if not diags:
        msg = stderr_text.strip() or f"cminorcc failed with exit status {returncode}"
        diags.append({"code": "BACKEND_ERROR", "severity": "error", "message": msg})
    return diags


def compile_source(source, filename, action, emit):
    """Run the C17 compiler stages via subprocess, publishing structured inspection events."""
    last = {"check": 2, "compile": 5, "run": 7}[action]
    for index, stage in enumerate(STAGES):
        emit({"stage": stage, "status": "not-started" if index <= last else "not-applicable"})
    current = "lex"

    def running(stage):
        nonlocal current
        current = stage
        emit({"stage": stage, "status": "running"})

    def passed(data=None):
        emit({"stage": current, "status": "passed", "data": data})

    def failed(diagnostics):
        emit({"stage": current, "status": "failed", "diagnostics": diagnostics})

    try:
        with TemporaryDirectory(prefix="cminor-studio-") as directory:
            workspace = Path(directory)
            source_file = workspace / _safe_source_name(filename)
            source_file.write_bytes(source.encode("utf-8"))

            running("lex")
            inspect_cmd = [str(INSPECT_BIN)] + (["--check"] if action == "check" else []) + [str(source_file)]
            inspect_res = subprocess.run(
                inspect_cmd,
                cwd=workspace,
                capture_output=True,
                text=True,
                errors="replace",
                timeout=20,
                check=False,
            )
            try:
                payload = json.loads(inspect_res.stdout)
            except ValueError as exc:
                msg = inspect_res.stderr.strip() or f"cminor-studio-inspect returned invalid output ({exc})"
                failed([{"code": "INTERNAL_ERROR", "severity": "error", "message": msg}])
                return

            if "tokens" not in payload:
                failed(payload.get("diagnostics") or [{"code": "INTERNAL_ERROR", "severity": "error", "message": "Lexing failed."}])
                return
            passed(payload["tokens"])

            running("parse")
            if "ast" not in payload:
                failed(payload.get("diagnostics") or [{"code": "SYNTAX_ERROR", "severity": "error", "message": "Parsing failed."}])
                return
            passed(payload["ast"])

            running("semantic")
            if "semantic" not in payload:
                failed(payload.get("diagnostics") or [{"code": "NAME_ERROR", "severity": "error", "message": "Semantic analysis failed."}])
                return
            passed(payload["semantic"])

            if action == "check":
                return

            running("ir")
            if "ir" not in payload:
                failed(payload.get("diagnostics") or [{"code": "INTERNAL_ERROR", "severity": "error", "message": "IR generation failed."}])
                return
            passed(payload["ir"])

            running("llvm")
            if "llvm" not in payload:
                failed(payload.get("diagnostics") or [{"code": "BACKEND_ERROR", "severity": "error", "message": "LLVM IR emission failed."}])
                return
            passed(payload["llvm"])

            assembly = workspace / "output.s"
            running("assembly")
            asm_cmd = [str(CMINORCC_BIN), str(source_file), "-o", str(assembly)]
            asm_res = subprocess.run(
                asm_cmd,
                cwd=workspace,
                capture_output=True,
                text=True,
                errors="replace",
                timeout=20,
                check=False,
            )
            if asm_res.returncode != 0 or not assembly.is_file():
                failed(_parse_cminorcc_diagnostics(asm_res.stderr, asm_res.returncode))
                return
            passed(assembly.read_text(encoding="utf-8"))

            if action != "run":
                return

            running("link")
            obj = workspace / "output.o"
            executable = workspace / "example"
            for command in (
                ["gcc", "-c", str(assembly), "-o", str(obj)],
                ["gcc", "-no-pie", str(obj), "-o", str(executable)],
            ):
                emit({"command": command})
                res = subprocess.run(
                    command,
                    cwd=workspace,
                    capture_output=True,
                    text=True,
                    errors="replace",
                    timeout=15,
                    check=False,
                )
                emit({"stdout": res.stdout, "stderr": res.stderr, "exit": res.returncode})
                if res.returncode != 0:
                    msg = res.stderr.strip() or f"{command[0]} failed with exit status {res.returncode}"
                    failed([{"code": "BACKEND_ERROR", "severity": "error", "message": msg}])
                    return
            passed({
                "artifacts": {
                    "output.s": assembly.stat().st_size,
                    "output.o": obj.stat().st_size,
                    "example": executable.stat().st_size,
                }
            })

            running("execute")
            command = [sys.executable, str(ROOT / "studio" / "runner.py"), str(executable)]
            emit({"command": command})
            res = subprocess.run(
                command,
                cwd=workspace,
                capture_output=True,
                text=True,
                errors="replace",
                timeout=3,
                check=False,
                env={"PATH": "/usr/bin:/bin", "LC_ALL": "C"},
            )
            details = {"stdout": res.stdout, "stderr": res.stderr, "exit": res.returncode}
            emit(details)
            emit({
                "stage": current,
                "status": "passed" if res.returncode == 0 else "failed",
                "data": details,
            })
    except subprocess.TimeoutExpired as error:
        failed([{"code": "EXECUTION_TIMEOUT", "severity": "error", "message": str(error)}])
    except OSError as error:
        failed([{"code": "IO_ERROR", "severity": "error", "message": str(error)}])
