# Reproducibility & Clean-Room Verification

All C17 compilation, testing, and release checks are reproducible offline on Ubuntu 24.04 Linux x86-64.

## Core Build & Verification

From the repository root (default targets now invoke `C/`):

```sh
make build
make verify
```

To also run the differential suite against the preserved `Python/` reference and check the 98-row traceability ledger:

```sh
python3 C/tests/differential/run_differential.py
python3 C/scripts/audit_ledger.py
```

## Offline Clean-Copy Verification

To reproduce a clean C-only build with zero `Python/`, zero `evidence/`, zero `build/`, zero `.git`, and seccomp network isolation (`EPERM` on `socket()`):

```sh
cd C
python3 scripts/clean_verify.py
```

## Preserved Python v1.0 Reference

The frozen v1.0 Python 3.12 behavioral baseline remains runnable via explicit `python-*` root targets:

```sh
make python-verify
```

## Studio Verification

```sh
cd C
make build
python3 -m unittest studio.test_studio -v
python3 scripts/without_network.py python3 -m unittest studio.test_studio.PipelineTests -v
```
