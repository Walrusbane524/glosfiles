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

run: build/glosfiles
	./build/glosfiles

armhf:
	./scripts/build-armhf.sh

package: armhf
	./scripts/package.sh

clean:
	rm -rf build dist/glosfiles-armhf dist/glosfiles-r36s dist/glosfiles-r36s.zip

.PHONY: all test run armhf package clean
