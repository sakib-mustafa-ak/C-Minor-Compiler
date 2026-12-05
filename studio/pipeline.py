"""Optional adapters from compiler data structures to Studio events."""

from collections import defaultdict
from dataclasses import asdict, fields
import hashlib
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from compiler import ast_nodes, ir
from compiler.diagnostics import SourceError
from compiler.ir_generator import generate_ir
from compiler.ir_validator import validate_ir
from compiler.lexer import lex
from compiler.llvm_backend import emit_llvm
from compiler.parser import parse
from compiler.semantics import analyze
from compiler.toolchain import BackendError, emit_assembly, run_tool

ROOT = Path(__file__).resolve().parents[1]
STAGES = ("lex", "parse", "semantic", "ir", "llvm", "assembly", "link", "execute")
TRUSTED_MANIFEST = Path(__file__).with_name("trusted-examples.json")


def examples():
    menu = (
        ("showcase", "Complete showcase", "examples/showcase.cm", True),
        ("arithmetic", "Arithmetic & precedence", "examples/arithmetic.cm", True),
        ("factorial", "Factorial recursion", "studio/examples/factorial.cm", True),
        ("calls", "Direct calls", "examples/frontend.cm", True),
        ("loops", "Loops & jumps", "studio/examples/loops.cm", True),
        ("shadowing", "Variable shadowing", "examples/shadowing.cm", True),
        ("short-circuit", "Short-circuit logic", "studio/examples/short-circuit.cm", True),
        ("evaluation-order", "Evaluation order", "studio/examples/evaluation-order.cm", True),
        ("mutual-recursion", "Mutual recursion", "studio/examples/mutual-recursion.cm", True),
        ("semantic-error", "Undeclared function", "examples/invalid-forward-call.cm", False),
        ("lexical-error", "Unsupported directive", "examples/invalid-directive.cm", False),
    )
    digests = json.loads(TRUSTED_MANIFEST.read_text(encoding="ascii"))
    entries = {}
    for key, label, path, runnable in menu:
        raw = (ROOT / path).read_bytes()
        trusted = runnable and hashlib.sha256(raw).hexdigest() == digests.get(key)
        entries[key] = {"id": key, "label": label, "filename": Path(path).name,
                        "source": raw.decode("ascii").replace("\r\n", "\n"), "runnable": trusted}
    return entries


def ast_view(program):
    """Use a flat node index so long expression chains never recurse in JSON."""
    nodes = []
    pending = [(program, "")]
    while pending:
        node, role = pending.pop()
        index = len(nodes)
        if role:
            parent, label = role
            nodes[parent]["children"].append(index)
        else:
            label = ""
        children, attributes = [], {}
        for field in fields(node):
            if field.name == "span":
                continue
            value = getattr(node, field.name)
            if isinstance(value, ast_nodes.Node):
                children.append((value, (index, field.name)))
            elif isinstance(value, tuple):
                children.extend((item, (index, field.name)) for item in value)
            else:
                attributes[field.name] = value
        nodes.append({"kind": type(node).__name__, "role": label, "span": asdict(node.span),
                      "attributes": attributes, "children": []})
        pending.extend(reversed(children))
    return nodes


def symbols_view(model):
    refs = defaultdict(list)
    for ref in model.references.values():
        refs[ref.symbol.identity].append({"role": ref.role, "scope": ref.scope.identity,
                                          "span": asdict(ref.name.span)})
    return {
        "scopes": [{"id": s.identity, "kind": s.kind, "parent": s.parent.identity if s.parent else None,
                    "span": asdict(s.span)} for s in model.scopes],
        "symbols": [{"id": s.identity, "name": s.name, "kind": s.kind, "type": s.declared_type,
                     "signature": str(s.signature) if s.signature else "", "scope": s.scope.identity,
                     "span": asdict(s.span), "declarations": [asdict(d.name.span) for d in s.declarations],
                     "references": sorted(refs[s.identity], key=lambda r: r["span"]["start"]["offset"])}
                    for s in model.symbols],
    }


def ir_view(module):
    functions = []
    for fn in module.functions:
        blocks, edges = [], []
        for block in fn.blocks:
            blocks.append({"label": block.label, "lines": [
                ir.instruction_text(ins) for ins in (*block.instructions, block.terminator)]})
            term = block.terminator
            labels = ("True", "False") if isinstance(term, ir.Branch) else ("Jump",)
            edges.extend({"from": block.label, "to": to, "label": label}
                         for label, to in zip(labels, ir.successors(term)))
        functions.append({"id": fn.identity, "name": fn.name, "entry": fn.entry,
                          "blocks": blocks, "edges": edges})
    return {"text": ir.dump_ir(module), "functions": functions}


def compile_source(source, filename, action, emit):
    """Run the same stages as cminorcc, publishing structured inspection data."""
    last = {"check": 2, "compile": 5, "run": 7}[action]
    for index, stage in enumerate(STAGES):
        emit({"stage": stage, "status": "not-started" if index <= last else "not-applicable"})
    current = "lex"

    def running(stage):
        nonlocal current
        current = stage
        emit({"stage": stage, "status": "running"})

    def passed(data=None):
        emit({"stage": current, "status": "passed", "data": data})

    try:
        running("lex")
        tokens = lex(source, filename)
        passed([asdict(token) for token in tokens])
        running("parse")
        tree = parse(tokens)
        passed(ast_view(tree))
        running("semantic")
        model = analyze(tree)
        passed(symbols_view(model))
        if action == "check":
            return
        running("ir")
        module = generate_ir(model)
        validate_ir(module)
        passed(ir_view(module))
        running("llvm")
        llvm = emit_llvm(module)
        passed(llvm)
        with TemporaryDirectory(prefix="cminor-studio-") as directory:
            workspace = Path(directory)
            assembly = workspace / "output.s"
            running("assembly")
            emit_assembly(llvm, assembly)
            passed(assembly.read_text(encoding="utf-8"))
            if action != "run":
                return
            running("link")
            obj = workspace / "output.o"
            executable = workspace / "example"
            for command in (["gcc", "-c", str(assembly), "-o", str(obj)],
                            ["gcc", "-no-pie", str(obj), "-o", str(executable)]):
                emit({"command": command})
                result = run_tool(command)
                emit({"stdout": result.stdout, "stderr": result.stderr, "exit": result.returncode})
            passed({"artifacts": {"output.s": assembly.stat().st_size,
                                  "output.o": obj.stat().st_size, "example": executable.stat().st_size}})
            running("execute")
            command = [sys.executable, str(ROOT / "studio" / "runner.py"), str(executable)]
            emit({"command": command})
            result = subprocess.run(command, cwd=workspace, capture_output=True,
                                    text=True, errors="replace", timeout=3, check=False,
                                    env={"PATH": "/usr/bin:/bin", "LC_ALL": "C"})
            details = {"stdout": result.stdout, "stderr": result.stderr, "exit": result.returncode}
            emit(details)
            emit({"stage": current, "status": "passed" if result.returncode == 0 else "failed",
                  "data": details})
    except SourceError as error:
        emit({"stage": current, "status": "failed", "diagnostics": [asdict(d) for d in error.diagnostics]})
    except (BackendError, OSError, subprocess.TimeoutExpired) as error:
        category = ("BACKEND_ERROR" if isinstance(error, BackendError)
                    else "EXECUTION_TIMEOUT" if isinstance(error, subprocess.TimeoutExpired)
                    else "IO_ERROR")
        emit({"stage": current, "status": "failed", "diagnostics": [
            {"code": category, "severity": "error", "message": str(error)}]})
