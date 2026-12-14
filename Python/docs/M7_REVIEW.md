# M7 Studio review

CMinor Studio is implemented on `feature/studio` from the technically approved M6 commit `439ca47b79dcc8ff2f7431e6a7a3a55fecb6b03b`. The existing submission directory and its 116 listed SHA256 checksums were verified and preserved. The core compiler, CLI and compulsory test files are identical to M6. The student approved the Studio visual design for the showcase freeze after review of the five captured views. The v1.0 release package includes the optional Studio.

## Implementation and launch

Run `make studio` and open [http://127.0.0.1:8765/](http://127.0.0.1:8765/). Stop with Ctrl+C. The same loopback address works from Windows with WSL localhost forwarding.

- [HTTP server](../studio/server.py) serves local assets and streams actual compiler event data. [Pipeline adapters](../studio/pipeline.py) use the existing lexer, parser, semantic analyzer, structured IR, validator, LLVM emitter and assembly publisher directly.
- [Workspace](../studio/static/index.html), [palette and layout](../studio/static/studio.css), and [inspectors](../studio/static/studio.js) use local fonts and no browser framework. The source editor has a native textarea with a synchronized highlighting layer, so analysis data always comes from the compiler. The workspace uses the four approved colors, small semantic status accents, flat panels and a projector font toggle.
- [Execution wrapper](../studio/runner.py) applies CPU, address-space, file-size and wall-clock bounds together with the server. Only unchanged bundled examples whose files match the [trusted SHA256 manifest](../studio/trusted-examples.json) are eligible. The server rejects untrusted Host and Origin headers, oversize inputs, invalid content types, and simultaneous compilation requests. It uses unique temporary directories and structured subprocess arguments. This boundary is suitable for trusted local demonstrations; it is not a native-code sandbox.
- The verification dashboard reads the actual acceptance and robustness JSON, clean-copy log, and SRS ledger. The dashboard identifies its evidence and lists the unresolved human obligations. No compiler result or reporting total is hardcoded in the UI.

## Evidence

Six Studio tests passed. These verify all nine trusted native programs, both invalid examples, stage boundaries, unedited-source and digest checks, local request checks, payload limits, compiler parity and report access. The three direct-pipeline tests also passed under inherited socket denial. Actual Student IR, LLVM text and assembly matched the compulsory CLI for the showcase. The separate `make verify` rerun passed all 42 core methods, 163 robustness cases and the native demo. [Studio integration log](../evidence/studio/integration.txt) · [Offline pipeline log](../evidence/studio/offline-pipeline.txt) · [Core verification log](../evidence/studio/core-regression.txt)

Edge browser automation exercised editing, check, compilation, genuine token spans, AST expansion, symbol references, Student IR and CFG navigation, LLVM and assembly downloads, trusted execution, stage failures, stale-output clearing, keyboard tab navigation, Escape to close dialogs and the verification view. QA blocked non-loopback page requests and checked desktop/projector layouts at 1366×768 and 1920×1080. [Browser log](../evidence/studio/browser.txt)

| Slide asset | What it shows |
|---|---|
| [Workspace and CFG](../evidence/studio/studio-workspace-1366.png) | Actual successful showcase run with genuine branch structure and exit 0 |
| [Student IR](../evidence/studio/studio-student-ir-1366.png) | The editable source and independently generated IR |
| [Projector mode](../evidence/studio/studio-projector-1920.png) | Larger fonts with source and CFG side by side |
| [Diagnostics](../evidence/studio/studio-diagnostics-1366.png) | Actual NAME_ERROR, source selection, and downstream stages left unrun |
| [Verification](../evidence/studio/studio-verification-1366.png) | Current M6 reports and outstanding review obligations |

## Limits and next gate

Graphs above 80 blocks use labeled block navigation instead of the canvas. Only LLVM IR and assembly are downloadable; native objects and executables remain temporary. The browser check covers Edge and keyboard interactions, with no full screen-reader audit. The core reports concern compulsory verification and do not establish academic acceptance. AI assistance covered implementation, tests, screenshots and documentation. The [Studio guide](STUDIO.md) includes a five-minute runbook and saved CLI fallback.
