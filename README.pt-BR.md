# glosfiles

Explorador de arquivos em modo texto, controlado pelo gamepad, para o **R36S com goodluckOS**.
Escrito em C++17, sem ncurses/SDL, com leitura direta de `/dev/input/event*`. O binário armhf é
estático: **instale o `glosfiles.zip` pelo App Installer do goodluckOS, sem rebuildar o sistema**.
A interface tem **português e inglês no mesmo binário**; não há duas versões do app para baixar
nem segunda cópia do executável.

- Repositório: <https://github.com/Walrusbane524/glosfiles>
- Versão atual: **1.5.0**
- English version: [README.md](README.md)
- Changelog: [CHANGELOG.pt-BR.md](CHANGELOG.pt-BR.md) (português) / [CHANGELOG.md](CHANGELOG.md) (inglês)
- Métodos alternativos de instalação: [INSTALL-ALTERNATIVE.pt-BR.md](INSTALL-ALTERNATIVE.pt-BR.md)
  (português) / [INSTALL-ALTERNATIVE.md](INSTALL-ALTERNATIVE.md) (inglês)
- Revisão de código e riscos conhecidos: [REVISAO.md](REVISAO.md)
- Licença: **GPL-2.0-only** ([LICENSE](LICENSE))
- Guia para quem mexe no código (invariantes, comandos e portão de revisão):
  [AGENTS.md](AGENTS.md)

## Instalação: App Installer (goodluckOS main)

O método padrão no goodluckOS atual é instalar o pacote `glosfiles.zip` pelo **App Installer**.
O pacote segue o formato de apps do goodluckOS
([PR #103](https://github.com/CodeZombie/goodluckOS/pull/103), mergeado na `main` em 2026-12-27 no
commit `078c829924f59c08a37246c48005c432fcc035b1`). Funciona em builds que já tenham o App
Installer e a linha **Apps** do launcher (a `main` desde esse merge).

1. Baixe `glosfiles.zip` na página de Releases e copie para a pasta `apps` da HOME
   (`/home/player/apps`; sem OTG, copie pela partição HOME do cartão TF-1 no leitor de cartões,
   sem extrair o zip).
2. No console, abra **System > App Installer**.
3. Selecione `glosfiles.zip` na aba de zips e confirme com **A** (o diálogo pede confirmação).
   O instalador confere o pacote inteiro (CRC de cada arquivo, nomes, espaço livre), extrai para
   `HOME/apps/glosfiles` e apaga o zip.
4. Volte ao launcher: o app aparece na linha **Apps** (logo abaixo de System) como
   **glosfiles**, com o ícone de pasta 48x48 no mesmo tamanho dos ícones do sistema. Para abrir,
   pressione **A**.
5. Para fechar: menu **Start > Sair**, ou **START + SELECT** (fecha qualquer app pelo `appctl`;
   o glosfiles trata o `SIGTERM` restaurando o terminal).

Para atualizar sem desinstalar e reinstalar tudo, use `update.zip` (ou `glosfiles.zip`): copie
para `HOME/apps` e selecione no App Installer; o instalador troca os arquivos do app e preserva
o `data/` existente, onde o glosfiles guarda o idioma escolhido (`data/language`). O `update.zip`
tem o mesmo layout do App Installer e também pode ser extraído sobre uma pasta `glosfiles/`
existente para atualizar os arquivos no lugar sem tocar em `data/`. A desinstalação remove a pasta
inteira do app. Desinstalar: no App Installer, na aba de apps instalados, escolha **glosfiles**.
Para builds do goodluckOS sem o App Installer, veja
[INSTALL-ALTERNATIVE.pt-BR.md](INSTALL-ALTERNATIVE.pt-BR.md).

O que o launcher faz com este pacote: `COMMAND=./glosfiles` roda com a pasta
`/home/player/apps/glosfiles` como diretório atual, via `appctl`, e `TERMINAL=1` entrega o
`/dev/tty1` ao app. O `app.puppy` do zip é (o arquivo de origem tem comentários no topo):

```ini
[ENTRY]
NAME=glosfiles
DESCRIPTION=Browse and manage files with the gamepad
COMMAND=./glosfiles
ICON=icon.png
VERSION=1.5.0
TERMINAL=1
```

O zip contém 4 arquivos (`app.puppy`, `icon.png` de 48x48, o binário ARM estático e
`LICENSE`). Ele foi
validado com as mesmas regras do leitor de zip do `app-installer.cpp` do App Installer (sem
zip64, senha, links ou caminhos fora da pasta; CRC de cada arquivo; ícone PNG), e o comando do
`app.puppy` foi executado a partir da pasta extraída, em emulação ARM. A âncora de versão do
instalador é o commit `078c829924f59c08a37246c48005c432fcc035b1` da `main` do goodluckOS (merge
do PR #103; o arquivo é idêntico ao head revisado `a7c9b18`).
`tests/app_installer_real_test.py` compila o leitor C++ real desse commit e confere o
`glosfiles.zip` (além de recusar um zip corrompido).

## Controles

| Ação | Gamepad | Teclado (testes no PC) |
| :--- | :--- | :--- |
| Mover seleção (segurar acelera) | D-pad / stick esquerdo | Setas |
| Abrir pasta / ler arquivo de texto / confirmar | A (físico) | Enter |
| Voltar / fechar leitor / cancelar | B (físico) | Esc |
| Copiar selecionado para o outro painel | X | X |
| Mover selecionado para o outro painel | Y | Y |
| Página anterior / próxima; rolar o leitor; mover o cursor no texto ao digitar | L1 / R1 (L / R) | Page Up / Page Down |
| Menu de locais | Select | Tab |
| Menu de ações / sair | Start | M |

O perfil oficial do gamepad no goodluckOS mapeia o **botão físico A** para `BTN_B` no evdev e o
B para `BTN_A`; o app segue esse perfil. Se os botões A/B estiverem invertidos no seu aparelho,
use `--swap-ab` no comando do atalho ou `GLOSFILES_SWAP_AB=1`.

### Menu Start

Copiar para o outro painel, mover para o outro painel, renomear, nova pasta, apagar,
**Extrair ZIP**, mostrar ocultos, locais, **idioma / language**, ajuda e sair.

### Idioma (português e inglês)

- Um único binário contém as duas interfaces (cerca de alguns KB de texto a mais, em vez de um
  segundo executável estático de ~680 KB e outra entrada no launcher).
- No menu **Start**, o item **Idioma / Language** alterna entre português e inglês na hora; a
  escolha fica salva em `data/language` dentro da pasta do app
  (`/home/player/apps/glosfiles/data/language`); o App Installer preserva esse arquivo na
  atualização.
- Também dá para fixar por linha de comando: `--lang pt`, `--lang en` ou `GLOSFILES_LANG=en`.
  A precedência é `--lang` > `GLOSFILES_LANG` > `data/language` salvo >
  `LC_ALL`/`LC_MESSAGES`/`LANG` (prefixo `en` ou `pt`) > português. `--help` também respeita
  `--lang`.
- Mensagens de erro do sistema de arquivos, teclado virtual, confirmações, ajuda e metadados
  são traduzidos junto com o restante da tela.

### Teclado virtual

- Números, letras, `- _ . /`, espaço, apagar, limpar, `<` / `>` ou L1 / R1 (botões L / R; Page Up /
  Page Down no teclado do PC) para mover o cursor no texto, OK e cancelar.
- O cursor de texto pisca durante a edição, para não ser confundido com letras.
- **SHIFT** alterna maiúsculas/minúsculas; **123 / ABC** alterna para a página de símbolos.
- Nomes inválidos são recusados com aviso: vazio, `.`, `..`, `/`, caracteres de controle e, em
  FAT/exFAT, `<>:"/\|?*`, ponto final e espaços nas pontas.

### Leitor de arquivos

Pressione **A** em um arquivo para abrir o leitor de texto somente leitura embutido. Ele não
altera o arquivo.

- Lê texto que o Notepad conseguiria exibir: UTF-8 (com ou sem BOM), UTF-16 LE/BE (com BOM e
  também texto ASCII em UTF-16 sem BOM) e ANSI/Windows-1252. Bytes UTF-8 inválidos depois de um
  BOM UTF-8 viram `?`; caracteres de controle são neutralizados para o terminal.
- Arquivos binários (bytes NUL ou muitos caracteres de controle) são recusados com mensagem de
  erro.
- CRLF e CR isolado viram LF; TAB expande para quatro espaços; linhas longas quebram na largura
  do terminal (80 ou 60 colunas), preservando parágrafos e quebrando palavras longas.
- **Cima/Baixo** rolam uma linha; **L1/R1** (Page Up / Page Down) rolam uma página; **B** fecha o
  leitor e volta para o painel com a mesma seleção. O título mostra o nome do arquivo e a faixa de
  linhas; arquivos vazios mostram `(arquivo vazio)`.
- Arquivos de até **16 MB** e **100.000 linhas visuais** são suportados; arquivos maiores são
  recusados para não carregar memória demais. O leitor é somente leitura: não há edição nem
  gravação.

## O que o app faz

- Dois painéis (A e B) com nome, tipo (`D` pasta, `F` arquivo, `L` link, `?` outro), tamanho, data
  e espaço livre do volume ativo.
- **Nome selecionado completo:** a linha `Selecionado:` mostra o nome inteiro; quando não cabe
  nos 80 caracteres, o texto rola como um letreiro (pausa no início, uma coluna a cada 120 ms,
  pausa no fim e recomeça) sem roubar linhas da lista. Se o nome cabe, fica parado.
- **Linha de ociosidade:** quando não há mensagem recente, a linha acima das dicas mostra tipo,
  tamanho e data de modificação do item selecionado (ou avisa que a pasta está vazia). A
  mensagem verde/vermelha de uma ação aparece no mesmo lugar e, ao mexer a seleção, os dados do
  item voltam.
- **Rolagem rápida:** segurar o D-pad ou o analógico repete após 350 ms, começa em um item a cada
  60 ms e acelera para um a cada 25 ms depois de seis passos, para atravessar pastas compridas
  rápido; **L1/R1** pulam uma página por vez.
- Operações de copiar, mover, apagar (com confirmação), renomear e criar pasta.
- Leitor de texto somente leitura aberto com **A** em um arquivo de texto legível; binários são
  recusados com mensagem clara.
- Extração de ZIP no menu **Start**: **Extrair ZIP** extrai o `.zip` selecionado na pasta atual
  (stored/Deflate, com CRC conferido e sem sobrescrever), com progresso e cancelamento. O menu
  não oferece compactar em ZIP.
- Atalhos para Home, ROMs, Saves e Estados do RetroArch, cartão TF-2 (quando montado) e raiz do
  sistema (somente leitura).
- Cópia com verificação de espaço, arquivo temporário oculto de nome curto, `fsync` e troca
  atômica. Em mover entre volumes diferentes, o destino é sincronizado antes de apagar a origem.
- Confirmações com **Cancelar** como padrão; FAT/exFAT não tem lixeira.
- Escrita permitida somente em `/home/player` e em `/media/external` montado. A área gravável
  padrão é fixa e não depende de `$HOME`. Para desenvolvimento, `--allow-write DIR` substitui as
  raízes padrão.
- O cartão TF-2 é monitorado: se for removido, os painéis voltam para Home, confirmações e
  teclados abertos sobre o cartão são cancelados e a montagem é revalidada antes de executar.

## Compilar e testar

Requisitos básicos no PC/servidor: `g++` com C++17, `make`, `python3` e `sha256sum`. Os testes
usam pastas temporárias do sistema (`TMPDIR` ou `/tmp`) e são removidos ao final.

Para os alvos completos, os pacotes e o CI, além dos básicos: `busybox` (instalador com BusyBox `sh`),
`shellcheck`, `zlib1g-dev` e rede para o teste do leitor real do App Installer baixar o
`app-installer.cpp` do commit fixado (ou use `--source CAMINHO`), mais `zip`, `unzip`, `file`,
Zig 0.17.1 (ou `g++-arm-linux-gnueabihf`) e `qemu-arm-static` para gerar e executar o binário ARM.

```sh
make check-version  # confere a versao igual nos arquivos documentados
make check          # testes unitarios + pty + instalador (sh)
make test-sanitize  # unitarios + pty com AddressSanitizer e UBSan
make test-busybox   # instalador com sh e utilitarios BusyBox
make verify-all     # tudo acima + pacote ARM/App Installer se houver QEMU e compilador ARM
make                # gera build/glosfiles (nativo, para testes)
make test           # somente os testes unitarios
make e2e            # teste de ponta a ponta em pseudo-terminal
make test-install   # instalador em HOME temporario
make check-app-zip  # gera o pacote ARM e valida dist/glosfiles.zip (App Installer)
```

`make verify-all` pula o pacote ARM com um aviso a menos que encontre **os dois**: `qemu-arm-static`
no `PATH` (ou `QEMU=...`) **e** um compilador ARM (`ZIG=...` ou `zig`/`arm-linux-gnueabihf-g++` no
`PATH`). Para gerar o binário ARM estático e os pacotes:

```sh
ZIG=/caminho/para/zig make package
# ou: ./scripts/build-armhf.sh   e   ./scripts/package.sh
```

O script usa **Zig 0.17.1** com alvo `arm-linux-musleabihf` (Cortex-A7). Se não houver Zig,
tenta `arm-linux-gnueabihf-g++`. Os dois caminhos compilam com `-Wall -Wextra -Wpedantic -Werror`
(assim como o `make` nativo). Saídas em `dist/` (fora do Git):

- `glosfiles-armhf`: ELF32 ARM, EABI5, hard-float, estático, stripped.
- `glosfiles.zip` e `.sha256`: **pacote padrão**, do App Installer (goodluckOS main, PR #103), com
  `app.puppy`, `icon.png`, o binário e `LICENSE`, para copiar em `HOME/apps`.
- `update.zip` e `.sha256`: pacote de atualização no mesmo layout do App Installer (preserva
  `data/` e também aceita extração sobre uma pasta `glosfiles/` existente).
- `glosfiles-r36s.zip` e `.sha256`: pacote alternativo do instalador clássico, para builds sem o
  App Installer ou instalação por script no console.
- `glosfiles-r36s/SHA256SUMS`: hash interno conferido pelo instalador clássico.

`make check-app-zip` detecta `qemu-arm-static` no `PATH` (ou aceita `QEMU=/caminho`) e roda:

- `tests/app_zip_test.py`, que reproduz as regras de inspeção do `app-installer.cpp` do App
  Installer (âncora da main `078c829`) e, com QEMU, extrai o zip numa HOME temporária e executa
  `./glosfiles` a partir da pasta do app em quatro execuções (incluindo reabrir para validar a
  persistência no `data/language` real);
- `tests/app_installer_real_test.py`, que baixa (ou lê via `--source`) o `app-installer.cpp` do
  commit fixado, confere o SHA-256, compila o leitor C++ real com zlib e valida o `glosfiles.zip`
  e um zip corrompido. Sem QEMU, o primeiro teste avisa e valida o pacote sem executar o binário
  ARM.

O workflow `.github/workflows/ci.yml` roda, a cada push e pull request, três jobs: `check`
(versão, `make check`, ASan/UBSan e BusyBox), `shellcheck` (scripts POSIX) e `arm-package`
(pacote ARM com Zig 0.17.1, execução sob QEMU e leitor real do App Installer). O portão de
revisão em duas frentes está em [AGENTS.md](AGENTS.md) e no template de pull request.

## Licença

O `glosfiles` é software livre licenciado sob a **GNU General Public License, versão 2 apenas
(GPL-2.0-only)**. Copyright (C) 2026 Guilherme de Menezes Furtado. Veja [LICENSE](LICENSE) para o
texto completo da licença. O programa vem sem garantias, na medida permitida por lei.

O código-fonte correspondente completo está neste repositório e na árvore de fontes dentro do
pacote clássico (`glosfiles-r36s.zip`, veja
[INSTALL-ALTERNATIVE.pt-BR.md](INSTALL-ALTERNATIVE.pt-BR.md)) da mesma release.

## Publicar uma versão

1. Atualize a versão em `src/main.cpp`, `packaging/app.puppy`,
   `packaging/rootfs/package/glosfiles/glosfiles.mk`, `packaging/LEIA-ME.txt`,
   `packaging/README.en.txt`, `README.md`, `README.pt-BR.md` e no título de `REVISAO.md`; adicione
   a entrada da versão em `CHANGELOG.md` e `CHANGELOG.pt-BR.md`; rode `make check-version`.
2. Rode `make verify-all` e `QEMU=/caminho/qemu-arm-static ZIG=... make check-app-zip` (que também
   gera `dist/glosfiles.zip`, `dist/update.zip` e `dist/glosfiles-r36s.zip`).
3. Crie o commit, a tag (`git tag vX.Y.Z`) e envie para o GitHub.
4. Crie a release no GitHub e anexe `dist/glosfiles.zip`, `glosfiles.zip.sha256`,
   `update.zip`, `update.zip.sha256`, `glosfiles-r36s.zip`, `glosfiles-r36s.zip.sha256` e
   `dist/glosfiles-armhf`. Deixe claro na release que `glosfiles.zip` é o pacote padrão do App
   Installer, `update.zip` atualiza uma instalação existente preservando `data/` e
   `glosfiles-r36s.zip` (instalador clássico) é o alternativo.

## Integração opcional no Buildroot

Não é necessária para instalar. Serve apenas para quem quiser incluir o app no firmware em um
build futuro do goodluckOS. Os arquivos estão em `packaging/rootfs/package/glosfiles/`:

1. Copie `packaging/rootfs/package/glosfiles/` e `src/*.cpp`/`src/*.hpp` para
   `rootfs/package/glosfiles/` no clone do goodluckOS (a pasta
   `fonte/packaging/rootfs/package/glosfiles/` do `glosfiles-r36s.zip` já tem ambos).
2. Registre `source "../package/glosfiles/Config.in"` em `rootfs/package/Config.in` e habilite
   `BR2_PACKAGE_GLOSFILES=y` no defconfig.
3. Adicione o atalho em `apps.puppy` com `CATEGORY=Apps`, `TERMINAL=1` e
   `COMMAND=/usr/bin/glosfiles`.
4. Rode o build do rootfs normalmente. O pacote instala `/usr/bin/glosfiles`, declara
   `GPL-2.0-only` e instala o aviso de licença em
   `/usr/share/licenses/glosfiles/LICENSE`; depende apenas de C++ já habilitado
   (`BR2_INSTALL_LIBSTDCPP`).

## Estrutura

```text
src/            codigo C++17 (app, canvas, fsops, policy, keyboard, input, pathutil, i18n,
                textview, zipops, main)
tests/          tests.cpp, pty_test.py, install_test.sh, check_version.py,
                app_zip_test.py e app_installer_real_test.py
scripts/        build-armhf.sh, package.sh e make_icon.py (gera o icone 48x48)
packaging/      instalador clássico, apps.puppy.entry, LEIA-ME (PT) e README.en.txt (EN),
                app.puppy + icon.png do App Installer e arquivos opcionais do Buildroot
.github/        workflow de CI e template de pull request com o portão de revisão
LICENSE         GNU General Public License versão 2 (GPL-2.0-only)
AGENTS.md       guia curto: invariantes, comandos, ancora do App Installer e portão de revisão
REVISAO.md      achados da revisao, correcoes e riscos residuais
README.md       documentação em inglês; README.pt-BR.md é a versão em português
CHANGELOG.md    changelog em inglês; CHANGELOG.pt-BR.md é a versão em português
INSTALL-ALTERNATIVE.md
                instalador clássico e outros métodos alternativos em inglês;
                INSTALL-ALTERNATIVE.pt-BR.md é a versão em português
```

## Limitações e o que falta verificar no aparelho real

- O pacote padrão do App Installer (`glosfiles.zip`) foi validado contra as regras e o leitor C++ real
  do `app-installer.cpp` no commit `078c829924f59c08a37246c48005c432fcc035b1` da `main` do
  goodluckOS (PR #103 mergeado) e executado extraído em emulação; não foi instalado pela tela do
  App Installer nem aberto pelo launcher da main em um console. Se o `app-installer.cpp` ou o
  launcher mudarem, a âncora (commit e SHA-256 em `AGENTS.md`) precisa ser revista antes de
  atualizar os testes.
- **Não foi testado em um R36S físico.** A validação foi feita no servidor (nativo e com
  AddressSanitizer/UBSan) e com o binário armhf sob QEMU. Ainda precisam de confirmação no
  hardware: leitura do gamepad real, fonte/cores no console 640x480, montagem e remoção real do
  TF-2 e velocidade de cópia em cartões SD. O dono valida cada versão no R36S físico e registra o
  resultado no [REVISAO.md](REVISAO.md); as versões 1.3.0, 1.3.1, 1.4.0 e 1.5.0 aguardam essa
  conferência.
- O instalador clássico (veja [INSTALL-ALTERNATIVE.pt-BR.md](INSTALL-ALTERNATIVE.pt-BR.md)) foi
  testado em pastas temporárias com `sh`, `dash` e BusyBox `sh` (este último automatizado em
  `make test-busybox` e no CI), não em uma partição FAT32 real do console. Em FAT32,
  `chmod`/`chown` podem não ter efeito; as permissões vêm da montagem da HOME.
- Falhas de leitura de pasta (`EIO` em `readdir`) são injetadas nos testes unitários para
  listagem, tamanho, cópia, movida, remoção e renomeação; um erro real de I/O no kernel ou no
  cartão SD não foi provocado.
- A interface conta caracteres UTF-8, não a largura de coluna de CJK/emoji. Nomes com acentos
  latinos funcionam; caracteres largos ou combinantes podem desalinhar a tela.
- Falhas de I/O durante uma cópia comum podem deixar um temporário oculto `.glosfiles-*` na
  pasta de destino. Uma cópia interrompida por queda de energia também pode deixá-lo; ele não
  substitui o arquivo final.
- Não há lixeira, seleção múltipla, área de transferência persistente, edição de conteúdo nem
  progresso ao apagar pastas.
- O suporte a ZIP é somente de extração no menu e cobre entradas stored e Deflate até 4 GB /
  65535 entradas; ZIPs com senha, ZIP64, outros métodos de compressão (LZMA, Deflate64 etc.) e
  links simbólicos dentro do ZIP são recusados. A extração nunca sobrescreve itens existentes e
  só grava na pasta gravável atual.
- O leitor de arquivos é somente leitura e limitado a 16 MB e 100.000 linhas visuais. A detecção
  de binário é heurística (bytes NUL ou mais de 10% de caracteres de controle, incluindo C1);
  UTF-16 sem BOM só é reconhecido para texto parecido com ASCII, e a largura de tela conta
  caracteres UTF-8, não colunas de CJK/emoji.
- Nomes reservados do Windows/FAT (`CON`, `NUL`, `COM1` etc.) não são bloqueados.
- A proteção contra links simbólicos usa `realpath` e operações sem seguir links; não há
  isolamento contra um atacante local que altere pastas exatamente entre a checagem e a operação.
- A identidade de montagem (TF-2) é revalidada durante cópia/movida e antes de etapas destrutivas,
  mas uma troca de cartão exatamente entre a checagem e a chamada de sistema (ou no meio de uma
  remoção recursiva) ainda é uma janela residual pequena; veja [REVISAO.md](REVISAO.md).
- O limite de profundidade para copiar/apagar é de 64 níveis. Apagar uma árvore mais profunda é
  recusado antes de remover qualquer arquivo.
