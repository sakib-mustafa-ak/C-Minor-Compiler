# M6 release audit checkpoint

M5 was technically approved from the reported regression and native evidence. All 40 M2–M5 methods passed again. The staged files passed checks for whitespace, restricted specifications, credentials and scratch outputs. Readelf's trailing formatting whitespace was normalized by the capture script. M5 was committed locally as `767cc57` with its required compiler-generated evidence.

## Audit results

| Check | Observed |
|---|---|
| Functional acceptance | 118 of 118 distinct source cases, with 59 native positives and 59 negative compilation cases |
| Robustness | 163 of 163 expected rejections, no crashes, timeouts, unexpected acceptance or forbidden output |
| Full regression | 42 unittest methods passed |
| Clean copy | Source-only allowlist export; empty temporary HOME; system-only PATH; socket EPERM probe; network-denied `make verify` exit 0 |
| Native boundary and separate limits | Combined 32,768 bytes and 5,200 non-EOF tokens through ELF exit 0; separate input, token, nesting, arity, function count, local count and line-length programs passed |
| Output preservation | Existing assembly preserved byte-for-byte on source, backend, permission and publication failure. No unexpected staging artifacts. Verified at UID 1000. |
| Determinism | Repeated textual dumps and native assembly identical with unchanged source-relative path, options and toolchain |
| Compulsory inventory | Independently re-extracted and compared 98 unique SRS IDs. 87 PASS and 11 REVIEW_REQUIRED. |

[Acceptance results](../evidence/m6/acceptance.json) · [Robustness results](../evidence/m6/robustness.json) · [Clean-copy log](../evidence/m6/clean-copy.txt) · [Combined boundary rerun](../evidence/m5/boundary.txt) · [Determinism](../evidence/m5/determinism.txt)

## Defects found and corrected

1. **Named-pipe source could block.** A normal blocking read waits for a writer before a byte limit can apply. [The driver](../compiler/driver.py) now opens without blocking and rejects nonregular files with IO_ERROR. [The named-pipe regression](../tests/test_cli_backend.py) verifies prompt exit 1 and unchanged existing assembly.
2. **An unexported `main` passed assembly preflight.** GNU as accepts an object with a local `main`, but ordinary startup needs a global entry symbol. [Preflight](../compiler/toolchain.py) now checks both the `main` label and its LLVM-emitted global declaration before invoking GNU as. The stub-backend regression verifies BACKEND_ERROR and the original sentinel. The malformed-assembly case still gets through the label/export checks and exercises the real GNU assembler diagnostic.

The SRS check covered Sections 1–15 and Appendices A–D. The stage boundary inspection is recorded in the [developer report](DEVELOPER_REPORT.md). Baseline scope and approved backends did not change. There are no failing technical tests. The optional Studio design remains recorded in [studio-design.md](studio-design.md) for post-gate review.

## Human review and release decision

Technical test evidence and release staging are ready for review. The open rows are CM-SCP-002; EXT-002, EXT-003, EXT-008 and EXT-009; CM-IR-001; CM-CG-001 and CM-CG-009; CM-VER-003 and CM-VER-006; and CM-DEL-005. These retain personal implementation and student ownership, student execution and review of the procedures and native expectations, or institutional review. AI assistance covered implementation, testing, the audit, evidence and release documents. See the [disclosure](AI_ASSISTANCE.md). Technical approvals do not establish independent source inspection or course compliance.

The [manifest](SUBMISSION_MANIFEST.md) defines the staged source, documentation and authentic binary evidence. The staging procedure excludes the original specification, credentials, caches and scratch files and creates a SHA256 inventory. No final archive is created. M6 review is the next gate; Studio has not started.

## Reproduce

```sh
make build
make test
make robustness
make demo
make verify
python3 -m tests.test_acceptance > evidence/m6/acceptance.json
python3 -m tests.robustness > evidence/m6/robustness.json
python3 scripts/audit_ledger.py --srs docs/SRS.txt
python3 scripts/clean_verify.py > evidence/m6/clean-copy.txt 2>&1
make stage
(cd build/submission && sha256sum -c SHA256SUMS)
```

The `--srs` comparison uses the ignored local authoritative text. A staged copy can run `python3 scripts/audit_ledger.py` to check inventory and evidence without redistributing the SRS.

The student approved the M6 milestone on technical evidence. Before committing, the 118-case acceptance report, 163-case robustness report, clean-copy log, and all 116 staging checksums were verified. This approval does not establish independent source inspection, ownership or final academic acceptance.
