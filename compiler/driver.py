"""Command-line entry point for the implemented compiler actions."""

import argparse
from pathlib import Path
import sys

from .diagnostics import SourceError
from .lexer import lex
from .parser import parse
from .semantics import analyze
from .symbols import dump_symbols


class CommandLine(argparse.ArgumentParser):
    def error(self, message):
        self.exit(2, f"{self.prog}: error [COMMAND_ERROR]: {message}\n")


def main(argv=None) -> int:
    cli = CommandLine(prog="cminorcc", allow_abbrev=False,
                      description="Check a C Minor translation unit or inspect its symbols.")
    mode = cli.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="validate source through semantic analysis")
    mode.add_argument("--dump-symbols", action="store_true", help="print scopes, declarations and references")
    cli.add_argument("source", help="input .cm or .c file")
    args = cli.parse_args(argv)

    path = Path(args.source)
    if path.suffix not in {".cm", ".c"}:
        cli.error("source extension must be .cm or .c")
    try:
        # Read raw bytes first to retain CRLF and report invalid bytes at their source location.
        source = path.read_bytes().decode("utf-8", errors="surrogateescape")
    except OSError as error:
        print(f"{args.source}: error [IO_ERROR]: {error.strerror}", file=sys.stderr)
        return 1
    try:
        model = analyze(parse(lex(source, args.source)))
        if args.dump_symbols:
            sys.stdout.write(dump_symbols(model))
    except SourceError as error:
        print(error, file=sys.stderr)
        return 1
    return 0
