#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
# Instala, atualiza ou remove o glosfiles no goodluckOS.
# Nao precisa de root, compilador nem rebuild do sistema operacional.
# Uso normal (dentro do console):
#   sh instalar-no-console.sh
# Direto na particao HOME montada no PC (sem OTG), sem tocar em /home/player do PC:
#   sh instalar-no-console.sh --sd /media/$USER/HOME
# Teste em outra pasta (sem tocar em /home/player):
#   sh instalar-no-console.sh --home /caminho/de/teste
# Remover:
#   sh instalar-no-console.sh --uninstall
set -eu

APP_NAME="glosfiles"
LEGACY_APP_NAME="Explorador de Arquivos"
APP_DESCRIPTION="Browse and manage files with the gamepad"
MARK_BEGIN="# glosfiles: inicio"
MARK_END="# glosfiles: fim"
HOME_DIR="/home/player"
TARGET_HOME="/home/player"
ACTION="install"
HOME_OPTION=""
WORK_DIR=""
TMP_BIN=""
TMP_ICON=""
TMP_APPS=""
TMP_TRIM=""

usage() {
    cat <<'EOF'
Uso: sh instalar-no-console.sh [--uninstall] [--sd DIR | --home DIR]

Sem opcoes, instala em /home/player e adiciona o atalho em
/home/player/apps.puppy. O script pode ser rodado novamente para atualizar.

  --sd DIR      instala no cartao TF-1 montado no PC (pasta da particao HOME,
                por exemplo /media/$USER/HOME). O atalho aponta para
                /home/player, como dentro do console; nao precisa de OTG.
                Use tambem com --uninstall.
  --uninstall   remove o binario e o atalho do glosfiles
  --home DIR    usa outra pasta no lugar de /home/player (para testes)
  --help        mostra esta ajuda
EOF
}

die() {
    echo "Erro: $*" >&2
    exit 1
}

cleanup() {
    [ -z "$TMP_BIN" ] || rm -f "$TMP_BIN"
    [ -z "$TMP_ICON" ] || rm -f "$TMP_ICON"
    [ -z "$TMP_APPS" ] || rm -f "$TMP_APPS"
    [ -z "$TMP_TRIM" ] || rm -f "$TMP_TRIM"
    [ -z "$WORK_DIR" ] || rm -rf "$WORK_DIR"
}
trap cleanup 0 1 2 15

while [ "$#" -gt 0 ]; do
    case "$1" in
        --uninstall)
            ACTION="uninstall"
            shift
            ;;
        --home)
            [ "$#" -ge 2 ] || die "falta o diretorio depois de --home."
            [ -z "$HOME_OPTION" ] || die "use apenas uma opcao de pasta (--sd ou --home)."
            HOME_OPTION="home"
            HOME_DIR="$2"
            TARGET_HOME=""
            shift 2
            ;;
        --home=*)
            [ -z "$HOME_OPTION" ] || die "use apenas uma opcao de pasta (--sd ou --home)."
            HOME_OPTION="home"
            HOME_DIR="${1#--home=}"
            TARGET_HOME=""
            shift
            ;;
        --sd)
            [ "$#" -ge 2 ] || die "falta o diretorio depois de --sd."
            [ -z "$HOME_OPTION" ] || die "use apenas uma opcao de pasta (--sd ou --home)."
            HOME_OPTION="sd"
            HOME_DIR="$2"
            TARGET_HOME="/home/player"
            shift 2
            ;;
        --sd=*)
            [ -z "$HOME_OPTION" ] || die "use apenas uma opcao de pasta (--sd ou --home)."
            HOME_OPTION="sd"
            HOME_DIR="${1#--sd=}"
            TARGET_HOME="/home/player"
            shift
            ;;
        --help|-h)
            usage
            exit 0
            ;;
        *)
            usage >&2
            die "opcao desconhecida: $1"
            ;;
    esac
done

case "$HOME_DIR" in
    ""|"/") die "--home precisa apontar para uma pasta de usuario." ;;
esac
HOME_DIR="${HOME_DIR%/}"
case "$HOME_DIR" in
    /*) ;;
    *) HOME_DIR="$(pwd)/$HOME_DIR" ;;
esac
BASE_DIR="$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)"
[ -n "$TARGET_HOME" ] || TARGET_HOME="$HOME_DIR"
DEST_DIR="$HOME_DIR/glosfiles"
DEST_BIN="$DEST_DIR/glosfiles"
APPS_FILE="$HOME_DIR/apps.puppy"

[ -d "$HOME_DIR" ] || die "$HOME_DIR nao existe. Rode este script dentro do goodluckOS ou copie a pasta para /home/player."

# Temporarios ficam em uma pasta privada imprevisivel dentro da HOME, nunca em
# nomes previsiveis que outro processo poderia trocar por symlink (o instalador
# tambem pode rodar como root via SSH).
WORK_DIR="$(mktemp -d "$HOME_DIR/.glosfiles-install.XXXXXX")" || die "nao foi possivel criar pasta temporaria em $HOME_DIR."
chmod 700 "$WORK_DIR" 2>/dev/null || true

# Com --sd, confere que a pasta parece mesmo a particao HOME do goodluckOS
# (e nao a particao de boot ou root do cartao).
if [ "$HOME_OPTION" = "sd" ] && [ ! -f "$APPS_FILE" ] && [ ! -d "$HOME_DIR/roms" ]; then
    die "$HOME_DIR nao parece a particao HOME do goodluckOS (nao tem apps.puppy nem a pasta roms). Confira se escolheu a particao com rotulo HOME."
fi

# Calcula SHA-256 usando o utilitario disponivel (Linux, macOS ou BusyBox).
sha256_of() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | awk '{ print tolower($1) }'
    elif command -v shasum >/dev/null 2>&1; then
        shasum -a 256 "$1" | awk '{ print tolower($1) }'
    elif command -v openssl >/dev/null 2>&1; then
        openssl dgst -sha256 "$1" | awk '{ print tolower($NF) }'
    else
        return 1
    fi
}

# Em SSH como root, devolve os arquivos ao usuario player. Na particao FAT32
# (HOME) o chown/chmod pode nao ter efeito; as permissoes vem da montagem.
PLAYER_UID="$(id -u player 2>/dev/null || echo 1000)"
PLAYER_GID="$(id -g player 2>/dev/null || echo 1000)"
fix_owner() {
    if [ "$(id -u)" = "0" ] && [ "$HOME_DIR" = "/home/player" ]; then
        chown "$PLAYER_UID:$PLAYER_GID" "$@" 2>/dev/null || true
    fi
}

# Remove o bloco marcado pelo proprio instalador e qualquer [ENTRY] antigo com
# o nosso NAME. As demais entradas de apps.puppy sao preservadas.
remove_entry() {
    bom="$(printf '\357\273\277')"
    LC_ALL=C awk -v begin="$MARK_BEGIN" -v end="$MARK_END" -v name="$APP_NAME" -v legacy="$LEGACY_APP_NAME" -v bom="$bom" '
        function flush() {
            if (buf == "") return
            if (!skip) printf "%s", buf
            buf = ""
            skip = 0
        }
        {
            # UTF-8 BOM no inicio do arquivo (ex.: salvo pelo Bloco de Notas)
            # impede o parser do Puppy de enxergar a primeira entrada; removemos.
            if (NR == 1 && length($0) >= 3 && substr($0, 1, 3) == bom)
                $0 = substr($0, 4)
            clean = $0
            sub(/\r$/, "", clean)
            if (clean == begin) { flush(); inmark = 1; next }
            if (inmark) {
                if (clean == end) inmark = 0
                next
            }
            if (clean ~ /^[ \t]*\[/) {
                flush()
                inentry = (clean ~ /^[ \t]*\[ENTRY\][ \t]*$/)
                buf = $0 ORS
                next
            }
            buf = buf $0 ORS
            if (inentry && (clean ~ ("^[ \t]*NAME=" name "[ \t]*$") ||
                            clean ~ ("^[ \t]*NAME=" legacy "[ \t]*$"))) skip = 1
        }
        END { flush() }
    ' "$1" > "$2"
}

if [ "$ACTION" = "uninstall" ]; then
    [ -d "$HOME_DIR" ] || die "$HOME_DIR nao existe."
    changed=0
    if [ -f "$APPS_FILE" ]; then
        TMP_APPS="$WORK_DIR/apps.puppy.tmp"
        remove_entry "$APPS_FILE" "$TMP_APPS"
        if ! cmp -s "$APPS_FILE" "$TMP_APPS"; then
            backup="$(mktemp "$APPS_FILE.bak.$(date +%Y%m%d%H%M%S).XXXXXX")"
            cp "$APPS_FILE" "$backup"
            chmod 644 "$backup" 2>/dev/null || true
            fix_owner "$backup"
            chmod 644 "$TMP_APPS" 2>/dev/null || true
            fix_owner "$TMP_APPS"
            mv -f "$TMP_APPS" "$APPS_FILE"
            TMP_APPS=""
            echo "Atalho removido de $APPS_FILE (backup: $backup)."
            changed=1
        else
            rm -f "$TMP_APPS"
            TMP_APPS=""
            echo "Nenhum atalho do glosfiles em $APPS_FILE."
        fi
    fi
    if [ -f "$DEST_BIN" ]; then
        rm -f "$DEST_BIN"
        echo "Binario removido de $DEST_BIN."
        changed=1
    fi
    if [ -f "$DEST_DIR/icon.png" ]; then
        rm -f "$DEST_DIR/icon.png"
        changed=1
    fi
    # Nao seguir um possivel symlink em data/ (poderia apontar para fora).
    if [ ! -L "$DEST_DIR/data" ] && [ -d "$DEST_DIR/data" ] &&
       [ -f "$DEST_DIR/data/language" ]; then
        rm -f "$DEST_DIR/data/language"
        changed=1
    fi
    if [ ! -L "$DEST_DIR/data" ]; then
        rmdir "$DEST_DIR/data" 2>/dev/null || true
    fi
    rmdir "$DEST_DIR" 2>/dev/null || true
    if [ -d "$DEST_DIR" ]; then
        echo "Aviso: $DEST_DIR tem outros arquivos e foi mantida."
    fi
    if [ "$changed" = "0" ]; then
        echo "Nada para remover."
    fi
    exit 0
fi

# Localiza o binario no pacote (ou no checkout de desenvolvimento).
SRC_BIN=""
for candidate in \
    "$BASE_DIR/glosfiles/glosfiles" \
    "$BASE_DIR/glosfiles-armhf" \
    "$BASE_DIR/../dist/glosfiles-armhf" \
    "$BASE_DIR/dist/glosfiles-armhf"
do
    if [ -f "$candidate" ]; then
        SRC_BIN="$candidate"
        break
    fi
done
[ -n "$SRC_BIN" ] || die "binario nao encontrado. Extraia o pacote glosfiles-r36s.zip inteiro antes de rodar o instalador."

SRC_ICON=""
for candidate in \
    "$BASE_DIR/glosfiles/icon.png" \
    "$BASE_DIR/icon.png" \
    "$BASE_DIR/../packaging/icon.png"
do
    if [ -f "$candidate" ]; then
        SRC_ICON="$candidate"
        break
    fi
done
[ -n "$SRC_ICON" ] || die "icone nao encontrado. Extraia o pacote glosfiles-r36s.zip inteiro antes de rodar o instalador."

# Confere a integridade quando o pacote traz SHA256SUMS.
SUM_FILE=""
for candidate in "$BASE_DIR/SHA256SUMS" "$BASE_DIR/../SHA256SUMS"; do
    if [ -f "$candidate" ]; then
        SUM_FILE="$candidate"
        break
    fi
done
if [ -n "$SUM_FILE" ]; then
    expected="$(awk '$2 == "glosfiles/glosfiles" { print tolower($1); exit }' "$SUM_FILE")"
    [ -n "$expected" ] || die "SHA256SUMS nao contem a linha de glosfiles/glosfiles."
    actual="$(sha256_of "$SRC_BIN")" || die "nenhum utilitario de SHA-256 encontrado (sha256sum, shasum ou openssl)."
    [ "$actual" = "$expected" ] || die "o binario nao confere com SHA256SUMS. Copie o pacote novamente."
    echo "Integridade conferida (SHA-256)."
else
    echo "Aviso: SHA256SUMS ausente; integridade do binario nao verificada."
fi

# Instala o binario de forma atomica: uma interrupcao nao deixa um executavel
# pela metade no lugar do anterior.
mkdir -p "$DEST_DIR"
chmod 755 "$DEST_DIR" 2>/dev/null || true
TMP_BIN="$WORK_DIR/glosfiles.new"
cp "$SRC_BIN" "$TMP_BIN"
chmod 755 "$TMP_BIN" 2>/dev/null || true
fix_owner "$DEST_DIR" "$TMP_BIN"
mv -f "$TMP_BIN" "$DEST_BIN"
TMP_BIN=""
fix_owner "$DEST_BIN"

TMP_ICON="$WORK_DIR/icon.new"
cp "$SRC_ICON" "$TMP_ICON"
chmod 644 "$TMP_ICON" 2>/dev/null || true
fix_owner "$TMP_ICON"
mv -f "$TMP_ICON" "$DEST_DIR/icon.png"
TMP_ICON=""
fix_owner "$DEST_DIR/icon.png"

# Monta o novo apps.puppy em um temporario e so troca no final.
TMP_APPS="$WORK_DIR/apps.puppy.tmp"
if [ -f "$APPS_FILE" ]; then
    remove_entry "$APPS_FILE" "$TMP_APPS"
else
    : > "$TMP_APPS"
fi
if [ -s "$TMP_APPS" ]; then
    # Remove linhas em branco no final para que rodar o instalador de novo
    # produza exatamente o mesmo arquivo, sem acumular espacos.
    TMP_TRIM="$WORK_DIR/apps.puppy.trim"
    awk '
        /^[ \t\r]*$/ { blanks++; next }
        { while (blanks > 0) { print ""; blanks-- } print }
    ' "$TMP_APPS" > "$TMP_TRIM"
    mv -f "$TMP_TRIM" "$TMP_APPS"
    TMP_TRIM=""
    if [ -s "$TMP_APPS" ]; then
        printf '\n' >> "$TMP_APPS"
    fi
fi
{
    printf '%s\n' "$MARK_BEGIN"
    printf '[ENTRY]\n'
    printf 'CATEGORY=Applications\n'
    printf 'NAME=%s\n' "$APP_NAME"
    printf 'DESCRIPTION=%s\n' "$APP_DESCRIPTION"
    printf 'TERMINAL=1\n'
    printf 'COMMAND=%s\n' "$TARGET_HOME/glosfiles/glosfiles"
    printf 'ICON=%s/glosfiles/icon.png\n' "$TARGET_HOME"
    printf '%s\n' "$MARK_END"
} >> "$TMP_APPS"

if [ -f "$APPS_FILE" ] && cmp -s "$TMP_APPS" "$APPS_FILE"; then
    rm -f "$TMP_APPS"
    TMP_APPS=""
    echo "Atalho ja estava atualizado em $APPS_FILE."
else
    if [ -f "$APPS_FILE" ]; then
        backup="$(mktemp "$APPS_FILE.bak.$(date +%Y%m%d%H%M%S).XXXXXX")"
        cp "$APPS_FILE" "$backup"
        chmod 644 "$backup" 2>/dev/null || true
        fix_owner "$backup"
        echo "Backup do menu: $backup"
    fi
    chmod 644 "$TMP_APPS" 2>/dev/null || true
    fix_owner "$TMP_APPS"
    mv -f "$TMP_APPS" "$APPS_FILE"
    TMP_APPS=""
    echo "Atalho adicionado em $APPS_FILE."
fi

if [ "$HOME_OPTION" = "sd" ]; then
    echo "Instalando no cartao montado em $HOME_DIR (atalho para /home/player/glosfiles/glosfiles)."
fi
echo "Instalado em $DEST_BIN"
echo "Abra o menu do Puppy de novo (ou reinicie o console) e escolha Applications > glosfiles."
echo "Para remover depois: sh \"$0\" --uninstall$(if [ "$HOME_OPTION" = "sd" ]; then printf ' --sd "%s"' "$HOME_DIR"; elif [ "$HOME_OPTION" = "home" ]; then printf ' --home "%s"' "$HOME_DIR"; fi)"
