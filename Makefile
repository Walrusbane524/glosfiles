# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado

CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror
SANFLAGS = -std=c++17 -O1 -g -Wall -Wextra -Wpedantic -Werror \
           -fsanitize=address,undefined -fno-omit-frame-pointer
QEMU ?= $(shell command -v qemu-arm-static 2>/dev/null)

CORE = src/app.cpp src/canvas.cpp src/pathutil.cpp src/fsops.cpp src/policy.cpp \
       src/keyboard.cpp src/input.cpp src/textview.cpp src/zipops.cpp
HEADERS = $(wildcard src/*.hpp)

all: build/glosfiles

build:
	mkdir -p build

build/glosfiles: src/main.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(CXXFLAGS) -o $@ src/main.cpp $(CORE)

build/glosfiles-sanitize: src/main.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(SANFLAGS) -o $@ src/main.cpp $(CORE)

build/tests: tests/tests.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(CXXFLAGS) -o $@ tests/tests.cpp $(CORE)

build/tests-sanitize: tests/tests.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(SANFLAGS) -o $@ tests/tests.cpp $(CORE)

test: build/tests
	./build/tests

e2e: build/glosfiles
	python3 tests/pty_test.py ./build/glosfiles

test-install:
	sh tests/install_test.sh

test-busybox:
	@command -v busybox >/dev/null 2>&1 || { \
		echo "Erro: busybox nao encontrado no PATH (instale busybox-static)." >&2; exit 1; }
	@tmp=$$(mktemp -d "$${TMPDIR:-/tmp}/glosfiles-busybox-XXXXXX"); \
	trap 'rm -rf "$$tmp"' 0 1 2 15; \
	busybox --install -s "$$tmp" || exit 1; \
	PATH="$$tmp" "$$tmp/sh" tests/install_test.sh

test-sanitize: build/tests-sanitize build/glosfiles-sanitize
	ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
	UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
	./build/tests-sanitize
	ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
	UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
	python3 tests/pty_test.py ./build/glosfiles-sanitize

check-version:
	python3 tests/check_version.py

check: test e2e test-install

verify-all: check-version check test-sanitize test-busybox
	@if [ -n "$(QEMU)" ] && { [ -n "$${ZIG:-}" ] || command -v zig >/dev/null 2>&1 || \
	      command -v arm-linux-gnueabihf-g++ >/dev/null 2>&1; }; then \
		echo "== pacote ARM + validacao do App Installer =="; \
		$(MAKE) check-app-zip QEMU="$(QEMU)"; \
	else \
		echo "verify-all: pulando pacote ARM (defina QEMU e ZIG, ou tenha zig/arm-linux-gnueabihf-g++ no PATH)"; \
	fi

run: build/glosfiles
	./build/glosfiles

armhf:
	./scripts/build-armhf.sh

package: armhf
	./scripts/package.sh

# Gera e valida dist/glosfiles.zip pelas regras do App Installer (main do goodluckOS, commit 078c829).
# Usa qemu-arm-static do PATH se QEMU nao for informado; sem QEMU, valida sem executar.
# Tambem roda o leitor de zip real do commit fixado (tests/app_installer_real_test.py).
check-app-zip: package
	@if [ -z "$(QEMU)" ]; then \
		echo "Aviso: qemu-arm-static nao encontrado no PATH; o binario ARM nao sera executado (use QEMU=/caminho)."; \
	fi
	python3 tests/app_zip_test.py $(if $(QEMU),--qemu "$(QEMU)",--skip-run) dist/glosfiles.zip
	python3 tests/app_installer_real_test.py dist/glosfiles.zip

clean:
	rm -rf build dist/glosfiles-armhf dist/glosfiles-r36s dist/glosfiles-r36s.zip \
	       dist/glosfiles-r36s.zip.sha256 dist/glosfiles.zip dist/glosfiles.zip.sha256 \
	       dist/update.zip dist/update.zip.sha256

.PHONY: all test e2e test-install test-busybox test-sanitize check-version check \
        verify-all run armhf package check-app-zip clean
