#!/usr/bin/env bash
# Monta o pacote que o usuario copia para o PC/cartao SD.
# Uso: ./scripts/package.sh [caminho-do-binario-armhf]
set -euo pipefail
cd "$(dirname "$0")/.."

BIN="${1:-dist/glosfiles-armhf}"
if [ ! -f "$BIN" ]; then
  ZIG="${ZIG:-}" ./scripts/build-armhf.sh "$BIN"
fi

STAGE="dist/glosfiles-r36s"
ZIP="dist/glosfiles-r36s.zip"
rm -rf "$STAGE" "$ZIP"
mkdir -p "$STAGE/glosfiles" "$STAGE/fonte/src" "$STAGE/fonte/tests" \
         "$STAGE/fonte/scripts" "$STAGE/fonte/packaging/rootfs/package/glosfiles"

cp "$BIN" "$STAGE/glosfiles/glosfiles"
chmod 755 "$STAGE/glosfiles/glosfiles"
cp packaging/apps.puppy.entry "$STAGE/apps.puppy.entry"
cp packaging/instalar-no-console.sh "$STAGE/instalar-no-console.sh"
chmod 755 "$STAGE/instalar-no-console.sh"
cp packaging/LEIA-ME.txt "$STAGE/LEIA-ME.txt"
cp README.md "$STAGE/LEIA-ME-COMPLETO.md"

# Codigo-fonte junto, para auditoria/recompilacao.
cp README.md Makefile "$STAGE/fonte/"
cp -r src tests scripts "$STAGE/fonte/"
cp src/*.cpp src/*.hpp "$STAGE/fonte/packaging/rootfs/package/glosfiles/"
cp packaging/rootfs/package/glosfiles/glosfiles.mk \
   packaging/rootfs/package/glosfiles/Config.in \
   "$STAGE/fonte/packaging/rootfs/package/glosfiles/"

( cd dist && zip -qr "$(basename "$ZIP")" "$(basename "$STAGE")" )
echo "Pacote: $ZIP"
unzip -l "$ZIP" | tail -n 8
sha256sum "$ZIP"
