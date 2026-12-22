# Revisão do glosfiles 1.0.2

Revisão feita em 2026-12-22 sobre o código inicial 1.0.0, confrontando-o com a especificação
do explorador de arquivos e com o funcionamento real do goodluckOS (Puppy, `appctl`, HOME em
FAT32, `apps.puppy` e perfil SDL do gamepad).

Foram duas frentes independentes: correção/segurança do código C++ e integração/instalação.
Os achados abaixo foram conferidos no código e, quando possível, cobertos por teste de regressão.

## Achados corrigidos

| Gravidade | Problema encontrado | Correção aplicada | Evidência |
| :--- | :--- | :--- | :--- |
| Alta | Laços de `readdir` ignoravam erro de leitura. Uma falha de I/O podia fazer a cópia de uma pasta terminar "com sucesso" sem todos os arquivos e, em mover entre volumes, apagar a origem em seguida. | Todos os laços verificam `errno` depois de `readdir`. A cópia falha, limpa o destino e não remove a origem. | Revisão de `treeSizeRec`, `copyOne`, `removeRec`, `checkTreeDepth`, `listDirectory` e `directoryHasExactName`. Falha de I/O não foi injetada em teste. |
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
- **Falha de I/O em `readdir` não foi injetada.** A correção foi revisada no código, mas não há
  teste que simule `EIO` no meio de uma pasta.
- **Durabilidade:** arquivos copiados recebem `fsync`; mover entre volumes chama `syncfs` antes
  de apagar a origem. Cópia simples não sincroniza o diretório pai, e queda de energia não foi
  testada. Uma interrupção pode deixar um `.glosfiles-part-*`/`.glosfiles-link-*` oculto.
- **TOCTOU local:** a política resolve o diretório pai com `realpath` e a cópia não segue links,
  mas não usa `openat`/`openat2` com `RESOLVE_BENEATH`. Um atacante local que altere pastas
  exatamente entre a checagem e a operação não está no modelo de ameaça deste console.
- **Unicode:** a tela conta caracteres UTF-8, não largura de coluna. CJK, emoji e marcas
  combinantes podem desalinhar; acentos latinos simples são o caso suportado.
- **Instalador:** foi testado com `dash` e BusyBox `sh` em pastas temporárias, não em FAT32 real.
  Em FAT32, `chmod`/`chown` podem ser ignorados; as permissões vêm da montagem da HOME.
- **Buildroot:** os arquivos opcionais não foram compilados dentro de um build completo do
  goodluckOS nesta revisão; a instalação sem rebuild não depende deles.
- **Nomes FAT:** nomes reservados do Windows (`CON`, `NUL`, `COM1` etc.) não são bloqueados.
- **Exclusão:** não tem barra de progresso nem cancelamento; árvores acima de 64 níveis são
  recusadas por inteiro.

## Evidências executadas

- `make check`: **556/556** verificações unitárias, teste de ponta a ponta em pseudo-terminal
  (binário nativo) e teste do instalador com `dash`.
- O mesmo teste do instalador passou com BusyBox `sh` e utilitários BusyBox.
- Testes unitários e de pseudo-terminal passaram com **AddressSanitizer + UndefinedBehaviorSanitizer**.
- Binário ARM 1.0.2 gerado com Zig 0.17.1; teste de pseudo-terminal passou sob `qemu-arm-static`.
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
