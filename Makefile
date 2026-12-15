.PHONY: build test verify demo studio \
	python-build python-test python-robustness python-demo python-verify python-studio python-stage \
	c-build c-test c-acceptance c-robustness c-sanitize c-demo c-verify c-studio

.DEFAULT_GOAL := build

build:
	$(MAKE) -C C build

test:
	$(MAKE) -C C test

verify:
	$(MAKE) -C C verify

demo:
	$(MAKE) -C C demo

studio:
	$(MAKE) -C C studio

python-build:
	$(MAKE) -C Python build

python-test:
	$(MAKE) -C Python test

python-robustness:
	$(MAKE) -C Python robustness

python-demo:
	$(MAKE) -C Python demo

python-verify:
	$(MAKE) -C Python verify

python-studio:
	$(MAKE) -C Python studio

python-stage:
	$(MAKE) -C Python stage

c-build:
	$(MAKE) -C C build

c-test:
	$(MAKE) -C C test

c-acceptance:
	$(MAKE) -C C acceptance

c-robustness:
	$(MAKE) -C C robustness

c-sanitize:
	$(MAKE) -C C sanitize

c-demo:
	$(MAKE) -C C demo

c-verify:
	$(MAKE) -C C verify

c-studio:
	$(MAKE) -C C studio
