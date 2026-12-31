# AGENTS.md - glosfiles

Explorador de arquivos em modo texto para o R36S com goodluckOS. Guia curto para
quem for mexer no codigo; o passo a passo do usuario esta no `README.md` (ingles)
e no `README.pt-BR.md` (portugues), somente com a instalacao pelo App Installer.
Os metodos alternativos ficam em `INSTALL-ALTERNATIVE.md` e
`INSTALL-ALTERNATIVE.pt-BR.md`; o changelog fica em `CHANGELOG.md` e
`CHANGELOG.pt-BR.md`.

## Mapa

- `src/`: C++17 sem ncurses/SDL. `fsops` (copiar/mover/apagar/renomear), `policy`
  (area gravavel), `textview` (deteccao/decodificacao de texto e quebra de linhas),
  `zipops` (ZIP stored/Deflate: listar e extrair sem biblioteca externa),
  `app` (telas, acoes, leitor, letreiro e linha de ociosidade), `i18n`
  (`Lang`, `tr(pt,en)`, `parse`), `canvas`/`keyboard`/`input` (terminal e gamepad),
  `main` (flags, idioma salvo e loop).
- `tests/`: `tests.cpp` (unitarios), `pty_test.py` (ponta a ponta em pseudo-terminal),
  `install_test.sh` (instalador em HOME temporaria), `app_zip_test.py` (regras do
  App Installer), `app_installer_real_test.py` (leitor C++ real do App Installer
  na main do goodluckOS, commit 078c829), `check_version.py` (consistencia de versao).
- `scripts/`: `build-armhf.sh` (Zig 0.17.1 ou `arm-linux-gnueabihf-g++`),
  `package.sh` (pacote padrao do App Installer e pacote classico alternativo em
  `dist/`, fora do Git) e `make_icon.py` (gera `packaging/icon.png`).
- `packaging/`: instalador classico POSIX, `apps.puppy.entry` (com
  `CATEGORY=Apps`), `app.puppy` + `icon.png` (pasta 48x48) do App Installer e
  arquivos opcionais do Buildroot.
- `.github/`: CI e template de PR com o portao de revisao.
- Documentacao: `README.md`/`README.pt-BR.md` (instalacao somente pelo App Installer),
  `INSTALL-ALTERNATIVE.md`/`INSTALL-ALTERNATIVE.pt-BR.md` (instalador classico e metodos
  alternativos), `CHANGELOG.md`/`CHANGELOG.pt-BR.md` (changelog) e `REVISAO.md`.
- `LICENSE`: GNU GPL versao 2 apenas (`GPL-2.0-only`), incluida nos dois pacotes.

## Invariantes

- Licenca `GPL-2.0-only`: manter `LICENSE` nos pacotes classico, do App Installer e do
  Buildroot, avisos SPDX/copyright nos fontes/scripts/testes/pacotes. Nao ha mais patch
  do launcher: a main do goodluckOS ja traz a linha `Apps` e o App Installer.
- Metodo padrao de instalacao no goodluckOS atual: App Installer (`glosfiles.zip`, copiado
  para `HOME/apps`); `update.zip` tem o mesmo layout e atualiza uma instalacao existente
  preservando `data/`; o instalador classico (`glosfiles-r36s.zip`) e alternativa para builds
  sem o App Installer. Manter isso explicito na release e nos guias dos pacotes. O
  `README.md` e o `README.pt-BR.md` citam somente o metodo pelo App Installer; os metodos
  alternativos ficam em `INSTALL-ALTERNATIVE.md`/`INSTALL-ALTERNATIVE.pt-BR.md`, e o
  changelog em `CHANGELOG.md`/`CHANGELOG.pt-BR.md`.
- Binario armhf estatico, hard-float, Cortex-A7, sem bibliotecas novas no console.
- Escrita permitida so em `/home/player` e `/media/external` montado; nunca derivar
  a area gravavel de `$HOME` (desenvolvimento usa `--allow-write` explicito).
- Operacoes nao seguem symlink; o componente final e trocado por `rename`/`unlink`.
  Confirmacao de operacao no TF-2 guarda e revalida a identidade da montagem.
- FAT32/exFAT: temporario com nome curto no mesmo diretorio, nomes ate 255 bytes,
  sem caracteres proibidos, limite de 64 niveis para copiar/apagar.
- Lapso de `readdir` e sempre erro, nunca fim de pasta. O seam
  `fsops_test::setReaddirErrorHook` existe so para os testes injetarem `EIO`.
- Terminal 80x30 (fallback 60x20); `Canvas` neutraliza bytes de controle; `SIGTERM`
  restaura o terminal. No evdev, o botao fisico A chega como `BTN_B` no goodluckOS.
- Instalador classico e POSIX `sh` (testado com `sh`, `dash` e BusyBox); o comando
  do App Installer `./glosfiles` roda com a pasta do app como diretorio atual e
  `TERMINAL=1`. Ele instala `glosfiles/icon.png` (pasta 48x48 como os icones do sistema,
  traco #D2D2D2 sobre transparente); o launcher desenha ate 192x128 no tamanho original e
  corta icones maiores para preencher o tile. O atalho
  classico grava `CATEGORY=Apps`, o mesmo nome que o launcher da main usa para a
  linha Apps (`kAppsCategory = "Apps"` em `puppy.cpp`), logo abaixo de System.
- Interface PT/EN no mesmo binario: todo texto visivel passa por `T(pt,en)` em
  `app.cpp` ou `i18n::tr(lang, pt, en)` em `fsops`/`policy`/`keyboard`/`main`; `Lang::Pt` e o
  padrao das APIs/testes. O menu Start alterna e salva em `data/language` dentro
  da pasta do app; `--lang`/`GLOSFILES_LANG` tem prioridade; sem nada, le
  `LC_ALL`/`LC_MESSAGES`/`LANG` e cai em portugues.
- Nome selecionado usa letreiro (pausa, rola uma coluna por 120 ms, pausa no fim)
  apenas quando passa da largura; a linha de ociosidade mostra tipo/tamanho/data
  quando nao ha mensagem. O loop redesenha animacao a cada ~80 ms so nesse caso.
- Rolagem: o loop de entrada acorda a cada 10 ms enquanto uma direcao esta segurada; a repeticao
  comeca em 350 ms, repete a cada 60 ms e acelera para 25 ms apos 6 passos; L1/R1 paginam.
- Leitor somente leitura: A em arquivo regular/symlink para arquivo abre `Mode::Viewer`;
  aceita UTF-8 (BOM opcional), UTF-16 LE/BE (BOM ou ASCII sem BOM) e ANSI/Windows-1252,
  recusa binarios (NUL/controles, inclusive C1), limita a 16 MB e 100.000 linhas visuais,
  quebra linhas na largura, libera a memoria ao fechar e fecha com B; nunca grava no arquivo.
- ZIP sem dependencia externa: o menu Start oferece apenas **Extrair ZIP**; extrai stored e
  Deflate (blocos fixos e dinamicos), confere CRC e tamanho, recusa caminho absoluto, `..`,
  barra invertida, nomes duplicados (inclusive so por caixa), symlink, senha, ZIP64 e outros
  metodos; nunca
  sobrescreve e limpa temporarios em erro ou cancelamento. `createZip` permanece como utilitario
  interno usado pelos testes, sem entrada no menu.

## Comandos

- `make check-version`: confere a versao nos 8 arquivos documentados (10 pontos com os
  exemplos de `app.puppy` e as duas versoes do README).
- `make check`: unitarios + PTY + instalador com `sh`.
- `make test-sanitize`: unitarios e PTY com ASan + UBSan.
- `make test-busybox`: instalador com `sh` e utilitarios BusyBox (precisa `busybox`).
- `make verify-all`: roda os quatro acima e, se houver QEMU e compilador ARM
  (`ZIG=...` ou no PATH), gera o pacote e roda `make check-app-zip`.
- `make check-app-zip [QEMU=...] [ZIG=...]`: gera `dist/glosfiles.zip`, `dist/update.zip`
  e `dist/glosfiles-r36s.zip` e os valida pelas regras replicadas (inclusive
  `icon.png` exatamente 48x48), roda o
  binario sob QEMU se `qemu-arm-static` estiver no PATH/`QEMU` e compila o leitor
  real do App Installer na main (commit 078c829). Sem QEMU, avisa e valida sem
  executar o binario ARM.
- A ordem da linha `Apps` logo abaixo de `System` pertence ao launcher do
  goodluckOS: a main (com o App Installer, PR #103) reconhece a categoria `Apps`
  e a coloca ali; o instalador classico so precisa gravar `CATEGORY=Apps` em
  `apps.puppy` (em builds antigos do goodluckOS a linha aparece no fim). Nao ha
  patch do launcher no repositorio.
- Requisitos extras dos pacotes/testes: `zip`, `unzip`, `file`, `zlib1g-dev`,
  `busybox`, `qemu-arm-static`, `shellcheck` e rede para baixar o
  `app-installer.cpp` fixado (ou `--source CAMINHO`).

## Ancora do App Installer (PR #103 na main)

- PR: `https://github.com/CodeZombie/goodluckOS/pull/103` (mergeado na main em
  2026-12-27; o topo do PR era `a7c9b18e14bdb46e25bd65d7373902e645c5ac12`, fork
  `muhammedbyk/goodluckOS`, branch `appInstaller`)
- Commit fixado na main: `078c829924f59c08a37246c48005c432fcc035b1`
- Arquivo: `rootfs/package/app-installer/app-installer.cpp`
- SHA-256 do arquivo: `b609a769820bfb6b209fa1940bf7c79e8af4babf1110c903df3de7302c7c3b46`
  (identico ao head revisado do PR)

`tests/app_installer_real_test.py` baixa esse arquivo do commit da main, confere o
SHA-256, extrai os trechos reais de leitura/inspecao e compila um harness com zlib.
Se o arquivo mudar, atualize a ancora nos dois testes (`app_zip_test.py` e
`app_installer_real_test.py`) e neste arquivo; nao afrouxe o SHA-256 sem revisar o
diff.

## Riscos aceitos e pendencias

Leia antes de fechar mudancas: `REVISAO.md` (tabela de achados, riscos residuais),
`README.md`/`README.pt-BR.md` e `INSTALL-ALTERNATIVE.md`/`INSTALL-ALTERNATIVE.pt-BR.md`
(secao de limitacoes e o que falta verificar no aparelho real).
Pontos que continuam sem prova: R36S fisico (gamepad, `tty1`, SD, TF-2), FAT32 real,
tela do App Installer/launcher da main, build completo via Buildroot. Nao declare
esses itens como verificados.

## Portao de revisao (obrigatorio antes de entregar)

Vale para qualquer mudanca que toque sistema de arquivos (`src/fsops.*`,
`src/policy.*`), terminal/entrada (`src/canvas.*`, `src/keyboard.*`, `src/input.*`,
`src/app.*`) ou instalador/empacotamento (`packaging/**`, `scripts/**`,
`tests/install_test.sh`, `tests/app_zip_test.py`, `tests/app_installer_real_test.py`).
Antes de fechar a entrega ou abrir PR:

1. Rode `make verify-all` (ou `make check-version check test-sanitize test-busybox`
   e `make check-app-zip QEMU=... ZIG=...`). Teste obrigatorio que falhar ou for
   pulado sem justificativa bloqueia a entrega. Registre no PR/REVISAO o que nao
   pode ser testado aqui (ex.: hardware).
2. **Revisao independente, frente 1 - seguranca e correcao:** leia o diff e o
   codigo afetado procurando limpeza parcial em erro/cancelamento, falta de
   checagem de `readdir`/`errno`, follow de symlink, estouro de nome/tamanho,
   corrida na troca/remocao do TF-2, vazamento de recurso, UB e sanitizacao de
   sequencias de controle no terminal.
3. **Revisao independente, frente 2 - instalacao e especificacao:** confira cada
   afirmacao de `README.md`, `README.pt-BR.md`, `INSTALL-ALTERNATIVE*.md`, `CHANGELOG*.md`
   e `REVISAO.md` contra o codigo e os testes; valide o
   instalador com `sh`/`dash`/BusyBox (idempotencia, hash, desinstalacao, CRLF/BOM,
   menu ausente, `--sd`), o zip do App Installer (zip64/senha/link/traversal/CRC/
   icone/espaco) e a versao nos 8 arquivos com `make check-version`.
4. Checklist de casos limite a conferir quando o diff tocar a area: nomes de 1,
   240 e 255 bytes; `.`/`..`/ocultos; symlink solto, laco e fuga; sem espaco e sem
   permissao; `EIO` no meio de `readdir`; cancelar no meio da copia/movida; pasta
   ou symlink no destino; profundidade 64/65/67; hardlink e rename so de caixa;
   TF-2 removido/trocado antes do OK; UTF-8 invalido e C0/C1; 80x30 e 60x20;
   `SIGTERM`; A/B trocado; instalador interrompido e repetido; zip corrompido.
5. Achou defeito? Corrija, adicione regressao em `tests/`, atualize `REVISAO.md`
   e repita os passos 1 a 4. Nao feche com teste vermelho ou pendencia escondida.

## Versao e release

`make check-version` exige a mesma versao em: `src/main.cpp`, `packaging/app.puppy`,
`packaging/rootfs/package/glosfiles/glosfiles.mk`, `packaging/LEIA-ME.txt`,
`packaging/README.en.txt`, `README.md` e `README.pt-BR.md` (versao atual e exemplo de
`app.puppy`) e `REVISAO.md` (titulo).

Checklist de release: atualizar os 8 arquivos documentados e registrar a versao em
`CHANGELOG.md`/`CHANGELOG.pt-BR.md`, rodar `make verify-all` (e
`make check-app-zip QEMU=... ZIG=...`), criar commit e tag `vX.Y.Z`, enviar ao
GitHub e anexar na release `dist/glosfiles.zip`, `glosfiles.zip.sha256`, `update.zip`,
`update.zip.sha256`, `glosfiles-r36s.zip`, `glosfiles-r36s.zip.sha256` e
`dist/glosfiles-armhf`. Na release, deixe claro que `glosfiles.zip` (App Installer)
e o metodo padrao, `update.zip` atualiza preservando `data/` e `glosfiles-r36s.zip`
(instalador classico) e o alternativo. Sempre atualize a
release junto com a `main`; anote em `REVISAO.md` o que foi verificado, o que
ficou pendente e o retorno da validacao do dono no R36S fisico.
