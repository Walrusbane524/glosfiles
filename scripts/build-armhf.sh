#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
# Compila o glosfiles para ARMv7 hard-float (R36S / goodluckOS).
# Usa Zig (preferido, gera binario estatico com musl) ou o g++ cruzado do sistema.
set -euo pipefail
cd "$(dirname "$0")/.."

OUT="${1:-dist/glosfiles-armhf}"
mkdir -p "$(dirname "$OUT")"

SRC=(
  src/main.cpp
  src/app.cpp
  src/canvas.cpp
  src/pathutil.cpp
  src/fsops.cpp
  src/policy.cpp
  src/keyboard.cpp
  src/input.cpp
  src/textview.cpp
  src/zipops.cpp
)

ZIG_BIN="${ZIG:-}"
if [ -z "$ZIG_BIN" ] && command -v zig >/dev/null 2>&1; then
  ZIG_BIN="$(command -v zig)"
fi

if [ -n "$ZIG_BIN" ]; then
  echo "Compilador: $("$ZIG_BIN" version) (zig c++, alvo arm-linux-musleabihf)"
  "$ZIG_BIN" c++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror \
    -target arm-linux-musleabihf -mcpu=cortex_a7 \
    -static -s -o "$OUT" "${SRC[@]}"
elif command -v arm-linux-gnueabihf-g++ >/dev/null 2>&1; then
  echo "Compilador: $(arm-linux-gnueabihf-g++ --version | head -n 1)"
  arm-linux-gnueabihf-g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -static -s \
    -march=armv7-a -mtune=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard \
    -o "$OUT" "${SRC[@]}"
else
  echo "Erro: instale Zig 0.17.1 (defina ZIG=/caminho/zig) ou g++-arm-linux-gnueabihf." >&2
  exit 1
fi

file "$OUT"
sha256sum "$OUT"
