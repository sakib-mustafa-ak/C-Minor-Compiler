"""Bounded subprocess execution and atomic output publication."""

from pathlib import Path
import re
import shlex
import stat
import subprocess
from tempfile import TemporaryDirectory

from .llvm_backend import TARGET

TOOL_TIMEOUT = 15
LLC_FLAGS = ("-O0", f"-mtriple={TARGET}", "-filetype=asm")
MAIN_LABEL = re.compile(rb"(?m)^main:[ \t]*(?:#.*)?$")
MAIN_EXPORT = re.compile(rb"(?m)^[ \t]*\.globl[ \t]+main(?:[ \t]*(?:#.*)?)$")


class BackendError(Exception):
    """External tool failure with the command and its available result."""

    def __init__(self, command, message, status=None, stderr=""):
        exit_detail = "status unavailable" if status is None else f"exit {status}"
        detail = f"{shlex.join(command)} ({exit_detail}): {message}"
        if stderr.strip():
            detail += f"\n{stderr.rstrip()}"
        super().__init__(detail)


def run_tool(command: list[str]) -> subprocess.CompletedProcess:
    try:
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                text=True, errors="replace", timeout=TOOL_TIMEOUT, check=False)
    except subprocess.TimeoutExpired as error:
        stderr = error.stderr or b""
        if isinstance(stderr, bytes):
            stderr = stderr.decode("utf-8", errors="replace")
        raise BackendError(command, f"timed out after {TOOL_TIMEOUT} seconds", stderr=stderr) from error
    except OSError as error:
        raise BackendError(command, error.strerror or str(error)) from error
    if result.returncode:
        raise BackendError(command, "tool failed", result.returncode, result.stderr)
    return result


def llvm_version() -> str:
    command = ["llc", "--version"]
    result = run_tool(command)
    for line in result.stdout.splitlines():
        if "LLVM version" in line:
            return line.strip()
    raise BackendError(command, "LLVM version missing from tool output", result.returncode, result.stderr)


def write_text_atomic(text: str, destination: Path) -> None:
    with TemporaryDirectory(prefix=".cminorcc-", dir=destination.parent) as directory:
        temporary = Path(directory) / "output.ll"
        temporary.write_text(text, encoding="utf-8")
        temporary.replace(destination)


def emit_assembly(backend_ir: str, destination: Path) -> None:
    # Staging below the destination directory keeps publication on one filesystem.
    with TemporaryDirectory(prefix=".cminorcc-", dir=destination.parent) as directory:
        temporary = Path(directory).absolute()
        source = temporary / "input.ll"
        assembly = temporary / "output.s"
        source.write_text(backend_ir, encoding="utf-8")
        command = ["llc", *LLC_FLAGS, str(source), "-o", str(assembly)]
        result = run_tool(command)
        try:
            regular = stat.S_ISREG(assembly.lstat().st_mode)
            contents = assembly.read_bytes() if regular else b""
            valid_main = MAIN_LABEL.search(contents) and MAIN_EXPORT.search(contents)
        except OSError as error:
            raise BackendError(command, f"cannot read generated assembly: {error.strerror}",
                               result.returncode, result.stderr) from error
        if not valid_main:
            raise BackendError(command, "invalid assembly output: expected a regular file exporting main",
                               result.returncode, result.stderr)
        # Assemble a disposable object to reject malformed assembly before publication.
        run_tool(["as", "--64", str(assembly), "-o", str(temporary / "verify.o")])
        assembly.replace(destination)
