PYTHON := python3
export PYTHONDONTWRITEBYTECODE := 1

.PHONY: build test robustness demo verify stage
build:
	@test -x ./cminorcc
	@$(PYTHON) -c 'from pathlib import Path; files = sorted(Path("compiler").glob("*.py")) + [Path("cminorcc")]; [compile(p.read_bytes(), str(p), "exec") for p in files]; print(f"Python syntax checked: {len(files)} files")'
	@./cminorcc --capabilities
	@gcc --version
	@as --version

test:
	$(PYTHON) -m unittest discover -s tests -v

robustness:
	@mkdir -p build
	$(PYTHON) -m tests.robustness > build/robustness.json

demo:
	$(PYTHON) -m tests.capture_native
	@cat evidence/showcase/execution-result.txt

verify: build test robustness demo

stage:
	$(PYTHON) scripts/stage_release.py build/submission

.PHONY: studio
studio:
	$(PYTHON) -m studio.server
