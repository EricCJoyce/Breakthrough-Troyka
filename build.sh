#!/bin/bash

set -e

set -uo pipefail

if [ "$#" -eq 0 ]; then
	echo "Usage: build-wasm source1.lsp [source2.lsp ...]"
	exit 1
fi

export ECL_TARGET_INFO="$(find /opt/ecl-wasm -name target-info.lsp -print -quit)"

export LISP_SOURCES="$(printf '%s\n' "$@")"

ECL_HEADER="$(find /opt/ecl-wasm -path '*/ecl/ecl.h' -print -quit)"

ECL_INCLUDE="$(dirname "$(dirname "$ECL_HEADER")")"

ECL_LIB="$(find /opt/ecl-wasm -name libecl.a -print -quit)"

ECL_GC="$(find /opt/ecl-wasm -name libeclgc.a -print -quit)"

ECL_GMP="$(find /opt/ecl-wasm -name libeclgmp.a -print -quit)"

test -f "$ECL_TARGET_INFO"
test -f "$ECL_HEADER"
test -f "$ECL_LIB"
test -f "$ECL_GC"
test -f "$ECL_GMP"

#  Provide a writable Emscripten cache for unprivileged builds.
export EM_CACHE="$PWD/.emcache"
mkdir -p "$EM_CACHE"

#  Remove any previous compilation artifacts.
rm -f libgamelogic.a gamelogic.js gamelogic.wasm

#  Compile Lisp to a WebAssembly static library.
/opt/ecl-host/bin/ecl -norc -shell ./compile.lsp

test -f libgamelogic.a

#  Link the Lisp library, C bridge, and runtime.
emcc bridge.c libgamelogic.a \
	"$ECL_LIB" \
	"$ECL_GC" \
	"$ECL_GMP" \
	-I"$ECL_INCLUDE" \
	-O0 \
	-sSTACK_SIZE=1048576 \
	-sBINARYEN_EXTRA_PASSES=--spill-pointers \
	-sALLOW_MEMORY_GROWTH=1 \
	-sEXIT_RUNTIME=0 \
	-sASSERTIONS=1 \
	-sMODULARIZE=1 \
	-sEXPORT_NAME=GameLogic \
	-sEXPORTED_FUNCTIONS=@exports.json \
	-sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF32 \
	-o gamelogic.js

echo
echo "Compilation complete."
ls -lh gamelogic.js gamelogic.wasm