"""Studio-only tests for C17 compiler integration, separate from compulsory verification."""

import ast
from http.client import HTTPConnection
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from threading import Thread
import unittest
from unittest.mock import patch

from .pipeline import CMINORCC_BIN, INSPECT_BIN, ROOT, compile_source, examples
from .server import SOURCE_LIMIT, create_server


class IsolationTests(unittest.TestCase):
    def test_zero_python_compiler_imports(self):
        loaded_compiler_modules = [
            name for name in sys.modules
            if name == "compiler" or name.startswith("compiler.")
        ]
        self.assertEqual(loaded_compiler_modules, [])

        for py_file in (ROOT / "studio").glob("*.py"):
            tree = ast.parse(py_file.read_text(encoding="utf-8"), filename=str(py_file))
            for node in ast.walk(tree):
                if isinstance(node, ast.Import):
                    for alias in node.names:
                        self.assertFalse(
                            alias.name == "compiler" or alias.name.startswith("compiler."),
                            f"{py_file.name} imports {alias.name}",
                        )
                elif isinstance(node, ast.ImportFrom) and node.module:
                    self.assertFalse(
                        node.module == "compiler" or node.module.startswith("compiler."),
                        f"{py_file.name} imports from {node.module}",
                    )

    def test_binaries_exist(self):
        self.assertTrue(CMINORCC_BIN.is_file(), f"Missing {CMINORCC_BIN}")
        self.assertTrue(INSPECT_BIN.is_file(), f"Missing {INSPECT_BIN}")


class PipelineTests(unittest.TestCase):
    def test_trusted_examples_require_matching_bundled_digests(self):
        with TemporaryDirectory() as directory:
            manifest = Path(directory) / "trusted.json"
            manifest.write_text('{"showcase": "different"}', encoding="utf-8")
            with patch("studio.pipeline.TRUSTED_MANIFEST", manifest):
                self.assertFalse(examples()["showcase"]["runnable"])

    def test_all_examples_and_failed_stage(self):
        for entry in examples().values():
            events = []
            with self.subTest(example=entry["id"]):
                compile_source(
                    entry["source"],
                    entry["filename"],
                    "run" if entry["runnable"] else "compile",
                    events.append,
                )
                if entry["runnable"]:
                    self.assertEqual(
                        (events[-1]["stage"], events[-1]["status"], events[-1]["data"]["exit"]),
                        ("execute", "passed", 0),
                    )
                else:
                    expected = {"semantic-error": "semantic", "lexical-error": "lex"}[entry["id"]]
                    self.assertEqual((events[-1]["stage"], events[-1]["status"]), (expected, "failed"))
                    self.assertNotIn(
                        "passed",
                        [event["status"] for event in events if event.get("stage") == "assembly"],
                    )
                    self.assertIn("span", events[-1]["diagnostics"][0])
                    if expected == "semantic":
                        passed_stages = {e["stage"] for e in events if e.get("status") == "passed"}
                        self.assertEqual(passed_stages, {"lex", "parse"})

    def test_structured_outputs_match_cli(self):
        entry = examples()["showcase"]
        events = []
        compile_source(entry["source"], entry["filename"], "compile", events.append)
        outputs = {event["stage"]: event["data"] for event in events if event.get("status") == "passed"}
        self.assertEqual(outputs["parse"][0]["kind"], "Program")
        self.assertTrue(any(s["name"] == "fact" for s in outputs["semantic"]["symbols"]))
        for function in outputs["ir"]["functions"]:
            labels = {block["label"] for block in function["blocks"]}
            self.assertIn(function["entry"], labels)
            for edge in function["edges"]:
                self.assertLessEqual({edge["from"], edge["to"]}, labels)
        self.assertIn("False", {edge["label"] for f in outputs["ir"]["functions"] for edge in f["edges"]})

        with TemporaryDirectory() as directory:
            assembly = Path(directory) / "output.s"
            compile_command = [str(CMINORCC_BIN), "examples/showcase.cm", "-o", str(assembly)]
            subprocess.run(compile_command, cwd=ROOT, check=True, timeout=10)
            self.assertEqual(outputs["assembly"], assembly.read_text(encoding="utf-8"))

        for flag, expected in (
            ("--dump-ir", outputs["ir"]["text"]),
            ("--emit-backend-ir", outputs["llvm"]),
        ):
            actual = subprocess.check_output(
                [str(CMINORCC_BIN), flag, "examples/showcase.cm"],
                cwd=ROOT,
                text=True,
                timeout=10,
            )
            self.assertEqual(expected, actual)


class HTTPTests(unittest.TestCase):
    def setUp(self):
        self.server = create_server(0)
        self.worker = Thread(target=self.server.serve_forever, daemon=True)
        self.worker.start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.worker.join)
        self.addCleanup(self.server.shutdown)
        self.example = self.server.examples["arithmetic"]

    def request(self, method, path, payload=None, headers=None):
        connection = HTTPConnection("127.0.0.1", self.server.server_port, timeout=15)
        try:
            connection.request(
                method,
                path,
                json.dumps(payload) if payload is not None else None,
                headers or {"Content-Type": "application/json"},
            )
            response = connection.getresponse()
            return response.status, response.read().decode("utf-8")
        finally:
            connection.close()

    def test_routes_and_report(self):
        status, html = self.request("GET", "/")
        self.assertEqual(status, 200)
        self.assertIn("CMinor Studio", html)
        self.assertIn("100% C17", html)

        for path in ("/studio.css", "/studio.js", "/api/workspace", "/docs/architecture", "/docs/contract"):
            self.assertEqual(self.request("GET", path)[0], 200)

        workspace = json.loads(self.request("GET", "/api/workspace")[1])
        self.assertIn("2.0.0-c17", workspace["compiler"])
        self.assertEqual(workspace["target"], "x86_64-pc-linux-gnu")

        status, body = self.request("GET", "/api/verification")
        self.assertEqual(status, 200)
        report = json.loads(body)
        self.assertEqual(report["acceptance"]["passed"], report["acceptance"]["total"])
        self.assertEqual(report["acceptance"]["total"], 118)
        self.assertEqual(report["robustness"]["total"], 163)
        self.assertEqual(report["robustness"]["failures"], 0)
        self.assertIn("evidence/verification/acceptance.json", report["evidence"])
        self.assertTrue(report["open"])

        self.assertEqual(self.request("GET", "/docs/../SRS.txt")[0], 404)
        missing_doc_status, _ = self.request("GET", "/docs/guide")
        self.assertIn(missing_doc_status, (200, 404))

    def test_request_guardrails(self):
        payload = {"action": "run", "source": self.example["source"], "example": self.example["id"]}
        self.assertEqual(
            self.request(
                "POST",
                "/api/compile",
                payload,
                {"Content-Type": "application/json", "Origin": "https://elsewhere.invalid"},
            )[0],
            403,
        )
        self.assertEqual(
            self.request(
                "POST",
                "/api/compile",
                payload,
                {"Content-Type": "application/json", "Host": "elsewhere.invalid"},
            )[0],
            403,
        )
        self.assertEqual(
            self.request("POST", "/api/compile", payload, {"Content-Type": "text/plain"})[0],
            415,
        )
        self.assertEqual(
            self.request("POST", "/api/compile", dict(payload, source="x" * (SOURCE_LIMIT + 1)))[0],
            413,
        )
        self.assertEqual(
            self.request("POST", "/api/compile", dict(payload, source=payload["source"] + " "))[0],
            403,
        )
        self.assertEqual(
            self.request("POST", "/api/compile", dict(payload, example="unknown"))[0],
            403,
        )
        with self.server.compile_lock:
            self.assertEqual(self.request("POST", "/api/compile", payload)[0], 409)

    def test_check_compile_and_run_stream(self):
        for action, stage in (("check", "semantic"), ("compile", "assembly"), ("run", "execute")):
            with self.subTest(action=action):
                status, body = self.request(
                    "POST",
                    "/api/compile",
                    {"action": action, "source": self.example["source"], "example": self.example["id"]},
                )
                self.assertEqual(status, 200)
                events = [json.loads(line) for line in body.splitlines()]
                self.assertEqual(events[-1], {"done": True})
                self.assertEqual((events[-2]["stage"], events[-2]["status"]), (stage, "passed"))
                if action == "check":
                    self.assertNotIn({"stage": "assembly", "status": "running"}, events)
                if action == "run":
                    self.assertEqual(events[-2]["data"]["exit"], 0)


if __name__ == "__main__":
    unittest.main()
