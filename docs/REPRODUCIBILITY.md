# Reproduce the compiler and evidence

From the project root after installing the [public dependencies](DEPENDENCIES.md):

```sh
make build
make test
make robustness
make demo
make verify
python3 -m tests.test_acceptance > evidence/m6/acceptance.json
python3 -m tests.robustness > evidence/m6/robustness.json
python3 scripts/clean_verify.py > evidence/m6/clean-copy.txt 2>&1
make stage
(cd build/submission && sha256sum -c SHA256SUMS)
```

`make build` checks executable mode and Python syntax and reports the installed compiler tools. `make test` discovers all regression modules, including positive native execution and rejected sources. `make robustness` records results under build/robustness.json and fails on unexpected acceptance, diagnostics, artifacts, crash or timeout. `make demo` regenerates showcase stages, assembles, links, executes and verifies exit status; it also reruns the arithmetic and combined boundary programs. `make verify` runs the build, test, robustness and demo targets, propagating failure.

The clean-copy script copies an allowlisted source inventory into a fresh directory, with an empty temporary HOME, a minimal environment, system-only PATH, and no initial evidence, build directory, Python caches, Git data or specification. It probes the socket-denial filter and runs `make verify` in a descendant process where the filter remains active. The installed dependency environment is shared with the host. A fresh OS package installation is outside that test. [Clean-copy log](../evidence/m6/clean-copy.txt)

Staging creates a new directory and fails if the named destination already exists. Choose a fresh destination with `python3 scripts/stage_release.py build/submission-next` for a repeat. The command creates no archive.
