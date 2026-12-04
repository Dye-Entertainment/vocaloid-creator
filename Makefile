SHELL := /bin/bash
ROOT := $(abspath .)
EMSDK ?= $(HOME)/emsdk
CONFIGURATION ?= Release
PORT ?= 8000
THIRDPARTY_DIR ?= $(ROOT)/evogine/thirdparty
LINUX_TOOLCHAIN := $(ROOT)/evogine/src/platform/linux/toolchain/clang-toolchain.cmake
WEB_TOOLCHAIN := $(ROOT)/evogine/src/platform/emscripten/toolchain/emscripten.cmake
CMAKE_COMMON = -G Ninja -DCMAKE_BUILD_TYPE=$(CONFIGURATION) -DTHIRDPARTY_DIR=$(THIRDPARTY_DIR)
EVOGINE_SUBMODULES := fastgltf imgui miniaudio nlohmannjson sdl stb
EVOGEN := $(ROOT)/evogine/tools/evogen/bin/evogen

.PHONY: help submodules evogen linux run test test-core web serve pages clean

help: ## Show this list of targets
	@awk -F':' '/^[a-zA-Z0-9_-]+:.*## / { desc = substr($$0, index($$0, "## ") + 3); \
		printf "  %-12s %s\n", $$1, desc }' $(MAKEFILE_LIST)
	@echo
	@echo "Variables: CONFIGURATION (Release), EMSDK (~/emsdk), PORT (8000)"

submodules: ## Fetch evogine and the evogine submodules MyVoice needs
	git submodule update --init evogine
	cd evogine && git submodule update --init --depth 1 $(addprefix thirdparty/,$(EVOGINE_SUBMODULES))

evogen: $(EVOGEN) ## Build evogine's code generator (needed once per checkout)

$(EVOGEN):
	cmake -S evogine/tools/evogen -B build-evogen --toolchain=$(LINUX_TOOLCHAIN) -G Ninja -DCMAKE_BUILD_TYPE=Release -DTHIRDPARTY_DIR=$(THIRDPARTY_DIR)
	cmake --build build-evogen --target evogen

linux: $(EVOGEN) ## Build the desktop application and the unit tests (build-linux)
	cmake -S . -B build-linux --toolchain=$(LINUX_TOOLCHAIN) $(CMAKE_COMMON)
	cmake --build build-linux

run: linux ## Build and launch the desktop application
	./build-linux/$(CONFIGURATION)/myvoice

test: linux ## Build and run the core unit tests
	./build-linux/$(CONFIGURATION)/myvoice-tests

test-core: ## Build and run the core unit tests without the engine (no SDL/GL needed)
	mkdir -p build-tests
	$(CXX) -std=c++20 -O2 -Isrc -I$(THIRDPARTY_DIR)/nlohmannjson/single_include \
		-DMYVOICE_RESOURCE_DIR=\"$(ROOT)/resources\" src/core/*.cpp tests/core_tests.cpp \
		-o build-tests/myvoice-tests -lpthread
	./build-tests/myvoice-tests

web: $(EVOGEN) ## Build the WebAssembly application with emscripten (build-web)
	source $(EMSDK)/emsdk_env.sh >/dev/null 2>&1 && \
	cmake -S . -B build-web --toolchain=$(WEB_TOOLCHAIN) $(CMAKE_COMMON) && \
	cmake --build build-web

pages: web ## Package the web build into ./site (what gh-pages serves)
	./tools/package_site.sh build-web site

serve: pages ## Serve ./site on http://localhost:$(PORT)/
	cd site && python3 -m http.server $(PORT)

clean: ## Delete build folders and ./site
	rm -rf build-linux build-web build-evogen build-tests site
