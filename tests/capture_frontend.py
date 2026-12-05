"""Reproduce the checked-in M2 stage examples from the repository root."""

from pathlib import Path

from compiler.ast_nodes import dump_ast
from compiler.diagnostics import SourceError
from compiler.lexer import lex
from compiler.parser import parse
from compiler.tokens import dump_tokens


def main():
    output = Path("evidence/m2")
    example = Path("examples/frontend.cm")
    tokens = lex(example.read_bytes().decode("ascii"), str(example))
    (output / "tokens.txt").write_text(dump_tokens(tokens), encoding="utf-8")
    (output / "ast.txt").write_text(dump_ast(parse(tokens)), encoding="utf-8")

    invalid = Path("examples/invalid-directive.cm")
    try:
        lex(invalid.read_bytes().decode("ascii"), str(invalid))
    except SourceError as error:
        if error.diagnostics[0].code != "UNSUPPORTED_PREPROCESSING_DIRECTIVE":
            raise
        (output / "diagnostic.txt").write_text(f"{error}\n", encoding="utf-8")
    else:
        raise AssertionError("diagnostic example unexpectedly passed")


if __name__ == "__main__":
    main()
