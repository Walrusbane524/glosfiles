CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic

CORE = src/app.cpp src/canvas.cpp src/pathutil.cpp src/fsops.cpp src/policy.cpp \
       src/keyboard.cpp src/input.cpp
HEADERS = $(wildcard src/*.hpp)

all: build/glosfiles

build:
	mkdir -p build

build/glosfiles: src/main.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(CXXFLAGS) -o $@ src/main.cpp $(CORE)

build/tests: tests/tests.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(CXXFLAGS) -o $@ tests/tests.cpp $(CORE)

test: build/tests
	./build/tests

e2e: build/glosfiles
	python3 tests/pty_test.py ./build/glosfiles

test-install:
	sh tests/install_test.sh

check: test e2e test-install

run: build/glosfiles
	./build/glosfiles

armhf:
	./scripts/build-armhf.sh

package: armhf
	./scripts/package.sh

# Valida dist/glosfiles.zip pelas regras do App Installer (PR #103).
# Com QEMU=/caminho/qemu-arm-static tambem executa o app extraido.
check-app-zip: package
	python3 tests/app_zip_test.py $(if $(QEMU),--qemu "$(QEMU)",) dist/glosfiles.zip

clean:
	rm -rf build dist/glosfiles-armhf dist/glosfiles-r36s dist/glosfiles-r36s.zip \
	       dist/glosfiles-r36s.zip.sha256 dist/glosfiles.zip dist/glosfiles.zip.sha256

.PHONY: all test e2e test-install check run armhf package check-app-zip clean
