#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
# Monta os pacotes: glosfiles.zip (padrao, App Installer), update.zip (mesmo
# pacote de atualizacao in-place, preservando data/) e glosfiles-r36s.zip
# (alternativo, instalador classico) para copiar ao PC/cartao SD.
# Uso: ./scripts/package.sh [caminho-do-binario-armhf]
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"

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
cp packaging/icon.png "$STAGE/glosfiles/icon.png"
chmod 644 "$STAGE/glosfiles/icon.png"
cp packaging/apps.puppy.entry "$STAGE/apps.puppy.entry"
cp packaging/instalar-no-console.sh "$STAGE/instalar-no-console.sh"
chmod 755 "$STAGE/instalar-no-console.sh"
cp LICENSE "$STAGE/LICENSE"
chmod 644 "$STAGE/LICENSE"
cp packaging/LEIA-ME.txt "$STAGE/LEIA-ME.txt"
cp packaging/README.en.txt "$STAGE/README.en.txt"
cp README.pt-BR.md "$STAGE/LEIA-ME-COMPLETO.md"
cp README.md "$STAGE/README.md"
cp CHANGELOG.pt-BR.md "$STAGE/CHANGELOG.pt-BR.md"
cp CHANGELOG.md "$STAGE/CHANGELOG.md"
cp INSTALL-ALTERNATIVE.pt-BR.md "$STAGE/INSTALL-ALTERNATIVE.pt-BR.md"
cp INSTALL-ALTERNATIVE.md "$STAGE/INSTALL-ALTERNATIVE.md"
cp REVISAO.md "$STAGE/REVISAO.md"
# Hash conferido pelo instalador antes de copiar o binario.
( cd "$STAGE" && sha256sum glosfiles/glosfiles > SHA256SUMS )

# Pacote padrao para o App Installer do goodluckOS (PR #103 mergeado na main em
# 2026-12-27): zip de uma pasta com app.puppy + icone + binario + LICENSE,
# copiado para HOME/apps.
APP_ZIP="dist/glosfiles.zip"
UPDATE_ZIP="dist/update.zip"
APP_TMP="$(mktemp -d "${TMPDIR:-/tmp}/glosfiles-app-XXXXXX")"
trap 'rm -rf "$APP_TMP"' EXIT
mkdir -p "$APP_TMP/glosfiles"
chmod 755 "$APP_TMP/glosfiles"
cp "$BIN" "$APP_TMP/glosfiles/glosfiles"
chmod 755 "$APP_TMP/glosfiles/glosfiles"
cp packaging/app.puppy "$APP_TMP/glosfiles/app.puppy"
cp packaging/icon.png "$APP_TMP/glosfiles/icon.png"
cp LICENSE "$APP_TMP/glosfiles/LICENSE"
chmod 644 "$APP_TMP/glosfiles/app.puppy" "$APP_TMP/glosfiles/icon.png" "$APP_TMP/glosfiles/LICENSE"
rm -f "$APP_ZIP" "$APP_ZIP.sha256" "$UPDATE_ZIP" "$UPDATE_ZIP.sha256"
( cd "$APP_TMP" && zip -qr -X "$ROOT/$APP_ZIP" glosfiles )
( cd dist && sha256sum "$(basename "$APP_ZIP")" > "$(basename "$APP_ZIP").sha256" )
# update.zip usa o mesmo layout do App Installer: instalado por cima da pasta
# glosfiles existente ele atualiza sem reinstalar tudo e preserva data/.
cp "$APP_ZIP" "$UPDATE_ZIP"
( cd dist && sha256sum "$(basename "$UPDATE_ZIP")" > "$(basename "$UPDATE_ZIP").sha256" )

# Codigo-fonte junto, para auditoria/recompilacao.
cp README.md README.pt-BR.md CHANGELOG.md CHANGELOG.pt-BR.md \
   INSTALL-ALTERNATIVE.md INSTALL-ALTERNATIVE.pt-BR.md \
   REVISAO.md AGENTS.md LICENSE Makefile "$STAGE/fonte/"
chmod 644 "$STAGE/fonte/LICENSE"
cp -r src tests scripts "$STAGE/fonte/"
cp packaging/app.puppy packaging/icon.png \
   packaging/LEIA-ME.txt packaging/README.en.txt packaging/instalar-no-console.sh \
   packaging/apps.puppy.entry "$STAGE/fonte/packaging/"
cp src/*.cpp src/*.hpp "$STAGE/fonte/packaging/rootfs/package/glosfiles/"
# Bytecode Python de rodadas locais nao entra no pacote.
find "$STAGE/fonte" -type d -name '__pycache__' -prune -exec rm -rf {} +
find "$STAGE/fonte" -type f -name '*.pyc' -delete
cp packaging/rootfs/package/glosfiles/glosfiles.mk \
   packaging/rootfs/package/glosfiles/Config.in \
   packaging/rootfs/package/glosfiles/LICENSE \
   "$STAGE/fonte/packaging/rootfs/package/glosfiles/"
chmod 644 "$STAGE/fonte/packaging/rootfs/package/glosfiles/LICENSE"

# Permissoes no zip nao dependem do umask de quem empacota.
find "$STAGE" -type d -exec chmod 755 {} +
find "$STAGE" -type f -exec chmod 644 {} +
chmod 755 "$STAGE/glosfiles/glosfiles" "$STAGE/instalar-no-console.sh" \
          "$STAGE/fonte/packaging/instalar-no-console.sh" \
          "$STAGE/fonte/scripts/build-armhf.sh" \
          "$STAGE/fonte/scripts/package.sh" \
          "$STAGE/fonte/tests/app_zip_test.py" \
          "$STAGE/fonte/tests/install_test.sh"

( cd dist && zip -qr "$(basename "$ZIP")" "$(basename "$STAGE")" )
# Nome relativo a dist/, para o arquivo funcionar com `sha256sum -c` depois do download.
( cd dist && sha256sum "$(basename "$ZIP")" > "$(basename "$ZIP").sha256" )
echo "Pacote alternativo (instalador classico): $ZIP"
unzip -l "$ZIP" | tail -n 8
echo "Pacote padrao (App Installer): $APP_ZIP"
unzip -l "$APP_ZIP"
echo "Pacote de atualizacao (App Installer, preserva data/): $UPDATE_ZIP"
sha256sum "$ZIP" "$APP_ZIP" "$UPDATE_ZIP" "$BIN"
