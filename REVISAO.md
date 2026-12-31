# Revisão do glosfiles 1.5.0

Revisão feita em 2026-12-22 sobre o código inicial 1.0.0, confrontando-o com a especificação
do explorador de arquivos e com o funcionamento real do goodluckOS (Puppy, `appctl`, HOME em
FAT32, `apps.puppy` e perfil SDL do gamepad).

Foram duas frentes independentes: correção/segurança do código C++ e integração/instalação.
Os achados abaixo foram conferidos no código e, quando possível, cobertos por teste de regressão.

## Achados corrigidos

| Gravidade | Problema encontrado | Correção aplicada | Evidência |
| :--- | :--- | :--- | :--- |
| Alta | Laços de `readdir` ignoravam erro de leitura. Uma falha de I/O podia fazer a cópia de uma pasta terminar "com sucesso" sem todos os arquivos e, em mover entre volumes, apagar a origem em seguida. | Todos os laços verificam `errno` depois de `readdir`. A cópia falha, limpa o destino e não remove a origem. | Revisão de `treeSizeRec`, `copyOne`, `removeRec`, `checkTreeDepth`, `listDirectory` e `directoryHasExactName`. Falha de I/O agora é injetada via `fsops_test::setReaddirErrorHook` no grupo `fs: erros de leitura de pasta (EIO)`, cobrindo listagem, tamanho, cópia, movida forçada, remoção e renomeação. |
| Alta | Confirmação aberta sobre o TF-2 continuava válida depois de o cartão ser removido ou trocado. Confirmar podia atingir outro cartão ou o diretório sob o ponto de montagem. | O `tick` cancela confirmação/teclado do TF-2; cada operação pendente guarda a identidade da montagem, que é conferida no OK; a política de escrita é revalidada antes de copiar, mover ou apagar. | Novo grupo `app: seguranca do cartao TF-2` cobre desmontagem antes do OK, cancelamento pelo `tick` e nova pasta bloqueada. |
| Alta | A área gravável padrão vinha de `$HOME`. Rodando manualmente como root via SSH, `HOME=/root` liberava `/root`. | A Home e as raízes graváveis padrão agora são fixas: `/home/player` e `/media/external` montado. Desenvolvimento usa `--allow-write` explícito. | Revisão de `main.cpp`; ajuda atualizada. |
| Alta | O nome do temporário era o nome final mais um sufixo. Nomes válidos perto de 255 bytes falhavam com `ENAMETOOLONG`. | Temporário oculto de nome curto no mesmo diretório, com `O_EXCL` e até 100 tentativas em caso de colisão. | Teste de cópia com nome de 240 bytes e link simbólico de 235 bytes. |
| Alta | Mover entre volumes apagava a origem logo após copiar; dados recém-gravados no destino podiam não estar duráveis numa queda de energia. | Antes de remover a origem, o sistema de arquivos do destino é sincronizado com `syncfs`. Se a sincronização falhar, a origem é mantida e a cópia é desfeita. | Revisão de `movePath`; teste de fallback de mover continua passando. Queda de energia não é simulável aqui. |
| Alta | Instalador copiava o binário e fazia `>>` em `apps.puppy` sem atomicidade, hash ou validação; interrupção podia deixar binário/bloco pela metade. | Binário e menu são montados em temporários e trocados com `mv`; SHA-256 é conferido quando `SHA256SUMS` está no pacote; backup antes de alterar o menu; atualização idempotente; desinstalação remove só o bloco próprio. | `tests/install_test.sh`: instalação, reinstalação, atualização, hash errado, desinstalação, HOME sem menu e migração de bloco antigo. Passou com `dash` e BusyBox `sh`. |
| Média | Apagar árvore com mais de 64 níveis removia parte dos arquivos e só então falhava. | A profundidade é verificada antes de qualquer remoção; árvore profunda demais é recusada intacta. | Teste com 67 níveis confirma recusa e arquivo preservado. |
| Média | `renamePath` tratava dois nomes que eram hardlinks do mesmo inode como sucesso, mas `rename` não fazia nada. | Só aceita mesmo inode quando é o mesmo nome em FS insensível a caixa; caso contrário recusa. | Teste com `link()` entre dois nomes. |
| Média | Origem que era link simbólico para pasta pedia confirmação para "substituir arquivo" e só falhava depois. | Qualquer destino que seja pasta é recusado antes da confirmação, independentemente do tipo da origem. | Ampliação do teste de sobrescrita com pasta no destino. |
| Média | Com nome maior que o campo, o cursor do teclado virtual podia sair da área visível. | O campo rola para manter o `|` visível; a seleção de teclas continua igual. | Teste de desenho com nome de 90 caracteres. |
| Média | Nomes com C1 (U+0080..U+009F) ou UTF-8 inválido podiam chegar crus ao terminal e injetar sequências de controle. | `Canvas` troca C0, DEL, C1 e bytes inválidos por `?`, como já fazia com `\n`. | Teste com `\xC2\x9B2J` e `\xFF`. |
| Média | A descoberta do gamepad pegava o primeiro dispositivo com "gamepad" no nome, mesmo sem os botões usados. | Todos os `event*` são pontuados por nome e capacidades (D-pad, A/B, X/Y, Start/Select); o melhor é escolhido. | Revisão de `Input::tryOpenGamepad`; descoberta física não tem teste automatizado. |
| Média | `statVolume` multiplicava por `f_frsize` mesmo quando era zero; `treeSize` ignorava o parâmetro `maxDepth`. | Usa `f_bsize` como fallback e respeita `maxDepth`. | Testes existentes de volume e tamanho continuam passando. |
| Baixa | Testes fixavam `/tmp/opencode`, quebrando em CI e em outras máquinas. | Usam `TMPDIR`/`/tmp` e `tempfile.mkdtemp`. | `make check` funciona fora de `/tmp/opencode`; CI adicionado. |
| Baixa | README não explicava que o USB vem em MTP nem como ativar SSH; o fluxo de instalação estava espalhado. | README e LEIA-ME agora têm instalação direta pelo GitHub, por zip/MTP, manual, SSH, atualização e desinstalação. | Revisão de `README.md` e `packaging/LEIA-ME.txt`. |
| Baixa | Instalação previa apenas MTP, SSH ou rede, o que falha em consoles cuja porta OTG não conecta. | Adicionado `--sd DIR` ao instalador para gravar direto na partição HOME montada no PC, mantendo `COMMAND=/home/player/glosfiles/glosfiles`; recusa pasta que não pareça HOME; aceita `shasum`/`openssl` se faltar `sha256sum`. README e LEIA-ME trazem o método pelo leitor do cartão TF-1, inclusive passo a passo manual no Windows. | `tests/install_test.sh`: novos casos 9 a 12 (instalação, repetição idempotente, desinstalação, pasta errada e opções conflitantes) passam com `sh`, `dash` e BusyBox `sh`. Não testado em cartão físico nem no Windows real. |
| Baixa | Instalador reconhecia qualquer bloco com o mesmo `NAME`, mesmo com comando errado. | O bloco próprio é identificado por marcadores e também migra um bloco antigo pelo `NAME`, sem duplicar. | Teste de migração e desinstalação. |

## Requisitos da especificação conferidos

- App de terminal 80x30 (com fallback 60x20), dois painéis, operações do MVP e teclado virtual.
- Entrada direta por evdev, mapeamento A/B do perfil oficial, stick com zona morta e repetição.
- Sem ncurses/SDL, sem bibliotecas novas: binário ARM estático, hard-float, Cortex-A7.
- Escrita restrita, confirmação com Cancelar padrão, checagem de espaço, progresso e cancelamento.
- Atalho `TERMINAL=1` compatível com `apps.puppy` e com o `appctl` do goodluckOS.
- Instalação direta no console sem rebuild; arquivos de Buildroot ficam opcionais.

## Riscos residuais e limites desta revisão

- **Não houve teste em R36S físico.** Gamepad real, fonte/cores no console, montagem/remoção
  real do TF-2 e velocidade em cartão SD continuam pendentes de validação no aparelho.
- **Falha de I/O em `readdir`:** o erro `EIO` é simulado em teste pelo seam
  `fsops_test::setReaddirErrorHook`; um erro real do kernel ou de um cartão SD com defeito não foi
  provocado.
- **Durabilidade:** arquivos copiados recebem `fsync`; mover entre volumes chama `syncfs` antes
  de apagar a origem. Cópia simples não sincroniza o diretório pai, e queda de energia não foi
  testada. Uma interrupção pode deixar um `.glosfiles-part-*`/`.glosfiles-link-*` oculto.
- **TOCTOU local:** a política resolve o diretório pai com `realpath` e a cópia não segue links,
  mas não usa `openat`/`openat2` com `RESOLVE_BENEATH`. Um atacante local que altere pastas
  exatamente entre a checagem e a operação não está no modelo de ameaça deste console.
- **Unicode:** a tela conta caracteres UTF-8, não largura de coluna. CJK, emoji e marcas
  combinantes podem desalinhar; acentos latinos simples são o caso suportado.
- **Instalador:** foi testado com `sh`, `dash` e BusyBox `sh` em pastas temporárias (BusyBox
  automatizado em `make test-busybox` e no CI), não em FAT32 real. Em FAT32, `chmod`/`chown`
  podem ser ignorados; as permissões vêm da montagem da HOME.
- **Buildroot:** os arquivos opcionais não foram compilados dentro de um build completo do
  goodluckOS nesta revisão; a instalação sem rebuild não depende deles.
- **Nomes FAT:** nomes reservados do Windows (`CON`, `NUL`, `COM1` etc.) não são bloqueados.
- **Exclusão:** não tem barra de progresso nem cancelamento; árvores acima de 64 níveis são
  recusadas por inteiro.

## Evidências executadas

- `make check`: **591/591** verificações unitárias (35 novas no grupo de erro de `readdir`),
  teste de ponta a ponta em pseudo-terminal (binário nativo) e teste do instalador com `sh`.
- `make test-busybox`: o mesmo teste do instalador passou com BusyBox `sh` e utilitários BusyBox.
- `make test-sanitize`: verificações unitárias e de pseudo-terminal passaram com
  **AddressSanitizer + UndefinedBehaviorSanitizer** (ambos automatizados no Makefile e no CI).
- `make check-version`: versão 1.1.0 igual nos 7 pontos conferidos (6 arquivos, com dois no README).
- `shellcheck scripts/*.sh packaging/instalar-no-console.sh tests/install_test.sh`: sem avisos.
- Binário ARM 1.0.2 gerado com Zig 0.17.1; binário 1.1.0 gerado com Zig 0.17.1 sob `-Werror`,
  executado sob `qemu-arm-static` pelo `make check-app-zip`.
- `readelf`: ELF32 ARM, EABI5 hard-float, `cortex-a7`, VFPv4, estático, sem interpretador.
- Hashes dos artefatos publicados em `dist/glosfiles-r36s.zip.sha256`, `dist/glosfiles-armhf` e na
  release do GitHub.

## 1.1.0 - pacote para o App Installer (goodluckOS PR #103)

- Formato lido em `docs/making-apps.md`, `docs/example-app/HelloWorld` e no diff do PR #103
  (head `a7c9b18`, fork `muhammedbyk/goodluckOS`, branch `appInstaller`, base `a162174`):
  app = pasta em `HOME/apps` com `app.puppy`; o launcher acrescenta `cd '<pasta>' &&` ao
  `COMMAND`, roda como `player` e, com `TERMINAL=1`, entrega o `tty1` pelo `appctl`.
- `packaging/app.puppy`: `NAME=Explorador de Arquivos`, `COMMAND=./glosfiles`, `ICON=icon.png`,
  `VERSION=1.1.0`, `TERMINAL=1`. `packaging/icon.png`: `glos-logo-sm.png` (64x64) do proprio
  goodluckOS.
- `scripts/package.sh` passou a gerar tambem `dist/glosfiles.zip` (raiz `glosfiles/` com
  `app.puppy`, `icon.png` e o binario estatico; `zip -X`, sem zip64, senha ou links) e
  `.sha256`; o zip classico continua igual e agora ignora `__pycache__`/`.pyc` de rodadas locais.
  O teste nao grava bytecode em `tests/`.
- Verificacao: `tests/app_zip_test.py` reproduz as regras de `Zip::open`, `checkEntry`,
  `parseManifest`, `validName`, `pngSize` e o espaco extra de 8 MiB do `app-installer.cpp`;
  confere ELF32 ARM hard-float sem `PT_INTERP`; extrai numa HOME temporaria e executa
  `./glosfiles` com cwd na pasta do app, em PTY, com e sem os overrides de desenvolvimento.
  Alem disso, o leitor de zip real do `app-installer.cpp` (trechos copiados sem alteracao num
  harness com zlib) leu o `glosfiles.zip` e aceitou pasta, manifesto, icone e CRC de todos os
  arquivos.
- Riscos residuais: o PR #103 nao esta na main do goodluckOS; a tela do App Installer, o launcher
  com a linha Apps e o `appctl` em `tty1` nao foram executados aqui; um R36S com a instalacao
  classica continua com a entrada antiga em `apps.puppy` se o usuario nao desinstala-la antes.

### Revisão pós-entrega: portão, CI, âncora e pontos cegos (mesma versão 1.1.0)

- **Portão de revisão:** `AGENTS.md` agora reúne invariantes, comandos, riscos aceitos, checklist
  de release e a exigência de revisão independente em duas frentes (segurança/correção e
  instalação/especificação) antes de entregar mudanças em sistema de arquivos, terminal/entrada ou
  instalador/empacotamento. `.github/pull_request_template.md` traz o checklist no PR.
- **CI:** `.github/workflows/ci.yml` passou a ter três jobs: `check` (`check-version`, `make
  check`, `test-sanitize`, `test-busybox`), `shellcheck` e `arm-package` (Zig 0.17.1, QEMU,
  `make check-app-zip` com execução do binário e leitor real do App Installer). O `Makefile`
  ganhou `-Werror`; `scripts/build-armhf.sh` passa `-Wall -Wextra -Wpedantic -Werror` nos dois
  compiladores; scripts POSIX corrigidos para passar no ShellCheck (SC1007/SC2012).
- **Âncora do App Installer:** commit `a7c9b18e14bdb46e25bd65d7373902e645c5ac12` (fork
  `muhammedbyk/goodluckOS`, branch `appInstaller`) e SHA-256
  `b609a769820bfb6b209fa1940bf7c79e8af4babf1110c903df3de7302c7c3b46` do `app-installer.cpp`
  fixados em `tests/app_zip_test.py`, `tests/app_installer_real_test.py` e `AGENTS.md`.
  `tests/app_installer_real_test.py` baixa (ou usa `--source`), confere o SHA-256, extrai os
  trechos reais do leitor, compila com zlib e valida `dist/glosfiles.zip` e um zip com CRC
  corrompido. `make check-app-zip` detecta `qemu-arm-static` no `PATH` (ou aceita `QEMU=...`).
- **Pontos cegos de teste:** `src/fsops.cpp` passou a centralizar `readdir` em `nextDirEntry`,
  com o seam `fsops_test::setReaddirErrorHook` (nulo em produção). O grupo
  `fs: erros de leitura de pasta (EIO)` cobre os seis laços: listagem, tamanho, cópia com limpeza
  do destino e origem intacta, movida forçada sem apagar a origem, remoção recusando antes de
  apagar e parando no meio sem sumir com a pasta, e renomeação conservadora em hardlink.
  `make test-busybox` automatiza o instalador com BusyBox.
- **Deriva de documentação:** título de `REVISAO.md` alinhado a 1.1.0; `make check-version`
  (`tests/check_version.py`) confere `src/main.cpp`, `packaging/app.puppy`, `glosfiles.mk`,
  `LEIA-ME.txt`, `README.md` (versão atual e exemplo de `app.puppy`) e o título deste arquivo;
  README documenta requisitos (`zip`, `unzip`, `file`, `zlib1g-dev`, BusyBox, Zig/QEMU,
  ShellCheck) e os novos alvos; `make verify-all` reúne a verificação em um comando (pula o pacote
  ARM com aviso se não houver QEMU/compilador).

## 1.2.0 - feedback do uso real no R36S (2026-12-22)

- **Nome selecionado:** a linha `Selecionado:` agora usa letreiro apenas quando o texto passa da
  largura da tela (pausa de 1,8 s, uma coluna a cada 120 ms, pausa de 1,2 s no fim e recomeça).
  Se cabe, fica parado. Não foram acrescentadas linhas nem quebra de linha; a lista mantém as 24
  linhas em 80x30. `App::tickAnimation` e `App::animatingDetail` isolam a animação; o loop só
  acorda mais rápido (~80 ms) enquanto há nome longo selecionado e fora de modais/progresso.
- **Linha de ociosidade:** quando `message_` está vazio, a linha acima das dicas mostra
  `Tipo`, `Tamanho` (arquivos) e `Modificado` do item selecionado, ou avisa que a pasta está vazia.
  Mensagens de ação continuam em verde/vermelho no mesmo lugar; ao mover a seleção, os metadados
  voltam. O nome deixou de ser repetido com tipo/tamanho/data na mesma linha truncada.
- **Idioma único (PT/EN):** `src/i18n.hpp` define `Lang`, `tr(pt, en)` e `parse`; todo texto
  visível de `app`, `fsops`, `policy`, `keyboard` e `main` (incluindo erros, ajuda, confirmações e
  teclado virtual) tem as duas versões no mesmo binário. O menu Start alterna na hora e salva em
  `data/language` dentro da pasta do app (App Installer e clássico). Precedência:
  `--lang` > `GLOSFILES_LANG` > arquivo salvo > `LC_ALL`/`LC_MESSAGES`/`LANG` > português.
  A leitura abre com `O_NONBLOCK`, exige arquivo regular via `fstat` e usa `openat` com
  `O_NOFOLLOW`; a escrita grava num temporário com `O_EXCL`/`O_NOFOLLOW` no diretório `data` e
  troca por `renameat` (substitui inclusive um FIFO plantado sem travar). Recusa `data` que não
  seja pasta e ignora falha de I/O (preferência continua valendo só para a sessão). Testes em
  PTY cobrem `--lang en`, troca pelo menu, ida e volta do arquivo salvo, prioridade sobre `LANG`,
  escolha automática por `LANG=en`, FIFO em `data/language` sem travar, `--lang` vencendo
  `GLOSFILES_LANG` inválido e a descoberta real de `data/language` ao lado do `app.puppy`
  (App Installer), sem `GLOSFILES_LANG_FILE`.
  Footprint: o binário armhf passou de 638.528 para 679.240 bytes (~40 KB a mais, somando
  letreiro, idioma/textos e o endurecimento de mover/TF-2/UTF-8/persistência); uma segunda cópia
  do binário custaria ~679 KB a mais e outra entrada no launcher.
- **Ícone:** `scripts/make_icon.py` gera `packaging/icon.png` 192x128 RGBA, pasta em traço
  `#D2D2D2` sobre transparente (mesma cor/estilo dos ícones do goodluckOS). O instalador clássico
  copia `glosfiles/icon.png` de forma atômica, aponta `ICON=/home/player/glosfiles/icon.png` e
  remove ícone e idioma salvo na desinstalação, preservando o idioma na atualização. O App
  Installer usa o mesmo `icon.png` (dentro do limite de 1024 e igual ao tile 192x128, sem corte).
  `tests/app_zip_test.py` passou a exigir exatamente 192x128; `install_test.sh` cobre cópia,
  atualização, migração de entrada antiga, desinstalação e `--sd`.
- **Documentação em inglês e português:** `README.md` é a versão em inglês, `README.pt-BR.md` a
  versão em português; o pacote clássico inclui `README.en.txt` e `LEIA-ME.txt` (guias rápidos),
  `README.md` e `LEIA-ME-COMPLETO.md` (documentação completa), além de `REVISAO.md`.
  `make check-version` agora confere 8 arquivos e 10 pontos.
- **Ordem `Applications` abaixo de `System`:** isso pertence ao launcher do goodluckOS, não ao
  glosfiles: o instalador clássico só pode acrescentar ao `apps.puppy` da HOME, e o launcher monta
  as categorias na ordem do `apps.puppy` do sistema. O build com o PR #103 já põe a linha `Apps`
  logo abaixo de `System`, mas a categoria `Applications` da instalação clássica continua no fim
  nesse build (o launcher do PR reconhece só o nome `Apps`); para a `main`, foi adicionado
  `packaging/goodluckos-applications-row.patch` (rotação da categoria `Applications`/`Apps` para
  depois de `System`). O patch passou em `git apply --check` contra a `main` do goodluckOS, mas o
  launcher recompilado não foi executado aqui (sem toolchain Buildroot/SDL neste ambiente).
- **Correções da revisão independente da 1.2.0:**
  - mover com substituição entre volumes agora guarda o destino antigo num temporário no mesmo
    diretório e o restaura em cancelamento, `SIGTERM`, falha de `syncfs` ou falha ao remover a
    origem; o cenário de cancelar na finalização não apaga mais o destino antigo;
  - identidade de montagem (TF-2) é capturada no início e revalidada durante cópia/movida, antes
    do `rename`, de limpezas e da remoção da origem; com o cartão trocado, a operação aborta sem
    apagar pasta/arquivo no cartão novo (`fsops_test::setMountIdentityHook` cobre os cenários);
  - instalador clássico usa pasta temporária privada (`mktemp -d`, 0700) em vez de nomes
    previsíveis, backup com nome aleatório via `mktemp` e não segue symlink em `data/` ao
    desinstalar; também remove BOM UTF-8 da primeira linha ao migrar `apps.puppy` (CRLF+BOM);
  - `Canvas` e `pathutil` rejeitam UTF-8 inválido estruturalmente (overlong, surrogate, fora de
    faixa, C0/C1/controle), trocando por `?`; erros comuns de `errno` saem traduzidos em PT/EN;
    trocar idioma retraduz `openError` dos painéis; letreiro usa a largura real do terminal
    (inclui janelas estreitas < 20 colunas); `--lang` válido tem prioridade sobre
    `GLOSFILES_LANG` inválido;
  - revisão final do Seer: `GLOSFILES_LANG` agora vence de fato o `data/language` salvo (ordem
    `--lang` > `GLOSFILES_LANG` > arquivo > locale, com regressão PTY nos dois sentidos); o
    fatiamento do letreiro usa o mesmo validador UTF-8 estrito de `pathutil`/`Canvas` (sem
    terceiro decoder); removido código morto no desenho de mensagens.

### Verificação da 1.2.0

- `make verify-all` com Zig 0.17.1 e `qemu-arm-static` 8.2.2: `make check-version` (1.2.0
  igual em 8 arquivos e 10 pontos de versão), **1510/1510** verificações unitárias, PTY PT/EN no
  binário nativo, PTY PT e troca de
  idioma com persistência real no binário ARM, instalador com `sh`, ASan+UBSan e instalador com
  BusyBox. O instalador também cobre `apps.puppy` com BOM UTF-8 e CRLF, limpeza da pasta
  temporária e symlink em `data/` na desinstalação.
- `make check-app-zip QEMU=... ZIG=...`: zip do App Installer válido (4 entradas, `icon.png`
  192x128, 592 bytes), execução ARM do comando do launcher e do `app.puppy` sem argumentos, e
  leitor C++ real do PR #103 aceitando o zip e recusando um zip corrompido.
- Binário ARM 1.2.0: `6f4b3a852cd72a228d12f66108e68370295322edda8dcdbc777e110ed2736b48`
  (679.240 bytes).
- Riscos residuais novos: não houve teste no R36S físico (gamepad, `tty1`, velocidade/aparência
  do letreiro em 640x480, gravação de `data/language` em FAT32 real, ícone desenhado pelo
  launcher real); o patch do launcher não foi compilado/executado; a identidade do TF-2 é
  revalidada nas etapas principais, mas uma troca exatamente entre a checagem e a chamada de
  sistema (ou no meio de uma remoção recursiva) ainda é uma janela residual pequena; um nome de
  255 bytes leva cerca de 26 s em 80 colunas (com pausas; ~28 s em 60 colunas) para percorrer o
  ciclo completo, o que é intencional para não acelerar demais a leitura.

### Melhorias pós-1.2.0 (issues #1, #2 e #3)

- **Teclado virtual (issues #1 e #2):** L1/R1 (`Action::PageUp`/`PageDown`) movem o cursor no
  texto de renomear/nova pasta, pulando um caractere UTF-8 inteiro por toque; os limites e o
  estado do teclado são preservados. O cursor `|` alterna entre visível e apagado a cada 530 ms
  pelo `App::tickAnimation`, o loop principal usa `App::animating()` para acordar durante a
  edição, e qualquer tecla/abertura do teclado reinicia o cursor visível; a janela do campo não
  anda quando o cursor apaga.
- **Nome e descrição do app (issue #3):** o launcher e o App Installer passam a mostrar
  `NAME=glosfiles` e `DESCRIPTION=Browse and manage files with the gamepad` em inglês
  (`packaging/app.puppy`, `packaging/apps.puppy.entry`, instalador clássico e guias). O
  instalador clássico também reconhece o bloco legado sem marcadores com
  `NAME=Explorador de Arquivos` para migrar/remover sem duplicar e preservar os demais apps.
- **Verificação:** `make verify-all` com Zig 0.17.1 e `qemu-arm-static` 8.2.2: `make check-version`
  (1.2.0 em 8 arquivos/10 pontos), **1589/1589** verificações unitárias, PTY PT/EN (incluindo
  PageUp/PageDown e blink no rename), instalador com `sh`, ASan+UBSan, BusyBox, pacote ARM e
  leitor C++ real do App Installer; ShellCheck sem avisos.
- **Riscos residuais:** o blink e o L1/R1 foram verificados em testes unitários/PTY e sob QEMU,
  mas não em R36S físico (gamepad, `tty1`, aparência do cursor em 640x480) nem no launcher real
  do goodluckOS; o cursor continua sendo o caractere `|` alternando com espaço, não o cursor
  nativo do terminal.

### Licenciamento (GPL-2.0-only, 2026-12-23)

- **Licenca escolhida:** GNU General Public License, versao 2 apenas (`GPL-2.0-only`), com
  copyright de Guilherme de Menezes Furtado (2026). `LICENSE` na raiz traz o texto oficial da
  GPLv2; os dois READMEs e os guias rapidos tem a secao/aviso de licenca; fontes, scripts e
  testes passaram a ter cabecalho SPDX/copyright.
- **Pacotes:** `scripts/package.sh` inclui `LICENSE` na raiz do pacote classico, em
  `fonte/LICENSE` e dentro de `glosfiles.zip` (App Installer). O pacote do App Installer passa a
  ter 4 arquivos (`app.puppy`, `icon.png`, `glosfiles`, `LICENSE`) e o teste do leitor real do PR
  #103 foi ajustado para conferir os 4; `tests/app_zip_test.py` compara o `LICENSE` do zip com o
  do repositorio e, quando o pacote classico esta ao lado, confere `LICENSE` na raiz e em
  `fonte/`.
- **Buildroot e fonte/:** `packaging/rootfs/package/glosfiles/` ganhou `LICENSE`,
  `GLOSFILES_LICENSE = GPL-2.0-only`, `GLOSFILES_LICENSE_FILES = LICENSE` e instalacao do aviso
  em `/usr/share/licenses/glosfiles/LICENSE`; o pacote classico leva `instalar-no-console.sh` e
  `apps.puppy.entry` tambem em `fonte/packaging/`, deixando `fonte/` autossuficiente; o empacotador normaliza as permissoes
  do zip (644 em arquivos, 755 em diretorios/executaveis) independentemente do `umask`.
- **Patch do launcher:** `packaging/goodluckos-applications-row.patch` e derivado de
  `rootfs/package/puppy/puppy.cpp` do goodluckOS (GPLv2) e traz aviso GPL-2.0-only no preambulo;
  `git apply --check` continua aceitando o patch contra a `main` do goodluckOS. Removido na 1.3.1,
  quando a `main` passou a trazer a linha `Apps` e o App Installer e o patch deixou de aplicar.
- **Verificacao:** `make verify-all` com Zig 0.17.1 e `qemu-arm-static` 8.2.2; conferido tambem
  que os dois zips contem `LICENSE` com o mesmo conteudo da raiz e que o leitor real aceita o zip
  com 4 arquivos. O repositorio foi tornado publico pelo dono em 2026-12-23.

## 1.3.0 - leitor de arquivos de texto (2026-12-23)

- **Entrega:** novo modulo `src/textview.hpp`/`src/textview.cpp` e `App::Mode::Viewer`. Pressionar
  **A** em um arquivo regular (ou symlink para arquivo regular) abre o leitor em tela cheia;
  **Cima/Baixo** rolam uma linha, **L1/R1** (`Action::PageUp`/`PageDown`) rolam uma pagina e
  **B** fecha voltando ao painel com a mesma selecao. O titulo mostra `Leitor:`/`Viewer:` e a
  faixa de linhas; o rodape mostra as dicas; arquivo vazio mostra `(arquivo vazio)`/`(empty
  file)`. O redimensionamento re-quebra o texto; se o TF-2 for removido com o leitor aberto, o
  leitor fecha e o painel volta para Home.
- **Formatos:** UTF-8 com ou sem BOM, UTF-16 LE/BE com BOM (e texto ASCII em UTF-16 sem BOM por
  heuristica de NULs), ANSI/Windows-1252 quando o arquivo nao e UTF-8 valido; CRLF e CR viram LF,
  TAB vira 4 espacos, controles C0/C1/ESC sao neutralizados (`?`), bytes invalidos em UTF-8 com
  BOM viram `?`. Binarios com NUL ou mais de 10% de caracteres de controle (incluindo C1 em
  UTF-8) sao recusados com mensagem localizada. Abertura com `O_NONBLOCK` + `fstat` exige
  arquivo regular (pasta, FIFO e dispositivo sao recusados); o conteudo e limitado a 16 MB e o
  leitor a 100.000 linhas visuais (acima disso recusa com mensagem), liberando o vetor e o
  texto ao fechar para nao reter memoria.
- **Arquivos e documentos:** `src/textview.*`, `src/app.*`, `Makefile`,
  `packaging/rootfs/package/glosfiles/glosfiles.mk`, ajuda em `src/main.cpp`, `README.md`,
  `README.pt-BR.md`, `packaging/README.en.txt`, `packaging/LEIA-ME.txt`, `tests/tests.cpp`,
  `tests/pty_test.py`, `tests/app_zip_test.py`; versao 1.3.0 nos 8 arquivos/10 pontos.
- **Correcoes das revisoes independentes:** limite de 100.000 linhas visuais e liberacao real da
  capacidade de `viewerLines_`/`textDoc_` ao fechar (evita 16 MB de `\n` gerar centenas de MB);
  deteccao de NUL/controles tambem depois de BOM UTF-8, `\f` contado como controle e C1 em
  UTF-8 recusado; quebra de linha na largura exata sem comecar a proxima linha com espaco;
  fallback de errno do leitor localizado em PT/EN.
- **Verificacao:** `make verify-all` com Zig 0.17.1 e `qemu-arm-static` 8.2.2; **1840/1840**
  verificacoes unitarias (incluindo decodificacao UTF-8/BOM/UTF-16/CP1252, binario, BOM+binario,
  C1/`\f`, vazio, arquivo grande, 100.001 linhas, quebra de linhas, rolagem, redimensionamento,
  remocao do TF-2 no leitor), PTY PT/EN incluindo abrir/fechar o leitor, ASan+UBSan, BusyBox,
  pacote ARM/QEMU e leitor C++ real do App Installer; ShellCheck sem avisos.
- **Validacao no R36S fisico:** o dono esta conferindo cada versao no aparelho real e validando
  junto com o agente. A 1.3.0 ainda aguarda esse retorno (leitura de arquivos, botoes L1/R1 e B no
  gamepad, legibilidade em 640x480, FAT32/TF-2); nao declarar hardware como validado antes do
  retorno do dono.
- **Riscos residuais:** limites de 16 MB e 100.000 linhas visuais por arquivo; deteccao de
  binario heuristica pode recusar texto curto com muitos controles ou aceitar binario sem NUL e
  com poucos controles; UTF-16 sem BOM so e reconhecido para texto parecido com ASCII; largura
  de CJK/emoji continua contada como um caractere; leitor somente leitura, sem edicao, busca ou
  copia de trechos.

## 1.3.1 - compatibilidade com a main do goodluckOS (2026-12-27)

- **Contexto:** o PR #103 do goodluckOS (App Installer + linha `Apps` no launcher) foi mergeado na
  `main` em 2026-12-27, commit `078c829924f59c08a37246c48005c432fcc035b1`. O
  `rootfs/package/app-installer/app-installer.cpp` da main tem SHA-256
  `b609a769820bfb6b209fa1940bf7c79e8af4babf1110c903df3de7302c7c3b46`, identico ao head revisado
  do PR (`a7c9b18e14bdb46e25bd65d7373902e645c5ac12`).
- **Entrega:** o instalador classico e `packaging/apps.puppy.entry` passam a gravar `CATEGORY=Apps`;
  na main o launcher (`kAppsCategory = "Apps"` em `puppy.cpp`) coloca a linha `Apps` logo abaixo de
  `System`, junto com os apps instalados pelo App Installer. Em builds antigos do goodluckOS, sem a
  rotacao, a mesma entrada aparece como grupo `Apps` no fim da lista. O patch
  `packaging/goodluckos-applications-row.patch` foi removido porque nao se aplica mais a main.
  A ancora dos testes do App Installer foi para o commit `078c829` (`CodeZombie/goodluckOS`),
  mantendo o mesmo SHA-256 do arquivo; README EN/PT, guias rapidos, `AGENTS.md`, `package.sh`,
  `Makefile` e testes foram atualizados. Versao 1.3.1 nos 8 arquivos/10 pontos; nenhuma mudanca no
  codigo do app alem da string de versao em `src/main.cpp`.
- **Revisao independente (Seer):** aprovada nas duas frentes. Conferidos `puppy.cpp`
  (`kAppsCategory`, leitura de `CATEGORY` e rotacao de `Apps` abaixo de `System`), `app.puppy` sem
  `CATEGORY` (ignorado pelo App Installer), SHA-256 do `app-installer.cpp`, remocao do patch e
  ausencia de referencias pendentes, `check-version` e `install_test.sh` com `sh` e `dash`.
  Unico achado, de gravidade Baixa: faltava esta secao no `REVISAO.md`; corrigido aqui.
- **Verificacao:** `make verify-all` com Zig 0.17.1 e `qemu-arm-static` 8.2.2: **1840/1840**
  verificacoes unitarias, PTY PT/EN, ASan+UBSan, BusyBox, pacote ARM/QEMU e leitor C++ real do App
  Installer aceitando `glosfiles.zip` 1.3.1 e recusando um zip corrompido; ShellCheck sem avisos;
  `make check-version` PASS (1.3.1 em 8 arquivos/10 pontos).
- **Validacao no R36S fisico:** as versoes 1.3.0 e 1.3.1 ainda aguardam o retorno do dono (leitor
  de texto, botoes L1/R1/B no gamepad, legibilidade em 640x480, FAT32/TF-2, tela do App Installer e
  launcher da main com a linha `Apps` e o `glosfiles.zip`). Nao declarar hardware como validado
  antes do retorno.
- **Riscos residuais:** a tela do App Installer e o launcher da main com a linha `Apps` nao foram
  executados neste ambiente; so o leitor C++ real do instalador, o pacote e o binario ARM sob QEMU.
  Em builds antigos a entrada classica aparece no fim da lista. Se a instalacao classica e a do App
  Installer coexistirem com o mesmo nome, o launcher deduplica pela chave `Apps`/`glosfiles`
  (a entrada de `HOME/apps` prevalece); desinstalar um metodo pode revelar o outro, entao remova um
  antes de instalar o outro.

## 1.4.0 - App Installer como metodo padrao de instalacao (2026-12-27)

- **Contexto:** com o App Installer ja integrado a `main` do goodluckOS (PR #103), o dono pediu
  que a instalacao por ele (`glosfiles.zip`) seja o metodo padrao do glosfiles. Antes, o README
  ja listava o App Installer primeiro e o chamava de recomendado numa nota sobre o launcher, mas a
  introducao e os guias rapidos ainda apresentavam "copiar o binario/instalar pelo script" como o
  caminho principal, e o pacote classico aparecia como equivalente.
- **Entrega:** README.md e README.pt-BR.md passam a abrir com "Default installation: App Installer"
  / "Instalacao padrao: App Installer", incluindo a rota sem OTG pelo cartao TF-1 (copiar o zip
  para `HOME/apps` sem extrair); o instalador classico virou "Metodo alternativo" para builds sem o
  App Installer. Os guias dentro de `glosfiles-r36s.zip` (`packaging/LEIA-ME.txt` e
  `packaging/README.en.txt`) comecam com os passos do metodo padrao e identificam o pacote como o
  instalador classico alternativo. `AGENTS.md` ganhou o invariante do metodo padrao e a nota no
  checklist de release; `scripts/package.sh` rotula os pacotes como padrao (App Installer) e
  alternativo (classico); listas de saidas e changelog atualizados. Versao 1.4.0 nos 8
  arquivos/10 pontos; nenhuma mudanca de logica do app alem do texto de `--version` em
  `src/main.cpp`.
- **Revisao independente (Seer):** aprovada nas duas frentes, sem achados de seguranca/correcao
  ou de instalacao/especificacao. Conferidos `puppy.cpp` (`App Installer` em `CATEGORY=System` e
  rotacao da linha `Apps` abaixo de `System`), `app-installer.cpp` (`HOME/apps`, aba de zips,
  confirmacao com A, CRC/nomes/espaco livre, remocao do zip, preservacao de `data/` no update e
  desinstalacao pela aba de instalados), `package.sh` gerando e rotulando os dois zips e o
  `--uninstall` seguro do instalador classico. Unico achado, de gravidade Baixa e opcional: a
  secao de idioma so citava o caminho classico de `data/language`; corrigido nos dois READMEs com
  o caminho do App Installer (`/home/player/apps/glosfiles/data/language`).
- **Verificacao:** `make verify-all` com Zig 0.17.1 e `qemu-arm-static` 8.2.2: **1840/1840**
  verificacoes unitarias, PTY PT/EN, ASan+UBSan, BusyBox, pacote ARM/QEMU e leitor C++ real do App
  Installer aceitando `glosfiles.zip` 1.4.0 e recusando um zip corrompido; ShellCheck sem avisos;
  `make check-version` PASS (1.4.0 em 8 arquivos/10 pontos).
- **Validacao no R36S fisico:** as versoes 1.3.0, 1.3.1 e 1.4.0 ainda aguardam o retorno do dono
  (leitor de texto, botoes L1/R1/B no gamepad, legibilidade em 640x480, FAT32/TF-2, tela do App
  Installer e launcher da main com a linha `Apps` e o `glosfiles.zip`). Nao declarar hardware como
  validado antes do retorno.
- **Riscos residuais:** a mudanca e de documentacao, rotulos e versao; o comportamento do binario
  e o formato dos pacotes continuam os da 1.3.1. A tela do App Installer e o launcher da main com a
  linha `Apps` nao foram executados neste ambiente; so o leitor C++ real do instalador, o pacote e
  o binario ARM sob QEMU. Em builds antigos sem o App Installer, o instalador classico continua
  sendo o caminho necessario; nao manter as duas instalacoes ao mesmo tempo.

## Documentacao pos-1.4.0 - changelog e instalacao alternativa separados (2026-12-30)

- **Contexto:** o dono pediu que o changelog saisse dos READMEs para um `.md` proprio e que
  `README.md`/`README.pt-BR.md` citassem somente a instalacao pelo App Installer, com os metodos
  alternativos em `.md` proprio.
- **Entrega:** criados `CHANGELOG.md`, `CHANGELOG.pt-BR.md`, `INSTALL-ALTERNATIVE.md` e
  `INSTALL-ALTERNATIVE.pt-BR.md` com o conteudo que estava nos READMEs (incluindo as opcoes A/B/C
  do instalador classico, SSH, atualizacao/desinstalacao, ordem dos grupos no launcher e a nota
  de desinstalar o classico antes de migrar para o App Installer). `README.md` e
  `README.pt-BR.md` ficaram somente com o fluxo do App Installer, controles, build/testes,
  licenca, release e limitacoes, com links para os novos documentos. `AGENTS.md`, template de PR,
  docstring de `tests/check_version.py`, `packaging/LEIA-ME.txt`, `packaging/README.en.txt` e
  `scripts/package.sh` atualizados para incluir/referenciar os novos arquivos (o pacote classico
  passa a levar `CHANGELOG*.md` e `INSTALL-ALTERNATIVE*.md` na raiz e em `fonte/`; o zip do App
  Installer continua com os mesmos 4 arquivos). Versao permanece 1.4.0; sem mudanca no binario do
  app.
- **Revisao independente (Seer):** aprovada nas duas frentes, sem bloqueios. Achado unico de
  gravidade Baixa e opcional: a nota de migracao ("desinstale o classico antes de migrar para o
  App Installer") tinha sido removida do README sem ser realocada; corrigido em
  `INSTALL-ALTERNATIVE.md` e `INSTALL-ALTERNATIVE.pt-BR.md`. Conferidos links markdown, conteudo
  dos novos arquivos, `package.sh` (so adiciona `cp`s) e o zip do App Installer com 4 arquivos.
- **Verificacao:** `make verify-all` com **1840/1840** verificacoes unitarias, PTY PT/EN,
  ASan+UBSan e instalador com `sh`; `make test-busybox` passou explicitamente; `./scripts/package.sh`
  gerou os dois pacotes usando o `dist/glosfiles-armhf` existente; `python3 tests/app_zip_test.py
  --skip-run dist/glosfiles.zip` passou (inclusive checagem do pacote classico irmao);
  `make check-version` PASS (1.4.0 em 8 arquivos/10 pontos); `bash -n scripts/package.sh` OK.
  O pacote ARM nao foi executado sob QEMU (sem `qemu-arm-static`, Zig ou compilador ARM neste
  host) e `shellcheck` nao esta instalado neste host.
- **Validacao no R36S fisico:** inalterada; as versoes 1.3.0, 1.3.1 e 1.4.0 continuam aguardando o
  retorno do dono. Esta mudanca e apenas de documentacao/empacotamento de docs.

## Branch feat/zip-unzip - ZIP no app e icone 48x48 (2026-12-30)

- **Contexto:** o dono pediu uma branch testando compactar e extrair ZIP pelo glosfiles e
  comparou o icone do app com os icones do goodluckOS: mesmo com 192x128 o desenho da pasta
  ficava grande demais. `docs/making-apps.md` e `puppy.cpp` confirmam que o launcher desenha
  icones ate 192x128 no tamanho original e que 48x48 e o tamanho dos icones do sistema.
  As branches antigas `feat/app-installer` e `feat/ui-feedback` ja estavam mergeadas na main e
  foram removidas (local e remoto).
- **Entrega ZIP:** novo modulo `src/zipops.hpp`/`src/zipops.cpp`, sem dependencias externas
  (continua estatico). `createZip` percorre arquivo ou pasta (ate 64 niveis, 65535 entradas,
  4 GB), recusa symlink/tipo especial, usa Deflate com Huffman fixo + LZ77 para arquivos ate
  8 MB quando reduz o tamanho e stored caso contrario, grava em temporario oculto e publica com
  `rename` atomico apos `fsync`. `extractZip` le diretorio central e cabecalho local, aceita
  stored e Deflate (blocos fixos e dinamicos), confere tamanho e CRC, checa espaco livre antes,
  extrai para pasta temporaria oculta no destino e so move os itens de topo no fim; em erro ou
  cancelamento remove o temporario e o que ja tinha movido. Recusa senha, ZIP64, multipartes,
  outros metodos (LZMA/Deflate64 etc.), caminho absoluto, `..`, `\`, componentes vazios,
  caracteres de controle, `:`, nomes duplicados (inclusive diferindo so por caixa), conflito
  arquivo/pasta, symlink e destino ja existente; nunca sobrescreve. `listZip` valida o
  diretorio central sem extrair. O menu Start ganhou **Extrair ZIP** e **Compactar em ZIP**
  (PT/EN), com progresso, cancelamento, checagem de montagem do TF-2 e mensagens de erro
  localizadas; `Makefile` e `scripts/build-armhf.sh` incluem `zipops.cpp`.
- **Entrega icone:** `scripts/make_icon.py` agora gera PNG RGBA 48x48 com pasta em traco de
  4 px, cor #D2D2D2 sobre transparente, bbox 39x32 centralizado (comparado com os icones
  baixados do goodluckOS: apps/app-installer 38x38, guia/hello/poweroff 40x40, fallback 37x32).
  `packaging/icon.png` foi regenerado; `tests/app_zip_test.py` exige 48x48; README PT/EN,
  guias dos pacotes, `AGENTS.md` e textos do LEIA-ME/README.en foram atualizados.
- **Testes:** `tests/tests.cpp` ganhou `zip: criar, listar e extrair`, `zip: validacao e
  seguranca` e `app: compactar e extrair ZIP` (1984/1984 no total), cobrindo ida e volta de
  pasta/arquivo, modo executavel, pasta vazia, deflate, stored, cancelamento, troca de montagem,
  destino existente, symlink, CRC errado, caminhos maliciosos, ZIP64, senha, metodo invalido,
  duplicados e conflito arquivo/pasta. `tests/pty_test.py` ganhou `run_zip`: usa Python
  `zipfile` (Deflate) para conferir compatibilidade mutua, extrai um zip Deflate criado pelo
  Python, cria zip pelo app e confere conflito de extracao.
- **Pacotes da branch:** `scripts/package.sh` passou a gerar tambem `dist/update.zip` (e
  `.sha256`), com o mesmo layout do App Installer; o instalador reconhece a pasta `glosfiles`
  existente como atualizacao, preserva `data/`, e o zip tambem pode ser extraido sobre uma
  pasta `glosfiles/` existente. Os artefatos `dist/glosfiles.zip`, `dist/update.zip` e seus
  `.sha256` ficam versionados na branch `feat/zip-unzip` apenas para validacao do dono; quando
  a branch for encerrada, eles passam a assets da release.
- **Verificacao:** `make verify-all`: **1984/1984** unitarios, PTY PT/EN/ZIP, ASan+UBSan,
  instalador com `sh` e BusyBox passaram; `make check-version` PASS (1.4.0 em 8 arquivos/10
  pontos). Com Zig 0.17.1 e QEMU 8.2.2 do servidor, `make check-app-zip` recompilou o binario
  ARM novo (ELF32 ARM hard-float estatico, 802008 bytes; ZIP incluido), gerou
  `dist/glosfiles.zip`, `dist/update.zip` e `dist/glosfiles-r36s.zip`, passou em
  `tests/app_zip_test.py` sob QEMU (execucao, copia, idioma persistido e `update.zip`) e no
  leitor C++ real do App Installer (ancora 078c829). A compilacao ARM com `-Werror` ainda
  detectou e motivou a correcao de uma comparacao morta `count > 100000` em `zipops.cpp`
  (`uint16_t`); a checagem de ZIP64 (`count == 0xFFFF`) permanece. `shellcheck` foi executado
  a partir do pacote disponivel no servidor nos scripts alterados. Tambem foi conferido
  manualmente que o zip gerado pelo app passa em `python3 zipfile.testzip()` e `unzip -t`.
- **Revisao independente (Seer):** aprovada sem defeitos bloqueantes nas duas frentes do
  `AGENTS.md` (seguranca/correcao e instalacao/especificacao). O Seer reproduziu `make test`
  (1984/1984), `make e2e` (PT/EN/ZIP), `make test-sanitize` e `make check-version` (PASS
  1.4.0), alem de conferir de forma independente um zip Deflate de 380 KB byte a byte pelo
  `zipfile` do Python e ida-e-volta de 9 MB stored. Achados apenas informativos: a extracao usa
  `lstat` + `rename` (padrao single-user do app), `collectPlan` valida o tamanho total do
  caminho mas nao 255 bytes por componente (a extracao valida e o FAT32 impoe o limite) e
  pastas extraidas usam 0755 com setuid/setgid mascarado nos arquivos.
- **Validacao no R36S fisico:** nao testada; desempenho de Deflate em arquivos grandes no
  Cortex-A7, leitura/escrita em FAT32/SD real e o icone novo no launcher do console precisam de
  conferencia do dono.
- **Riscos residuais:** o compressor Deflate proprio usa Huffman fixo e janela LZ77 com cadeia
  limitada (razao de compressao modesta); arquivos acima de 8 MB sao guardados sem compressao;
  nao ha ZIP64, senha, criacao de link simbolico, sobrescrita ou selecao multipla; a extracao
  exige espaco livre para o conteudo declarado (o tamanho e limitado pelo declarado no
  diretorio central e conferido durante o inflate). A revisao independente foi aprovada; antes
  da main, recomenda-se validar o icone no launcher real e o desempenho do Deflate no R36S.

## 1.5.0 - Extrair ZIP, icone 48x48 e rolagem acelerada (2026-12-31)

- **Contexto:** o dono aprovou a extracao de ZIP e o icone 48x48 da branch de validacao, pediu
  remover a compactacao do menu, acelerar a passagem por muitos arquivos e publicar a release
  com um zip para instalacao do zero (`glosfiles.zip`) e um zip de atualizacao (`update.zip`)
  para instalacoes existentes, preservando `data/`. A branch `feat/zip-unzip` e encerrada depois
  da release.
- **ZIP:** o menu Start mantem somente **Extrair ZIP** / **Extract ZIP**; `MenuAct::CompressZip`,
  `App::executeZipCreate` e o item de menu foram removidos. O modulo `zipops` continua sem
  dependencia externa e mantem `createZip` como utilitario de baixo nivel usado pelos testes
  (inclusive para gerar fixtures Deflate), sem acao no app. A extracao mantem validacao de
  nomes/limites, CRC, staging oculto, rollback/limpeza, cancelamento e mensagens PT/EN.
- **Rolagem:** o loop de entrada agora limita o `poll` a 10 ms enquanto uma direcao esta
  segurada (antes o timeout de 200 ms fazia a repeticao acontecer so a cada ~200 ms). O
  `RepeatFilter` mantem a espera inicial de 350 ms, repete a cada 60 ms e acelera para 25 ms apos
  6 repeticoes seguidas, reiniciando ao soltar ou trocar de direcao; L1/R1 continuam paginando.
  Testes unitarios cobrem `active()`, a aceleracao e o reset.
- **Icone:** mantido o PNG RGBA 48x48, traco 4 px, cor #D2D2D2, bbox 39x32, aprovado pelo dono.
- **Pacotes:** `scripts/package.sh` gera `dist/glosfiles.zip` (instalacao do zero, App Installer)
  e `dist/update.zip` (mesmo layout, mesmo SHA-256, sem `data/`; o App Installer reconhece a
  pasta `glosfiles` como atualizacao preservando `data/language`, e extrair sobre uma pasta
  `glosfiles/` existente tambem preserva `data/`). O teste `tests/app_zip_test.py` valida os dois
  e simula a extracao sobre `data/language` existente. Os artefatos deixam de ser versionados no
  Git e passam a ser assets da release; a branch e apagada ao final.
- **Versao e docs:** 1.5.0 nos 8 arquivos/10 pontos; README PT/EN, guias dos pacotes, `AGENTS.md`
  e CHANGELOG PT/EN atualizados (Compactar em ZIP removido do menu e descricao da rolagem).
- **Verificacao:** `make verify-all` com Zig 0.17.1 e QEMU 8.2.2: **1996/1996** unitarios, PTY
  PT/EN/ZIP, ASan+UBSan, instalador `sh` e BusyBox passaram; `make check-app-zip` recompilou o
  binario ARM 1.5.0 (ELF32 ARM hard-float estatico, 797112 bytes), gerou os tres zips e validou
  `glosfiles.zip`/`update.zip` sob QEMU e no leitor C++ real do App Installer (ancora 078c829);
  `make check-version` PASS 1.5.0; ShellCheck sem avisos nos scripts. Depois do ajuste final da
  contagem do menu no teste QEMU, `make verify-all` e `make check-app-zip` foram repetidos no
  commit final da `main`.
- **Revisao independente (Seer):** aprovada nas duas frentes, sem defeito bloqueante. Frente 1
  (seguranca/correcao): remocao de `CompressZip`/`executeZipCreate` limpa, sem refs residuais em
  `src/`; `RepeatFilter` e o limite de 10 ms no `poll` corretos (aceleracao 60 ms -> 25 ms apos
  6 passos, reset ao soltar/trocar direcao, sem overflow/UB); extracao intacta. Achado
  informativo: a aceleracao vale para D-pad/analogico; no teclado do PC as setas repetem pelo
  auto-repeat do terminal (o texto "segurar acelera" do README continua verdadeiro). Frente 2
  (instalacao/especificacao): versao 1.5.0 consistente, contagem de menu 9->8 correta em todos
  os testes, `update.zip` sem `data/` e preservando `data/language`, docs publicos sem mencao a
  branch. Achados menores: o teste de `update.zip` usa `extractall` como proxy do merge do App
  Installer (o comportamento real na tela continua pendente no R36S) e os artefatos precisam sair
  do Git antes do commit final (feito).
- **Validacao no R36S fisico:** pendente para a 1.5.0 (e versoes anteriores); icone, rolagem
  real com D-pad, extracao em FAT32/SD e atualizacao pela tela do App Installer precisam de
  confirmacao do dono. A compatibilidade do `update.zip` com instalacoes anteriores na mesma
  pasta `glosfiles` foi conferida por estrutura/teste local; o comportamento de merge preservando
  `data/` e do App Installer do goodluckOS.
