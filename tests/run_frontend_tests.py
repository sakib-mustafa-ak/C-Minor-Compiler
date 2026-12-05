"""Run both front-end test modules and count distinct source texts exercised."""

import sys
import unittest
from unittest.mock import patch

from compiler.lexer import lex
from tests import test_frontend, test_m2_audit


def main():
    sources = set()

    def count_source(source, *args, **kwargs):
        sources.add(source)
        return lex(source, *args, **kwargs)

    loader = unittest.TestLoader()
    suite = unittest.TestSuite(loader.loadTestsFromModule(module)
                              for module in (test_frontend, test_m2_audit))
    with patch.object(test_frontend, "lex", count_source), patch.object(test_m2_audit, "lex", count_source):
        result = unittest.TextTestRunner(verbosity=2).run(suite)
    print(f"Distinct source inputs across both test modules: {len(sources)}")
    fixture = test_frontend.capacity_source()
    print(f"Capacity fixture: {len(fixture.encode('ascii'))} bytes, {len(lex(fixture)) - 1} non-EOF tokens,"
          f" {max(map(len, fixture.splitlines()))} characters on the longest line")
    return int(not result.wasSuccessful())


if __name__ == "__main__":
    sys.exit(main())
