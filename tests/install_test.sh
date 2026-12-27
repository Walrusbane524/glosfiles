#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
# Testa o instalador em pastas temporarias, sem tocar em /home/player.
set -eu

ROOT="$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/glosfiles-install-test-XXXXXX")"
trap 'rm -rf "$TMP"' 0 1 2 15
STAGE="$TMP/pkg/glosfiles-r36s"
mkdir -p "$STAGE/glosfiles"

fail() {
    echo "FALHA install: $*" >&2
    exit 1
}

count_name() {
    [ -f "$1" ] || { echo 0; return; }
    grep -c '^NAME=glosfiles$' "$1" 2>/dev/null || true
}

count_backups() {
    n=0
    for f in "$1"/apps.puppy.bak.*; do
        [ -e "$f" ] || continue
        n=$((n + 1))
    done
    printf '%s\n' "$n"
}

make_payload() {
    printf '#!/bin/sh\necho %s\n' "$1" > "$STAGE/glosfiles/glosfiles"
    chmod 755 "$STAGE/glosfiles/glosfiles"
    ( cd "$STAGE" && sha256sum glosfiles/glosfiles > SHA256SUMS )
}

cp "$ROOT/packaging/instalar-no-console.sh" "$STAGE/instalar-no-console.sh"
cp "$ROOT/packaging/icon.png" "$STAGE/glosfiles/icon.png"
make_payload versao-1

# 1. Instalacao sobre um apps.puppy existente, sem quebra de linha no final.
HOME1="$TMP/home1"
mkdir -p "$HOME1"
printf '[ENTRY]\nCATEGORY=Tools\nNAME=Outro App\nCOMMAND=outro' > "$HOME1/apps.puppy"
sh "$STAGE/instalar-no-console.sh" --home "$HOME1" > "$TMP/out1.log"
cmp -s "$STAGE/glosfiles/glosfiles" "$HOME1/glosfiles/glosfiles" || fail "binario nao foi copiado"
[ -x "$HOME1/glosfiles/glosfiles" ] || fail "binario sem permissao de execucao"
cmp -s "$STAGE/glosfiles/icon.png" "$HOME1/glosfiles/icon.png" || fail "icone nao foi copiado"
[ "$(count_name "$HOME1/apps.puppy")" = "1" ] || fail "entrada propria deveria aparecer uma vez"
grep -q '^NAME=glosfiles$' "$HOME1/apps.puppy" || fail "nome do app deveria ser glosfiles"
grep -q '^DESCRIPTION=Browse and manage files with the gamepad$' "$HOME1/apps.puppy" || fail "descricao do app deveria estar em ingles"
grep -q '^NAME=Outro App$' "$HOME1/apps.puppy" || fail "entrada de outro app foi perdida"
grep -q '^COMMAND=outro$' "$HOME1/apps.puppy" || fail "comando de outro app foi alterado"
grep -q "^COMMAND=$HOME1/glosfiles/glosfiles$" "$HOME1/apps.puppy" || fail "comando do app incorreto"
grep -q "^ICON=$HOME1/glosfiles/icon.png$" "$HOME1/apps.puppy" || fail "icone do app incorreto"
grep -q '^TERMINAL=1$' "$HOME1/apps.puppy" || fail "TERMINAL=1 ausente"
grep -q '^CATEGORY=Apps$' "$HOME1/apps.puppy" || fail "categoria Apps ausente (linha Apps da main do goodluckOS)"
grep -q '^CATEGORY=Applications$' "$HOME1/apps.puppy" && fail "categoria Applications antiga nao deveria ser gravada"
[ "$(count_backups "$HOME1")" = "1" ] || fail "deveria haver um backup"
grep -q '^# glosfiles: inicio$' "$HOME1/apps.puppy" || fail "marcador inicial ausente"
grep -q '^# glosfiles: fim$' "$HOME1/apps.puppy" || fail "marcador final ausente"
if ls -d "$HOME1"/.glosfiles-install.* >/dev/null 2>&1; then
    fail "pasta temporaria do instalador ficou para tras"
fi

# 2. Rodar de novo nao duplica entrada nem cria backup novo.
before="$(count_backups "$HOME1")"
sh "$STAGE/instalar-no-console.sh" --home "$HOME1" > "$TMP/out2.log"
[ "$(count_name "$HOME1/apps.puppy")" = "1" ] || fail "instalacao repetida duplicou a entrada"
[ "$(count_backups "$HOME1")" = "$before" ] || fail "instalacao sem mudanca criou backup"
grep -q 'ja estava atualizado' "$TMP/out2.log" || fail "nao informou que o atalho ja estava atualizado"

# 3. Atualizacao troca binario/icone e preserva a entrada unica e o idioma salvo.
make_payload versao-2
mkdir -p "$HOME1/glosfiles/data"
printf 'en\n' > "$HOME1/glosfiles/data/language"
sh "$STAGE/instalar-no-console.sh" --home "$HOME1" > "$TMP/out3.log"
cmp -s "$STAGE/glosfiles/glosfiles" "$HOME1/glosfiles/glosfiles" || fail "atualizacao nao trocou o binario"
cmp -s "$STAGE/glosfiles/icon.png" "$HOME1/glosfiles/icon.png" || fail "atualizacao nao manteve o icone"
[ "$(cat "$HOME1/glosfiles/data/language")" = "en" ] || fail "atualizacao apagou o idioma salvo"
[ "$(count_name "$HOME1/apps.puppy")" = "1" ] || fail "atualizacao duplicou a entrada"
"$HOME1/glosfiles/glosfiles" | grep -q '^versao-2$' || fail "binario atualizado nao executa"

# 4. Hash errado nao substitui o binario bom.
cp "$HOME1/apps.puppy" "$TMP/apps.antes"
printf '#!/bin/sh\necho adulterado\n' > "$STAGE/glosfiles/glosfiles"
if sh "$STAGE/instalar-no-console.sh" --home "$HOME1" > "$TMP/out4.log" 2>&1; then
    fail "instalador aceitou binario com hash errado"
fi
grep -q 'SHA256SUMS' "$TMP/out4.log" || fail "erro de hash nao foi explicado"
"$HOME1/glosfiles/glosfiles" | grep -q '^versao-2$' || fail "binario bom foi substituido apos falha de hash"
cmp -s "$HOME1/apps.puppy" "$TMP/apps.antes" || fail "apps.puppy mudou apos falha de hash"

# 5. Desinstalar remove o nosso bloco, o binario, o icone e o idioma salvo.
make_payload versao-2
mkdir -p "$HOME1/glosfiles/data"
printf 'pt\n' > "$HOME1/glosfiles/data/language"
sh "$STAGE/instalar-no-console.sh" --uninstall --home "$HOME1" > "$TMP/out5.log"
[ ! -e "$HOME1/glosfiles/glosfiles" ] || fail "binario nao foi removido"
[ ! -e "$HOME1/glosfiles/icon.png" ] || fail "icone nao foi removido"
[ ! -e "$HOME1/glosfiles/data/language" ] || fail "idioma salvo nao foi removido"
[ ! -d "$HOME1/glosfiles" ] || fail "pasta do app ficou para tras"
[ "$(count_name "$HOME1/apps.puppy")" = "0" ] || fail "entrada propria nao foi removida"
grep -q '^NAME=Outro App$' "$HOME1/apps.puppy" || fail "desinstalacao removeu outro app"
grep -q '^# glosfiles: inicio$' "$HOME1/apps.puppy" && fail "marcador inicial ficou para tras"
grep -q '^# glosfiles: fim$' "$HOME1/apps.puppy" && fail "marcador final ficou para tras"

# 5b. Desinstalar nao segue symlink em glosfiles/data para fora da pasta.
HOME6="$TMP/home6"
OUT6="$TMP/fora-data"
mkdir -p "$HOME6/glosfiles" "$OUT6"
printf 'en\n' > "$OUT6/language"
ln -s "$OUT6" "$HOME6/glosfiles/data"
sh "$STAGE/instalar-no-console.sh" --uninstall --home "$HOME6" > "$TMP/out5b.log"
[ -f "$OUT6/language" ] || fail "desinstalacao seguiu symlink em data/ e apagou arquivo de fora"
[ -L "$HOME6/glosfiles/data" ] || fail "desinstalacao mexeu no symlink data/"

# 6. Instalacao limpa em HOME sem apps.puppy.
HOME2="$TMP/home2"
mkdir -p "$HOME2"
sh "$STAGE/instalar-no-console.sh" --home "$HOME2" > "$TMP/out6.log"
[ "$(count_name "$HOME2/apps.puppy")" = "1" ] || fail "apps.puppy nao foi criado"
[ "$(count_backups "$HOME2")" = "0" ] || fail "nao deveria haver backup sem arquivo anterior"

# 7. Bloco antigo sem marcadores e atualizado, sem duplicar.
HOME3="$TMP/home3"
mkdir -p "$HOME3"
cat > "$HOME3/apps.puppy" <<'EOF'
[ENTRY]
CATEGORY=Applications
NAME=Explorador de Arquivos
TERMINAL=1
COMMAND=/caminho/antigo/glosfiles
ICON=/usr/share/icons/glos-logo.png

[ENTRY]
CATEGORY=Games
NAME=Outro Jogo
COMMAND=jogo
EOF
sh "$STAGE/instalar-no-console.sh" --home "$HOME3" > "$TMP/out7.log"
[ "$(count_name "$HOME3/apps.puppy")" = "1" ] || fail "bloco antigo foi duplicado"
grep -q '^NAME=Explorador de Arquivos$' "$HOME3/apps.puppy" && fail "nome antigo nao foi migrado para glosfiles"
grep -q '^COMMAND=/caminho/antigo/glosfiles$' "$HOME3/apps.puppy" && fail "comando antigo nao foi atualizado"
grep -q "^COMMAND=$HOME3/glosfiles/glosfiles$" "$HOME3/apps.puppy" || fail "comando novo ausente"
grep -q "^ICON=$HOME3/glosfiles/icon.png$" "$HOME3/apps.puppy" || fail "icone antigo nao foi atualizado"
grep -q '^CATEGORY=Apps$' "$HOME3/apps.puppy" || fail "bloco migrado nao foi para a categoria Apps"
grep -q '^CATEGORY=Applications$' "$HOME3/apps.puppy" && fail "bloco antigo ficou na categoria Applications"
grep -q '^NAME=Outro Jogo$' "$HOME3/apps.puppy" || fail "bloco antigo removeu outro jogo"
# Desinstalar o formato antigo ja migrado tambem deve funcionar.
sh "$STAGE/instalar-no-console.sh" --uninstall --home "$HOME3" > "$TMP/out8.log"
[ "$(count_name "$HOME3/apps.puppy")" = "0" ] || fail "desinstalacao deixou entrada"
grep -q '^NAME=Outro Jogo$' "$HOME3/apps.puppy" || fail "desinstalacao removeu outro jogo"

# 7b. apps.puppy com BOM UTF-8 e CRLF e bloco antigo e migrado sem duplicar.
HOME5="$TMP/home5"
mkdir -p "$HOME5"
printf '\357\273\277[ENTRY]\r\nCATEGORY=Applications\r\nNAME=Explorador de Arquivos\r\nTERMINAL=1\r\nCOMMAND=/caminho/antigo/glosfiles\r\nICON=/usr/share/icons/glos-logo.png\r\n\r\n[ENTRY]\r\nCATEGORY=Games\r\nNAME=Outro Jogo\r\nCOMMAND=jogo\r\n' > "$HOME5/apps.puppy"
sh "$STAGE/instalar-no-console.sh" --home "$HOME5" > "$TMP/out7b.log"
[ "$(count_name "$HOME5/apps.puppy")" = "1" ] || fail "apps.puppy com BOM/CRLF duplicou a entrada"
grep -q '^NAME=Explorador de Arquivos' "$HOME5/apps.puppy" && fail "nome antigo com BOM/CRLF nao foi migrado"
grep -q '^COMMAND=/caminho/antigo/glosfiles' "$HOME5/apps.puppy" && fail "bloco antigo com BOM/CRLF nao foi atualizado"
grep -q '^NAME=Outro Jogo' "$HOME5/apps.puppy" || fail "bloco antigo com BOM/CRLF removeu outro jogo"
if [ "$(head -c 3 "$HOME5/apps.puppy")" = "$(printf '\357\273\277')" ]; then
    fail "BOM UTF-8 ficou no apps.puppy migrado"
fi

# 8. Opcao invalida falha sem alterar nada.
if sh "$STAGE/instalar-no-console.sh" --home "$HOME2" --opcao-invalida > "$TMP/out9.log" 2>&1; then
    fail "opcao invalida foi aceita"
fi
[ "$(count_name "$HOME2/apps.puppy")" = "1" ] || fail "opcao invalida alterou o menu"

# 9. --sd instala no cartao montado no PC e grava o caminho do console no atalho.
HOME4="$TMP/cartao-home"
mkdir -p "$HOME4/roms"
cat > "$HOME4/apps.puppy" <<'EOF'
[ENTRY]
CATEGORY=Games
NAME=Outro Jogo
COMMAND=jogo
EOF
sh "$STAGE/instalar-no-console.sh" --sd "$HOME4" > "$TMP/out10.log"
cmp -s "$STAGE/glosfiles/glosfiles" "$HOME4/glosfiles/glosfiles" || fail "--sd nao copiou o binario"
[ "$(count_name "$HOME4/apps.puppy")" = "1" ] || fail "--sd nao adicionou a entrada"
grep -q '^COMMAND=/home/player/glosfiles/glosfiles$' "$HOME4/apps.puppy" || fail "--sd gravou caminho do PC no atalho"
grep -q "$HOME4" "$HOME4/apps.puppy" && fail "--sd vazou o caminho montado para apps.puppy"
grep -q '^NAME=Outro Jogo$' "$HOME4/apps.puppy" || fail "--sd removeu outro jogo"
grep -q '^TERMINAL=1$' "$HOME4/apps.puppy" || fail "--sd nao gravou TERMINAL=1"
grep -q '^CATEGORY=Apps$' "$HOME4/apps.puppy" || fail "--sd nao gravou CATEGORY=Apps"
grep -q '^ICON=/home/player/glosfiles/icon.png$' "$HOME4/apps.puppy" || fail "--sd gravou icone errado"
cmp -s "$STAGE/glosfiles/icon.png" "$HOME4/glosfiles/icon.png" || fail "--sd nao copiou o icone"
# Rodar de novo pelo cartao nao duplica nem cria backup extra.
before="$(count_backups "$HOME4")"
sh "$STAGE/instalar-no-console.sh" --sd "$HOME4" > "$TMP/out11.log"
[ "$(count_name "$HOME4/apps.puppy")" = "1" ] || fail "--sd repetido duplicou a entrada"
[ "$(count_backups "$HOME4")" = "$before" ] || fail "--sd repetido criou backup"
[ "$(count_backups "$HOME4")" = "1" ] || fail "--sd deveria criar um backup do menu"

# 10. --sd recusa pasta que nao parece a particao HOME.
HOME5="$TMP/cartao-errado"
mkdir -p "$HOME5/boot"
if sh "$STAGE/instalar-no-console.sh" --sd "$HOME5" > "$TMP/out12.log" 2>&1; then
    fail "--sd aceitou pasta sem apps.puppy nem roms"
fi
[ ! -e "$HOME5/glosfiles/glosfiles" ] || fail "--sd copiou binario para pasta errada"
[ ! -e "$HOME5/apps.puppy" ] || fail "--sd criou menu em pasta errada"

# 11. Desinstalar pelo cartao remove so o nosso bloco e o binario.
sh "$STAGE/instalar-no-console.sh" --uninstall --sd "$HOME4" > "$TMP/out13.log"
[ ! -e "$HOME4/glosfiles/glosfiles" ] || fail "--sd --uninstall nao removeu o binario"
[ "$(count_name "$HOME4/apps.puppy")" = "0" ] || fail "--sd --uninstall deixou a entrada"
grep -q '^NAME=Outro Jogo$' "$HOME4/apps.puppy" || fail "--sd --uninstall removeu outro jogo"

# 12. --sd e --home juntos sao recusados sem alterar nada.
if sh "$STAGE/instalar-no-console.sh" --sd "$HOME4" --home "$HOME2" > "$TMP/out14.log" 2>&1; then
    fail "instalador aceitou --sd e --home juntos"
fi
[ ! -e "$HOME4/glosfiles/glosfiles" ] || fail "opcoes conflitantes alteraram o cartao"
[ "$(count_name "$HOME2/apps.puppy")" = "1" ] || fail "opcoes conflitantes alteraram a pasta de teste"

echo "PASS install: instalacao, atualizacao, hash, desinstalacao, migracao e cartao SD"
