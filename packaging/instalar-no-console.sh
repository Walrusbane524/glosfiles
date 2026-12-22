#!/bin/sh
# Instala o Explorador de Arquivos no goodluckOS sem precisar de root.
# Execute este script no proprio console (via SSH/MTP/terminal) ou copie os
# arquivos manualmente seguindo o LEIA-ME.txt.
set -eu

BASE_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
HOME_DIR="/home/player"
DEST_DIR="$HOME_DIR/glosfiles"
APPS_FILE="$HOME_DIR/apps.puppy"

if [ ! -d "$HOME_DIR" ]; then
    echo "Erro: $HOME_DIR nao existe. Rode este script dentro do goodluckOS." >&2
    exit 1
fi
if [ ! -f "$BASE_DIR/glosfiles/glosfiles" ]; then
    echo "Erro: binario nao encontrado em $BASE_DIR/glosfiles/glosfiles." >&2
    exit 1
fi

mkdir -p "$DEST_DIR"
chmod 755 "$DEST_DIR"
cp "$BASE_DIR/glosfiles/glosfiles" "$DEST_DIR/glosfiles"
chmod 755 "$DEST_DIR/glosfiles"

# Se estiver rodando como root (SSH), devolve a posse ao usuario player (uid 1000).
if [ "$(id -u)" = "0" ]; then
    chown 1000:1000 "$DEST_DIR" "$DEST_DIR/glosfiles" 2>/dev/null || true
fi

if grep -q '^NAME=Explorador de Arquivos$' "$APPS_FILE" 2>/dev/null; then
    echo "Atalho ja existe em $APPS_FILE; nada alterado."
else
    if [ -f "$APPS_FILE" ]; then
        cp "$APPS_FILE" "$APPS_FILE.bak.$(date +%Y%m%d%H%M%S)"
    fi
    printf '\n' >> "$APPS_FILE"
    cat "$BASE_DIR/apps.puppy.entry" >> "$APPS_FILE"
    chmod 644 "$APPS_FILE" 2>/dev/null || true
    if [ "$(id -u)" = "0" ]; then
        chown 1000:1000 "$APPS_FILE" 2>/dev/null || true
    fi
    echo "Atalho adicionado em $APPS_FILE."
    echo "Volte ao menu do Puppy (ou reinicie o console) para ver o app."
fi

echo "Instalado em $DEST_DIR/glosfiles"
echo "Para desinstalar: apague a pasta $DEST_DIR e remova o bloco [ENTRY]"
echo "com NAME=Explorador de Arquivos de $APPS_FILE."
