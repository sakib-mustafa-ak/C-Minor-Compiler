"""Stage the allowlisted C17-only submission bundle and optional ZIP archive."""

import argparse
import hashlib
from pathlib import Path
import shutil
import zipfile

C_ROOT = Path(__file__).resolve().parents[1]

CORE = """
Makefile README.md
include/arena.h include/ast.h include/common.h include/diagnostics.h include/driver.h
include/ir.h include/ir_generator.h include/ir_validator.h include/lexer.h
include/llvm_backend.h include/parser.h include/semantics.h include/source.h
include/strbuf.h include/symbols.h include/tokens.h include/toolchain.h
src/arena.c src/ast.c src/diagnostics.c src/driver.c src/ir.c src/ir_generator.c
src/ir_validator.c src/lexer.c src/llvm_backend.c src/main.c src/parser.c
src/semantics.c src/source.c src/strbuf.c src/studio_bridge.c src/symbols.c
src/tokens.c src/toolchain.c
examples/arithmetic.cm examples/frontend.cm examples/invalid-directive.cm
examples/invalid-forward-call.cm examples/shadowing.cm examples/showcase.cm
scripts/audit_ledger.py scripts/capture_showcase.py scripts/clean_verify.py
scripts/stage_release.py scripts/without_network.py
tests/foundation/test_foundation.c tests/lexer/test_lexer.c
tests/parser/test_parser.c tests/semantics/test_semantics.c
tests/ir/test_ir.c tests/backend/test_backend.c
tests/cli/test_cli.c tests/stress/test_stress.c
tests/acceptance/run_acceptance.py tests/robustness/run_robustness.py
tests/differential/run_differential.py
""".split()

DOCUMENTS = """
docs/AI_ASSISTANCE.md docs/ARCHITECTURE.md docs/CLI.md docs/DEPENDENCIES.md
docs/DEVELOPER_REPORT.md docs/FINAL_HANDOVER.md docs/INTERFACE_CONTRACT.md
docs/IR_REFERENCE.md docs/KNOWN_LIMITATIONS.md docs/LANGUAGE.md
docs/LLVM_LOWERING.md docs/MEMORY_OWNERSHIP.md docs/REPRODUCIBILITY.md
docs/STUDENT_REVIEW_CHECKLIST.md docs/STUDIO.md docs/SUBMISSION_MANIFEST.md
docs/TESTING.md docs/TEST_PLAN.md docs/TRACEABILITY.csv docs/USER_GUIDE.md
docs/VIVA_PREPARATION.md
presentation/SHOWCASE_CONTENT.md
""".split()

EVIDENCE = {
    "migration": "MILESTONE_REPORTS.md",
    "showcase": "ast.txt backend.ll diagnostics.txt executable executable-inspection.txt "
                "execution-result.txt output.o output.s reproduction-commands.txt "
                "source.cm student-ir.txt symbols.txt tokens.txt",
    "studio": "core-regression.txt integration.txt offline-pipeline.txt",
    "verification": "acceptance.json boundary.txt clean-copy.txt determinism.txt "
                    "differential.json robustness.json sanitizer.txt",
}

STUDIO = """
studio/__init__.py studio/pipeline.py studio/runner.py studio/server.py
studio/test_studio.py studio/trusted-examples.json
studio/examples/evaluation-order.cm studio/examples/factorial.cm
studio/examples/loops.cm studio/examples/mutual-recursion.cm
studio/examples/short-circuit.cm
studio/static/index.html studio/static/studio.css studio/static/studio.js
""".split()

FORBIDDEN_PARTS = {".git", "build", "Python", "__pycache__"}
FORBIDDEN_NAMES = {"SRS.txt", "C_Minor_Compiler_SRS_v1_0.pdf", ".env"}


def _is_forbidden(rel_path: str) -> bool:
    p = Path(rel_path)
    if any(part in FORBIDDEN_PARTS for part in p.parts):
        return True
    if p.name in FORBIDDEN_NAMES or p.suffix in {".pdf", ".pyc", ".pyo", ".key", ".pem"}:
        return True
    if "credential" in p.name.lower() or "secret" in p.name.lower():
        return True
    return False


def inventory(source_only: bool = False) -> list[str]:
    paths = list(CORE)
    if not source_only:
        paths += DOCUMENTS + STUDIO
        paths += [f"evidence/{stage}/{name}" for stage, names in EVIDENCE.items() for name in names.split()]
    for name in paths:
        if _is_forbidden(name):
            raise ValueError(f"forbidden path in inventory: {name}")
    return sorted(paths)


def copy_release(destination: Path, *, source_only: bool = False) -> list[str]:
    paths = inventory(source_only)
    for name in paths:
        source = C_ROOT / name
        if not source.is_file() or source.is_symlink() or not source.resolve().is_relative_to(C_ROOT.resolve()):
            raise OSError(f"not an eligible release file: {name}")
    destination.mkdir(parents=True, exist_ok=False)
    for name in paths:
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(C_ROOT / name, target)
    if not source_only:
        hashes = [f"{hashlib.sha256((destination / name).read_bytes()).hexdigest()}  {name}"
                  for name in paths]
        (destination / "SHA256SUMS").write_text("\n".join(hashes) + "\n", encoding="utf-8")
    return paths


def write_zip_from_staging(staging: Path, zip_path: Path, paths: list[str], include_sums: bool = True) -> None:
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    all_files = sorted(paths + (["SHA256SUMS"] if include_sums else []))
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for rel in all_files:
            src = staging / rel
            zf.write(src, arcname=rel)
    digest = hashlib.sha256(zip_path.read_bytes()).hexdigest()
    sha_sidecar = Path(str(zip_path) + ".sha256")
    sha_sidecar.write_text(f"{digest}  {zip_path.name}\n", encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="New staging directory to create")
    parser.add_argument("--zip", type=Path, dest="zip_path", help="Optional ZIP archive path to build")
    parser.add_argument("--source-only", action="store_true", help="Stage only core source/test files")
    args = parser.parse_args()

    paths = copy_release(args.destination, source_only=args.source_only)
    print(f"Staged {len(paths)} allowlisted files{' and SHA256SUMS' if not args.source_only else ''} at {args.destination}")
    if args.zip_path is not None:
        write_zip_from_staging(args.destination, args.zip_path, paths, include_sums=not args.source_only)
        zip_bytes = args.zip_path.stat().st_size
        zip_sha = hashlib.sha256(args.zip_path.read_bytes()).hexdigest()
        print(f"Created {args.zip_path} ({zip_bytes} bytes, sha256={zip_sha})")


if __name__ == "__main__":
    main()
