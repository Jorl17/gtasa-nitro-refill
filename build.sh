#!/bin/sh
# Requires llvm-mingw (i686) in PATH.
set -e
cd "$(dirname "$0")"
i686-w64-mingw32-clang -O2 -Wall -Wextra -fno-stack-protector -mno-sse -shared -static -s -o AppRecipes.NitroRefill.asi nitro_refill.c
i686-w64-mingw32-clang -O1 -Wall -Wextra -static -Wl,--image-base=0x400000,--no-dynamicbase -o test_nitro_refill.exe test_nitro_refill.c
