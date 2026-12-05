"""Verify published CLI and backend error contracts with real and stub tools."""

from contextlib import redirect_stderr
import io
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from compiler import driver, toolchain

ROOT = Path(__file__).resolve().parents[1]
SOURCE = "int main(void) { return 0; }"
SENTINEL = b"old assembly\x00\xff"


class CLIBackendTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name)
        (self.work / "test.cm").write_text(SOURCE)

    def invoke(self, *options, env=None):
        return subprocess.run([sys.executable, str(ROOT / "cminorcc"), *options],
                              cwd=self.work, env=env, capture_output=True, text=True, timeout=5)

    def no_temps(self):
        self.assertEqual(list(self.work.rglob(".cminorcc-*")), [])

    def test_public_cli_actions_and_determinism(self):
        source = "test.cm"
        stages = {
            "--dump-tokens": "int",
            "--dump-ast": "Program",
            "--dump-symbols": "signature=int (void)",
            "--dump-ir": "function #",
            "--emit-backend-ir": 'target triple = "x86_64-pc-linux-gnu"',
        }
        for action, fragment in stages.items():
            with self.subTest(action=action):
                first, second = self.invoke(action, source), self.invoke(action, source)
                self.assertEqual((first.returncode, first.stderr), (0, ""))
                self.assertIn(fragment, first.stdout)
                self.assertEqual(first.stdout, second.stdout)
        check = self.invoke("--check", source)
        self.assertEqual((check.returncode, check.stdout, check.stderr), (0, "", ""))
        emitted = self.invoke("--emit-backend-ir", source, "-o", "only.ll")
        self.assertEqual((emitted.returncode, emitted.stdout, emitted.stderr), (0, "", ""))
        self.assertEqual((self.work / "only.ll").read_text(), self.invoke("--emit-backend-ir", source).stdout)
        self.assertEqual(list(self.work.glob("*.s")), [])
        for action, fragment in (("--help", "--dump-ir"), ("--version", "cminorcc 0.5.0"),
                                 ("--capabilities", toolchain.llvm_version())):
            result = self.invoke(action)
            self.assertEqual((result.returncode, result.stderr), (0, ""))
            self.assertIn(fragment, result.stdout)
        result = self.invoke(source)
        self.assertEqual((result.returncode, result.stdout, result.stderr), (0, "", ""))
        first = (self.work / "test.s").read_bytes()
        self.assertIn(b"main:", first)
        self.assertEqual(self.invoke("--backend=llvm", source, "-o", "other.s").returncode, 0)
        self.assertEqual(first, (self.work / "other.s").read_bytes())
        self.no_temps()

    def test_nonbackend_actions_when_llc_is_missing(self):
        env = dict(os.environ, PATH=str(self.work))
        for mode in ("--check", "--dump-tokens", "--dump-ast", "--dump-symbols", "--dump-ir", "--emit-backend-ir"):
            result = self.invoke(mode, "test.cm", env=env)
            self.assertEqual((result.returncode, result.stderr), (0, ""))
        capabilities = self.invoke("--capabilities", env=env)
        self.assertEqual((capabilities.returncode, capabilities.stdout), (1, ""))
        self.assertIn("llc --version", capabilities.stderr)
        self.assertEqual(list(self.work.glob("*.s")), [])

    def test_backend_failures_preserve_destination(self):
        output = self.work / "out.s"
        output.write_bytes(SENTINEL)
        env = dict(os.environ, PATH=str(self.work))
        missing = self.invoke("test.cm", "-o", "out.s", env=env)
        self.assertEqual((missing.returncode, missing.stdout), (1, ""))
        self.assertIn("[BACKEND_ERROR]", missing.stderr)
        self.assertIn("llc -O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm", missing.stderr)
        self.assertIn("status unavailable", missing.stderr)
        self.assertEqual(output.read_bytes(), SENTINEL)
        self.no_temps()
        env["PATH"] += os.pathsep + os.environ["PATH"]
        stub = self.work / "llc"
        real_llc = shutil.which("llc")
        for body, fragments in (
            ("printf 'backend sentinel\\n' >&2\nexit 7\n", ("exit 7", "backend sentinel")),
            ("exit 0\n", ("exit 0", "cannot read generated assembly")),
            ('printf "junk\\n" > "$6"\n', ("exit 0", "invalid assembly output")),
            ('printf "main:\\nret\\n" > "$6"\n', ("exit 0", "exporting main")),
            ('printf ".globl main\\nmain:\\n.invalid_directive\\n" > "$6"\n', ("as --64", "exit 1", "invalid_directive")),
            ('printf "not valid LLVM\\n" > "$4"\nexec "$REAL_LLC" "$@"\n',
             ("llc -O0", "exit 1", "expected top-level entity")),
        ):
            with self.subTest(body=body):
                stub.write_text("#!/bin/sh\n" + body)
                stub.chmod(0o755)
                result = self.invoke("test.cm", "-o", "out.s", env=dict(env, REAL_LLC=real_llc))
                self.assertEqual((result.returncode, result.stdout), (1, ""))
                self.assertIn("[BACKEND_ERROR]", result.stderr)
                for fragment in fragments:
                    self.assertIn(fragment, result.stderr)
                self.assertEqual(output.read_bytes(), SENTINEL)
                self.no_temps()

    def test_source_file_errors_and_publishing_failure_preserve_destination(self):
        out = self.work / "out.s"
        out.write_bytes(SENTINEL)
        for name, source, category in (
            ("lex.cm", "#include <x>\n", "UNSUPPORTED_PREPROCESSING_DIRECTIVE"),
            ("syntax.cm", "int main(void){return +;}", "SYNTAX_ERROR"),
            ("semantic.cm", "int main(void){return missing;}", "NAME_ERROR"),
            ("missing.cm", None, "IO_ERROR"),
        ):
            with self.subTest(category=category):
                if source is not None:
                    (self.work / name).write_text(source)
                result = self.invoke(name, "-o", "out.s")
                self.assertEqual((result.returncode, result.stdout), (1, ""))
                self.assertIn(f"[{category}]", result.stderr)
                self.assertEqual(out.read_bytes(), SENTINEL)
                self.no_temps()
        (self.work / "directory.s").mkdir()
        result = self.invoke("test.cm", "-o", "directory.s")
        self.assertEqual(result.returncode, 1)
        self.assertIn("[IO_ERROR]", result.stderr)
        self.assertTrue((self.work / "directory.s").is_dir())
        self.no_temps()

    def test_missing_and_unwritable_output_directories(self):
        missing = self.invoke("test.cm", "-o", "absent/out.s")
        self.assertEqual((missing.returncode, missing.stdout), (1, ""))
        self.assertIn("[IO_ERROR]", missing.stderr)
        self.assertFalse((self.work / "absent").exists())
        if os.geteuid() == 0:
            self.skipTest("permission denial requires a non-root user")
        locked = self.work / "locked"
        locked.mkdir()
        out = locked / "out.s"
        out.write_bytes(SENTINEL)
        locked.chmod(0o500)
        try:
            result = self.invoke("test.cm", "-o", "locked/out.s")
            self.assertEqual((result.returncode, result.stdout), (1, ""))
            self.assertIn("[IO_ERROR]", result.stderr)
            self.assertIn("Permission denied", result.stderr)
            self.assertEqual(out.read_bytes(), SENTINEL)
            self.no_temps()
        finally:
            locked.chmod(0o700)

    def test_command_misuse_and_unusual_filenames(self):
        for options in (
            (), ("bad.txt",), ("--backend=qbe", "test.cm"),
            ("--check", "--dump-tokens", "test.cm"), ("--capabilities", "test.cm"),
            ("--dump-ast", "test.cm", "-o", "out.s"), ("test.cm", "again.cm"),
            ("test.cm", "-o", "test.cm"),
        ):
            with self.subTest(options=options):
                result = self.invoke(*options)
                self.assertEqual((result.returncode, result.stdout), (2, ""))
                self.assertIn("[COMMAND_ERROR]", result.stderr)
        name = "with spaces; touch injected $(touch injected).c"
        (self.work / name).write_text(SOURCE)
        self.assertEqual(self.invoke(name).returncode, 0)
        self.assertTrue((self.work / name).with_suffix(".s").is_file())
        self.assertFalse((self.work / "injected").exists())
        self.no_temps()

    def test_source_size_limit(self):
        (self.work / "large.cm").write_bytes(b" " * (driver.MAX_SOURCE_BYTES + 1))
        result = self.invoke("--check", "large.cm")
        self.assertEqual((result.returncode, result.stdout), (1, ""))
        self.assertIn("large.cm:1:1: error [LIMIT_ERROR]", result.stderr)

    def test_nonregular_source_is_rejected_without_blocking(self):
        os.mkfifo(self.work / "pipe.cm")
        (self.work / "pipe.s").write_bytes(SENTINEL)
        result = self.invoke("pipe.cm")
        self.assertEqual((result.returncode, result.stdout), (1, ""))
        self.assertIn("pipe.cm: error [IO_ERROR]: source must be a regular file", result.stderr)
        self.assertEqual((self.work / "pipe.s").read_bytes(), SENTINEL)
        self.no_temps()

    def test_failed_backend_ir_publication_preserves_previous_file(self):
        out = self.work / "out.ll"
        out.write_bytes(SENTINEL)
        stderr = io.StringIO()
        with patch.object(Path, "replace", side_effect=PermissionError("test rename denied")):
            with redirect_stderr(stderr):
                status = driver.main(["--emit-backend-ir", str(self.work / "test.cm"), "-o", str(out)])
        self.assertEqual(status, 1)
        self.assertIn("[IO_ERROR]", stderr.getvalue())
        self.assertEqual(out.read_bytes(), SENTINEL)
        self.no_temps()
