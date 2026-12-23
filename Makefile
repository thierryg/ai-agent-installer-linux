# SPDX-License-Identifier: MIT
# AI Agent Manager - run "make help" for the list of targets.
SHELL     := /bin/bash
BUILD     ?= build
DEBUG     ?= build-debug
COVERAGE  ?= build-coverage
JOBS      ?= $(shell nproc)
GENERATOR := $(shell command -v ninja >/dev/null && echo "-G Ninja")
CONFIGURE  = source scripts/common.sh && find_compiler; cmake -S . $(GENERATOR)
ASAN      := ASAN_OPTIONS=detect_leaks=1:strict_string_checks=1 LSAN_OPTIONS=suppressions=$(CURDIR)/tools/lsan.supp:print_suppressions=0 \
             UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
# Like use_system_tools in scripts/common.sh: Homebrew or Conda must not provide the linker.
export PATH := /usr/bin:/bin:$(PATH)
unexport LIBRARY_PATH LD_LIBRARY_PATH CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH COMPILER_PATH GCC_EXEC_PREFIX PKG_CONFIG_PATH
.DEFAULT_GOAL := all
.PHONY: all deps deps-dev build run debug run-debug test check-leaks coverage lint i18n docs screenshots install uninstall clean help

all: deps build ## Install the missing dependencies, then build (default)

deps: ## Install the minimal dependencies of the application
	@scripts/deps.sh

deps-dev: ## Also install the test, analysis and documentation tools
	@scripts/deps.sh --dev

build: ## Build the release version
	@$(CONFIGURE) -B $(BUILD) -DCMAKE_BUILD_TYPE=Release -DAAM_BUILD_TESTS=OFF $(CMAKE_ARGS)
	@cmake --build $(BUILD) -j $(JOBS)

run: build ## Build and start from the source tree
	@AAM_DATA_DIR=$(CURDIR) $(BUILD)/aam

debug: ## Build with debug symbols, AddressSanitizer (libasan), LeakSanitizer and UBSan
	@$(CONFIGURE) -B $(DEBUG) -DCMAKE_BUILD_TYPE=Debug -DAAM_SANITIZE=ON -DAAM_BUILD_TESTS=ON $(CMAKE_ARGS)
	@cmake --build $(DEBUG) -j $(JOBS)

run-debug: debug ## Start the debug build with detailed logs; leaks are reported on exit
	@$(ASAN) AAM_DATA_DIR=$(CURDIR) $(DEBUG)/aam --debug

check-leaks: debug ## Run every test under the sanitizers; fails on any leak or memory error
	@$(ASAN) ctest --test-dir $(DEBUG) -j $(JOBS) --output-on-failure

test: ## Build and run every test
	@$(CONFIGURE) -B $(BUILD)-test -DCMAKE_BUILD_TYPE=Debug -DAAM_BUILD_TESTS=ON $(CMAKE_ARGS)
	@cmake --build $(BUILD)-test -j $(JOBS)
	@ctest --test-dir $(BUILD)-test -j $(JOBS) --output-on-failure

coverage: ## Run the tests and measure the coverage (gcovr)
	@$(CONFIGURE) -B $(COVERAGE) -DCMAKE_BUILD_TYPE=Debug -DAAM_COVERAGE=ON -DAAM_BUILD_TESTS=ON $(CMAKE_ARGS)
	@cmake --build $(COVERAGE) -j $(JOBS)
	@ctest --test-dir $(COVERAGE) -j $(JOBS) --output-on-failure
	@source scripts/common.sh && find_compiler; gcov=$$(sed 's/g++/gcov/' <<<$$CXX); \
	 gcovr -r . --gcov-executable $$(command -v $$gcov || echo gcov) --filter 'src/' --exclude '.*autogen.*' --print-summary --html-details $(COVERAGE)/coverage.html $(COVERAGE)

lint: ## Check the shell scripts, the translations and the desktop entry
	@shellcheck -x install.sh uninstall.sh scripts/*.sh tests/scripts/*.sh
	@python3 tools/i18n.py check
	@if command -v desktop-file-validate >/dev/null; then desktop-file-validate packaging/ai-agent-manager.desktop; fi

i18n: ## Check that every language is complete
	@python3 tools/i18n.py check

docs: ## Convert docs/*.md to docs/AI-Agent-Manager-Architecture.pdf
	@python3 tools/md2pdf.py

screenshots: ## Draw the images of README.md again, from demonstration data
	@$(CONFIGURE) -B $(BUILD)-test -DCMAKE_BUILD_TYPE=Debug -DAAM_BUILD_TESTS=ON $(CMAKE_ARGS)
	@cmake --build $(BUILD)-test -j $(JOBS)
	@demo=$$(mktemp -d) && python3 tools/demo_home.py $$demo && mkdir -p docs/assets/screenshots && \
	 env -u XDG_CONFIG_HOME -u XDG_DATA_HOME -u XDG_CACHE_HOME HOME=$$demo PATH=$$demo/.local/bin:/usr/bin:/bin \
	 AAM_README_SCREENSHOTS=$(CURDIR)/docs/assets/screenshots $(BUILD)-test/tests/aam_ui_tests --gtest_filter=Documentation.*; \
	 rm -rf $$demo

install: ## Guided installation (options: ARGS="--system --yes")
	@./install.sh $(ARGS)

uninstall: ## Remove what install.sh did (options: ARGS="--purge")
	@./uninstall.sh $(ARGS)

clean: ## Delete the build directories
	@rm -rf $(BUILD) $(BUILD)-test $(DEBUG) $(COVERAGE)

help: ## Show this list
	@grep -hE '^[a-z0-9-]+:.*## ' Makefile | awk -F':.*## ' '{printf "  \033[1m%-13s\033[0m %s\n", $$1, $$2}'
