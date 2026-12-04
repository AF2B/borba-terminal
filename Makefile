# Single entry point for building, running, testing and checking borba-terminal.
# `make` with no target lists what is available.

PRESET ?= release
PREFIX ?= $(HOME)/.local
SOURCES := $(shell find include src tests bench -name '*.cpp' -o -name '*.hpp' 2>/dev/null)
TIDY_SOURCES := $(filter-out %_test.cpp,$(filter src/%.cpp,$(SOURCES)))
JOBS ?= $(shell nproc)

.DEFAULT_GOAL := help

.PHONY: help
help: ## List the targets
	@awk 'BEGIN {FS = ":.*## "} /^[a-zA-Z_-]+:.*## / {printf "  %-13s %s\n", $$1, $$2}' $(MAKEFILE_LIST)

.PHONY: configure
configure: ## Configure the build for PRESET (debug, release, asan, tsan)
	cmake --preset $(PRESET)

.PHONY: build
build: configure ## Build everything with PRESET
	cmake --build --preset $(PRESET)

.PHONY: run
run: build ## Open the terminal toolbox (the `top` screen)
	./build/$(PRESET)/src/app/borbaterminal

.PHONY: test
test: build ## Run the unit tests with PRESET
	ctest --preset $(PRESET)

.PHONY: bench
bench: build ## Run the parser, collector and screen benchmarks
	./build/$(PRESET)/bench/borba_core_bench "[!benchmark]"
	./build/$(PRESET)/bench/borba_sources_bench "[!benchmark]"
	./build/$(PRESET)/bench/borba_tui_bench "[!benchmark]"

.PHONY: format
format: ## Rewrite the sources in the project style
	clang-format -i $(SOURCES)

.PHONY: format-check
format-check: ## Check the formatting without rewriting anything
	clang-format --dry-run --Werror $(SOURCES)

.PHONY: tidy
tidy: configure ## Static analysis of every source, one process per core (JOBS)
	printf '%s\n' $(TIDY_SOURCES) | xargs -P $(JOBS) -n 1 \
		clang-tidy -p build/$(PRESET) --extra-arg=-Wno-unknown-warning-option --warnings-as-errors='*'

.PHONY: lint
lint: format-check tidy ## Formatting and static analysis

.PHONY: check
check: lint test ## Formatting, static analysis and the full test run

.PHONY: install
install: build ## Install the `borbaterminal` executable under PREFIX (default ~/.local)
	cmake --install build/$(PRESET) --prefix $(PREFIX)

.PHONY: clean
clean: ## Remove every build directory
	rm -rf build
