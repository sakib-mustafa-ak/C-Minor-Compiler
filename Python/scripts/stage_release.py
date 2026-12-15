"""Copy the explicit release inventory into a fresh staging directory."""

import argparse
import hashlib
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]
CORE = """
AGENTS.md Makefile README.md cminorcc
compiler/__init__.py compiler/ast_nodes.py compiler/diagnostics.py compiler/driver.py
compiler/ir.py compiler/ir_generator.py compiler/ir_validator.py compiler/lexer.py
compiler/llvm_backend.py compiler/parser.py compiler/semantics.py compiler/symbols.py
compiler/tokens.py compiler/toolchain.py
examples/arithmetic.cm examples/frontend.cm examples/invalid-directive.cm
examples/invalid-forward-call.cm examples/shadowing.cm examples/showcase.cm
scripts/audit_ledger.py scripts/showcase.sh scripts/stage_release.py scripts/without_network.py scripts/clean_verify.py
tests/__init__.py tests/capture_frontend.py tests/capture_ir.py tests/capture_native.py
tests/capture_semantics.py tests/ir_evaluator.py tests/robustness.py tests/run_frontend_tests.py
tests/test_acceptance.py tests/test_cli_backend.py tests/test_frontend.py tests/test_ir.py
tests/test_m2_audit.py tests/test_native.py tests/test_semantics.py
""".split()
DOCUMENTS = """
docs/AI_ASSISTANCE.md docs/CLI.md docs/DEPENDENCIES.md docs/DEVELOPER_REPORT.md
docs/IR_REFERENCE.md docs/KNOWN_LIMITATIONS.md docs/LANGUAGE.md docs/LLVM_LOWERING.md
docs/M2_REVIEW.md docs/M3_REVIEW.md docs/M4_REVIEW.md docs/M5_REVIEW.md docs/M6_REVIEW.md
docs/PROJECT_STATUS.md docs/REPRODUCIBILITY.md docs/SHOWCASE.md docs/SUBMISSION_MANIFEST.md
docs/TESTING.md docs/USER_GUIDE.md docs/architecture.md docs/implementation-plan.md
docs/studio-design.md docs/traceability.csv docs/STUDIO.md docs/M7_REVIEW.md
docs/STUDENT_REVIEW_CHECKLIST.md docs/VIVA_PREPARATION.md
presentation/SHOWCASE_CONTENT.md
""".split()
EVIDENCE = {
    "environment": "smoke smoke-result.txt smoke.ll smoke.o smoke.s toolchain.txt",
    "m2": "ast.txt audit.json diagnostic.txt environment.txt tests.txt tokens.txt",
    "m3": "cli.txt diagnostic.txt frontend-regression.txt semantic-cases.json suite.txt symbols.txt",
    "m4": "cases.json diagnostic.txt frontend-regression.txt frontend.ir.txt shadowing.ir.txt showcase.ir.txt suite.txt verification.txt",
    "m5": "arithmetic.txt boundary.txt determinism.txt environment.txt frontend-regression.txt native-cases.json suite.txt",
    "m6": "acceptance.json robustness.json clean-copy.txt",
    "studio": "browser.txt core-regression.txt integration.txt offline-pipeline.txt",
    "showcase": "source.cm tokens.txt ast.txt symbols.txt student-ir.txt backend.ll output.s output.o "
                "executable execution-result.txt executable-inspection.txt diagnostics.txt reproduction-commands.txt",
}


STUDIO = """
studio/__init__.py studio/browser_check.cjs studio/pipeline.py studio/runner.py
studio/server.py studio/test_studio.py studio/trusted-examples.json
studio/examples/evaluation-order.cm studio/examples/factorial.cm studio/examples/loops.cm
studio/examples/mutual-recursion.cm studio/examples/short-circuit.cm
studio/static/index.html studio/static/studio.css studio/static/studio.js
""".split()
SCREENSHOTS = """
studio-diagnostics-1366.png studio-projector-1920.png studio-student-ir-1366.png
studio-verification-1366.png studio-workspace-1366.png
""".split()


def inventory(source_only):
    paths = list(CORE)
    if not source_only:
        paths += DOCUMENTS + STUDIO
        paths += [f"presentation/assets/{name}" for name in SCREENSHOTS]
        paths += [f"evidence/studio/{name}" for name in SCREENSHOTS]
        paths += [f"evidence/{stage}/{name}" for stage, names in EVIDENCE.items() for name in names.split()]
    return sorted(paths)


def copy_release(destination: Path, *, source_only=False) -> list[str]:
    paths = inventory(source_only)
    for name in paths:
        source = ROOT / name
        if not source.is_file() or source.is_symlink() or not source.resolve().is_relative_to(ROOT):
            raise OSError(f"not an eligible release file: {name}")
    destination.mkdir(parents=True, exist_ok=False)
    for name in paths:
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / name, target)
    if not source_only:
        hashes = [f"{hashlib.sha256((destination / name).read_bytes()).hexdigest()}  {name}"
                  for name in paths]
        (destination / "SHA256SUMS").write_text("\n".join(hashes) + "\n")
    return paths


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    count = len(copy_release(args.destination))
    print(f"Staged {count} allowlisted files and SHA256SUMS at {args.destination}")
