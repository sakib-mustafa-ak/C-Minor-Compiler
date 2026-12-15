# Submission staging manifest

The original M6 staging directory remains preserved. To prepare a separate v1.0 directory, run `python3 scripts/stage_release.py build/release-v1.0`. The showcase package is named `C-Minor-Compiler-v1.0.zip`. The bundled CLI version remains `cminorcc 0.5.0 (C Minor SRS 1.0)`. Course review remains open. The ZIP’s companion `.sha256` records its content hash, and its `.revision.txt` records the source commit. The ZIP itself contains per-file `SHA256SUMS`.

| Staged content | Purpose |
|---|---|
| cminorcc, compiler/, Makefile | Runnable compiler and build/test entry points |
| tests/, scripts/, examples/ | Reproducible tests, clean-copy verification, demo and representative sources |
| README.md, AGENTS.md, docs/ | User and developer guides, grammar, architecture, IR, lowering, dependency and AI disclosures, testing, requirements ledger and limitations |
| evidence/showcase/ | Source, five text stages, assembly, object, ELF executable, actual exit and inspection, diagnostics and commands |
| evidence/environment/ | Separately labeled initial environment smoke test |
| evidence/m2/ through evidence/m6/ | Milestone results, functional and robustness reports and clean-copy verification |
| studio/, evidence/studio/ | Optional loopback explorer, local assets, QA and screenshots |
| presentation/ | Slide content and verified Studio screenshots |
| SHA256SUMS | Hash inventory for every allowed file in the staging directory |

The staging script copies explicit paths from the repository. It leaves out credentials, original specification files, Git metadata, Python caches, local scratch files and all other build outputs. The evidence directory retains required assembly, object and executable files. The clean-copy test starts with a separate source-only export to verify no dependence on recorded artifacts. [Allowlist](../scripts/stage_release.py) · [Build and audit commands](REPRODUCIBILITY.md)
