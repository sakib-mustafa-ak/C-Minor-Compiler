# CMinor Studio (C17 Integration)

CMinor Studio is an optional local compiler explorer for the C17 compiler. Start it from the repository root:

```sh
make studio
```

Open `http://127.0.0.1:8765/` in a browser (or `python3 -m studio.server --port 8766` inside `C/` if port `8765` is busy). Stop the server with `Ctrl+C`.

## Architecture: Zero Python Compiler Logic

- **Compulsory Compiler (100% C17):** `C/build/cminorcc` and `C/build/cminor-studio-inspect` (`C/src/studio_bridge.c`) perform all lexing, parsing, semantic analysis, student IR generation/validation, LLVM IR emission, assembly generation, and diagnostic formatting in pure C17.
- **Optional Browser Adapter (Python stdlib):** `C/studio/server.py` and `C/studio/pipeline.py` serve static HTML/CSS/JS (`C/studio/static/`) on `127.0.0.1` and invoke the two compiled C binaries via `subprocess.run` with explicit argument lists. `C/studio/test_studio.py` asserts zero imports of `compiler` or `compiler.*`.

## Workflows & Security Guardrails

- **Check** runs `cminor-studio-inspect --check` (lex -> parse -> semantic).
- **Compile** runs `cminor-studio-inspect` (through LLVM IR) and `cminorcc` (through `llc` + `as --64` assembly).
- **Run Example** compiles, links (`gcc -c`, `gcc -no-pie`), and executes **only** unedited bundled examples whose SHA256 matches `C/studio/trusted-examples.json`. Editing even one byte disables native execution.
- **HTTP Guardrails:** Binds IPv4 loopback (`127.0.0.1`) only, checks local `Host`/`Origin`, requires `application/json`, enforces a `48 KiB` source limit, serializes pipeline runs (`threading.Lock`), and blocks path traversal on `/docs/` routes.
- **Verification:** `python3 -m unittest studio.test_studio -v` passes **8/8** tests on both release and ASan builds (`C/evidence/studio/integration.txt`).
