"""Command-line entry point for the C Minor compiler."""

import argparse
import errno
import os
from os.path import realpath
from pathlib import Path
import stat
import sys

from .ast_nodes import dump_ast
from .diagnostics import SourceError
from .ir import dump_ir
from .ir_generator import generate_ir
from .ir_validator import IRValidationError, validate_ir
from .lexer import lex
from .llvm_backend import TARGET, emit_llvm
from .parser import MAX_NESTING, parse
from .semantics import analyze
from .symbols import dump_symbols
from .tokens import dump_tokens
from .toolchain import BackendError, TOOL_TIMEOUT, emit_assembly, llvm_version, write_text_atomic

MAX_SOURCE_BYTES = 1024 * 1024
VERSION = "cminorcc 0.5.0 (C Minor SRS 1.0)"
METADATA_ACTIONS = {"help", "version", "capabilities"}


class CommandLine(argparse.ArgumentParser):
    def error(self, message):
        self.exit(2, f"{self.prog}: error [COMMAND_ERROR]: {message}\n")


def command_line():
    cli = CommandLine(prog="cminorcc", allow_abbrev=False, add_help=False,
                      description="Compile C Minor source to GNU x86-64 assembly.")
    modes = cli.add_mutually_exclusive_group()
    for option, help_text in (
        ("check", "validate through semantic analysis"),
        ("dump-tokens", "print tokens and source spans"),
        ("dump-ast", "print the parsed syntax tree"),
        ("dump-symbols", "print scopes, declarations and references"),
        ("dump-ir", "print validated student three-address IR"),
        ("emit-backend-ir", "emit textual LLVM IR"),
        ("capabilities", "report supported language and backend"),
        ("help", "show this help message"),
        ("version", "print the compiler version"),
    ):
        flags = ("-h", "--help") if option == "help" else (f"--{option}",)
        modes.add_argument(*flags, action="store_const", const=option, dest="action", help=help_text)
    cli.add_argument("--backend", choices=["llvm"], help="select the LLVM backend (default)")
    cli.add_argument("-o", metavar="PATH", help="write assembly or emitted LLVM IR to PATH")
    cli.add_argument("source", nargs="?", help="input .cm or .c file")
    return cli


def capabilities() -> str:
    installed = llvm_version()
    return "\n".join((
        "Language: course C Minor, SRS 1.0",
        f"Target: {TARGET}, System V AMD64 ABI, ELF",
        f"Backend: llvm (llc), {installed}",
        "Input: one self-contained .cm or .c file; ASCII source; LF or CRLF",
        "Supported: signed 32-bit int, void functions, decimal literals 0..2147483647,",
        "  locals and nested scopes, prototypes, direct calls and recursion,",
        "  assignment, arithmetic, comparisons, short-circuit logic, blocks,",
        "  if/else, while, for, break, continue and return",
        "Excluded: preprocessing (disabled), source splicing, nondecimal/quoted literals,",
        "  other scalar types, arrays, pointers, aggregates, globals, external functions,",
        "  variadics, casts, bitwise/shift/compound assignment operators and advanced statements",
        f"Limits: {MAX_SOURCE_BYTES} source bytes, {MAX_NESTING} active parser nesting levels,",
        f"  six int parameters per function, {TOOL_TIMEOUT}-second timeout per external tool.",
        "  No separate token, function-count, local-count or line-length caps within the source limit.",
        "Optional extensions: none",
    ))


def execute(action: str, source_path: Path, display_path: str, destination: Path | None) -> int:
    # Nonblocking open lets us diagnose FIFOs without waiting for a writer.
    descriptor = os.open(source_path, os.O_RDONLY | os.O_NONBLOCK)
    with os.fdopen(descriptor, "rb") as stream:
        if not stat.S_ISREG(os.fstat(stream.fileno()).st_mode):
            raise OSError(errno.EINVAL, "source must be a regular file", display_path)
        data = stream.read(MAX_SOURCE_BYTES + 1)
    if len(data) > MAX_SOURCE_BYTES:
        print(f"{display_path}:1:1: error [LIMIT_ERROR]: source exceeds {MAX_SOURCE_BYTES} bytes", file=sys.stderr)
        return 1
    tokens = lex(data.decode("utf-8", errors="surrogateescape"), display_path)
    if action == "dump-tokens":
        sys.stdout.write(dump_tokens(tokens))
        return 0
    program = parse(tokens)
    if action == "dump-ast":
        sys.stdout.write(dump_ast(program))
        return 0
    model = analyze(program)
    if action == "check":
        return 0
    if action == "dump-symbols":
        sys.stdout.write(dump_symbols(model))
        return 0
    module = generate_ir(model)
    validate_ir(module)
    if action == "dump-ir":
        sys.stdout.write(dump_ir(module))
        return 0
    backend_ir = emit_llvm(module)
    if action == "emit-backend-ir":
        if destination is None:
            sys.stdout.write(backend_ir)
        else:
            write_text_atomic(backend_ir, destination)
    else:
        emit_assembly(backend_ir, destination)
    return 0


def main(argv=None) -> int:
    cli = command_line()
    args = cli.parse_args(argv)
    action = args.action or "compile"
    try:
        if action in METADATA_ACTIONS:
            if args.source is not None or args.o is not None or args.backend is not None:
                cli.error(f"--{action} does not take a source, output path or backend selector")
            if action == "help":
                cli.print_help()
            else:
                print(VERSION if action == "version" else capabilities())
            return 0
        if args.source is None:
            cli.error("one .cm or .c source file is required")
        source = Path(args.source)
        if source.suffix not in {".cm", ".c"}:
            cli.error("source extension must be .cm or .c")
        if args.o is not None and action not in {"compile", "emit-backend-ir"}:
            cli.error("-o is only valid for assembly or backend IR emission")
        destination = Path(args.o) if args.o is not None else None
        if action == "compile" and destination is None:
            destination = source.with_suffix(".s")
        if destination is not None and realpath(source) == realpath(destination):
            cli.error("output path must differ from the source file")
        return execute(action, source, args.source, destination)
    except SourceError as error:
        print(error, file=sys.stderr)
    except BackendError as error:
        print(f"cminorcc: error [BACKEND_ERROR]: {error}", file=sys.stderr)
    except IRValidationError as error:
        print(f"cminorcc: error [INTERNAL_ERROR]: {error}", file=sys.stderr)
    except OSError as error:
        path = error.filename or args.source or "cminorcc"
        print(f"{path}: error [IO_ERROR]: {error.strerror or str(error)}", file=sys.stderr)
    except MemoryError:
        print("cminorcc: error [LIMIT_ERROR]: available memory exhausted", file=sys.stderr)
    return 1
