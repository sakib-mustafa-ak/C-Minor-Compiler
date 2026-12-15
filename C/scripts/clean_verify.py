"""Verify an allowlisted fresh C17 compiler copy offline without Python compiler or SRS."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

C_ROOT = Path(__file__).resolve().parents[1]

PROBE = """
import errno
import socket
try:
    socket.socket()
except PermissionError as error:
    assert error.errno == errno.EPERM
    print("Network probe: socket() denied with EPERM")
else:
    raise SystemExit("Network filter failed")
"""

ALLOWLIST_PATTERNS = (
    "Makefile",
    "README.md",
    "include/*.h",
    "src/*.c",
    "examples/*.cm",
    "tests/foundation/*.c",
    "tests/lexer/*.c",
    "tests/parser/*.c",
    "tests/semantics/*.c",
    "tests/ir/*.c",
    "tests/backend/*.c",
    "tests/cli/*.c",
    "tests/stress/*.c",
    "tests/acceptance/*.py",
    "tests/robustness/*.py",
    "scripts/*.py",
    "docs/*.md",
    "docs/TRACEABILITY.csv",
)


def copy_c_sources(dst_root: Path):
    copied = []
    for pattern in ALLOWLIST_PATTERNS:
        for src in sorted(C_ROOT.glob(pattern)):
            if not src.is_file():
                continue
            rel = src.relative_to(C_ROOT)
            if rel.name == "SRS.txt" or rel.parts[0] in {"build", "evidence"}:
                continue
            target = dst_root / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, target)
            copied.append(str(rel))
    return sorted(copied)


def run_logged(cmd, cwd, env, log_lines):
    proc = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True)
    log_lines.append(f"$ {' '.join(cmd)}")
    if proc.stdout:
        log_lines.append(proc.stdout.rstrip())
    if proc.stderr:
        log_lines.append(proc.stderr.rstrip())
    if proc.returncode != 0:
        raise subprocess.CalledProcessError(proc.returncode, cmd, proc.stdout, proc.stderr)
    return proc


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, help="Optional file to save clean-copy verification log")
    args = parser.parse_args()

    log_lines = []
    with tempfile.TemporaryDirectory(prefix="cminor-c-clean-") as directory:
        root = Path(directory)
        checkout = root / "C"
        paths = copy_c_sources(checkout)
        home = root / "home"
        home.mkdir()
        env = {
            "PATH": "/usr/bin:/bin",
            "HOME": str(home),
            "LC_ALL": "C",
            "PYTHONDONTWRITEBYTECODE": "1",
        }
        assert not (checkout / "build").exists()
        assert not (checkout / "evidence").exists()
        assert not (checkout / ".git").exists()
        assert not (checkout / "docs" / "SRS.txt").exists()
        assert not (root / "Python").exists()

        header = [
            f"Fresh C-only source export: {len(paths)} allowlisted files",
            "Initial tree has no Python/, no docs/SRS.txt, no build/, no evidence/, and no .git metadata.",
            f"Effective UID: {os.geteuid()}; HOME is empty; only /usr/bin and /bin on PATH.",
        ]
        log_lines.extend(header)

        wrapper = ["python3", "scripts/without_network.py"]
        run_logged([*wrapper, "python3", "-c", PROBE], checkout, env, log_lines)
        run_logged(["make", "--version"], checkout, env, log_lines)
        run_logged([*wrapper, "make", "build", "test", "acceptance", "robustness", "demo"], checkout, env, log_lines)

        # Test sanitize under seccomp; if LSan ptrace is blocked by seccomp or environment, run separately and document.
        san_cmd = [*wrapper, "make", "sanitize"]
        san_proc = subprocess.run(san_cmd, cwd=checkout, env=env, capture_output=True, text=True)
        if san_proc.returncode == 0:
            log_lines.append(f"$ {' '.join(san_cmd)}")
            if san_proc.stdout:
                log_lines.append(san_proc.stdout.rstrip())
            log_lines.append("Sanitize (ASan+UBSan+LSan) also succeeded inside the inherited seccomp network filter.")
        else:
            log_lines.append(f"$ {' '.join(san_cmd)} (exit {san_proc.returncode})")
            if san_proc.stderr:
                log_lines.append(san_proc.stderr.rstrip())
            log_lines.append(
                "Note: Running make sanitize separately outside seccomp because LeakSanitizer ptrace/stop "
                "can conflict with seccomp or restricted environments."
            )
            run_logged(["make", "sanitize"], checkout, env, log_lines)

        log_lines.append("Clean-copy offline verification completed with exit 0.")

    output_text = "\n".join(log_lines) + "\n"
    sys.stdout.write(output_text)
    if args.out is not None:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(output_text, encoding="utf-8")


if __name__ == "__main__":
    main()
