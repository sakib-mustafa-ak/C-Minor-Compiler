# CMinor Studio

CMinor Studio is an optional local compiler explorer. Start it from the repository root:

```sh
make studio
```

Open [http://127.0.0.1:8765/](http://127.0.0.1:8765/) in a browser. In WSL2, open the same URL in your Windows browser with WSL localhost forwarding enabled. If port 8765 is occupied, run `python3 -m studio.server --port 8766` and open the matching loopback URL. Stop the server with Ctrl+C in the launching terminal.

The interface uses HTML, CSS and JavaScript served by Python's standard library. It needs the existing compiler toolchain and a recent local browser. It does not require Node, package downloads, a CDN, an AI service, or an account. The optional browser QA script requires Node 22 or later and a separate Chromium/Edge browser launched with a local DevTools port. The compiler and its Make verification targets remain independent of Studio.

## Workflows

- Choose an example or edit the source in the editor. Reset restores the bundled text. Editing clears old artifacts and diagnostics before any new request.
- **Check** runs the lexer, parser and semantic analyzer. **Compile** continues through student IR, LLVM IR and assembly. **Run Example** also assembles and links its temporary object and executes a trusted example. The console distinguishes compiler results from the program's exit status.
- Select a token, AST node, symbol declaration, resolved reference or diagnostic location to jump to the corresponding source span. Token results can be filtered. AST nodes expand on demand and symbol scopes unfold independently.
- The Student IR panel navigates functions and blocks. Control Flow shows edges from actual terminators, labels true and false branches, and links a selected block to its text. Dashed arrows identify DFS back edges. Functions with more than 80 blocks use labeled adjacency navigation in place of a large canvas.
- LLVM IR and Assembly have numbered views, text search, clipboard copy and downloadable text. The execution workspace is temporary, so object files and executables are reported by size and removed after the run.
- Verification results read local M6 evidence and list open requirements. Projector mode enlarges code text. Tabs support Left/Right and Home/End keys; Escape closes dialogs.

## Local execution boundary

The server binds IPv4 loopback only and checks local Host and Origin, JSON type and request length. Input is capped at 48 KiB in Studio. Requests use isolated temporary build directories and structured subprocess arguments. One pipeline runs at a time. Existing tool timeouts apply to compilation and linking. Execution additionally has CPU, memory, file-size and wall-clock limits. The server independently compares the supplied source to the frozen trusted example text loaded only when its bundled file matches the reviewable SHA256 manifest at startup. Editing even one character blocks native execution. The resource bounds are not a native-code security sandbox. Use a trusted local checkout and toolchain and keep the service private.

To execute your own code, use the terminal on your machine after reviewing it:

```sh
./cminorcc my-source.cm -o my-source.s
gcc -c my-source.s -o my-source.o
gcc -no-pie my-source.o -o my-source
timeout 5 ./my-source
```

## Five-minute demonstration

1. **0:00–0:40** Select Complete showcase, turn on Projector, and run Check. Inspect tokens and expand the first function in the AST.
2. **0:40–1:35** Compile. In Symbols contrast the two declarations of `sum`. Click a declaration then a resolved reference.
3. **1:35–2:45** Select `main` in Student IR and Control Flow. Inspect a conditional edge; open its block in text. Show the reads that capture values before the later writes.
4. **2:45–3:40** Open LLVM IR and Assembly, then run the unchanged showcase. Point to the real tool commands and exit 0. The program produces no stdout.
5. **3:40–5:00** Select Undeclared function and Check. Click the diagnostic and show that later stages did not run. Open Verification results and point out the pending human-review obligations.

For offline fallback when a browser is unavailable, run `scripts/showcase.sh --saved` for the captured CLI trace.

## Reproduce the verification

```sh
python3 -m unittest studio.test_studio -v
python3 scripts/without_network.py python3 -m unittest studio.test_studio.PipelineTests -v
make verify
(cd build/submission && sha256sum -c SHA256SUMS)
```

The browser QA script is optional. With Studio running on port 8765, start a separate Chromium/Edge instance in an isolated disposable profile with a loopback DevTools port of 9333. Run `node studio/browser_check.cjs <screenshot-directory> <download-parent-directory>` using Node on the same host as the browser. The QA script opens and closes its own test tab and blocks non-loopback requests from the test page. It captures actual rendered screenshots at 1366×768 and 1920×1080. Browser tooling is separate from Studio's runtime.
