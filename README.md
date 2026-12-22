# Explorador de Arquivos para goodluckOS (R36S)

Aplicativo de terminal, controlado pelo gamepad, para navegar e gerenciar arquivos no
R36S com goodluckOS. Foi escrito em C++17, sem ncurses/SDL, usando leitura direta de
`/dev/input/event*` e sequências ANSI/VT100. O binário armhf é estático e não exige
nenhuma biblioteca ou utilitário novo no console.

Nome de trabalho do pacote: **glosfiles** (versão 1.0.1).

## Destaques

- **Dois painéis** (A e B) no estilo de gerenciadores de arquivos clássicos, com
  listagem de nome, tipo (`D` pasta, `F` arquivo, `L` link, `?` outro), tamanho,
  data e espaço livre do volume ativo.
- **Operações**: copiar, mover, apagar (com confirmação), renomear e criar pasta.
- **Teclado virtual** desenhado na interface para digitar nomes sem teclado físico.
- **Locais**: Home, ROMs, Saves e Estados do RetroArch, cartão TF-2 (quando montado)
  e raiz do sistema (somente leitura).
- **Cuidados com cartão**: confirmação com “Cancelar” como padrão, checagem de espaço
  livre antes de copiar, cópia para arquivo temporário com `fsync` e troca atômica,
  progresso com cancelamento por B, e nunca segue links simbólicos ao copiar ou apagar.
- **Proteção de escrita**: só permite gravar em `/home/player` e em `/media/external`
  (este último somente quando montado). O resto do sistema é navegável apenas para
  leitura.
- **Fallback de teclado**: setas, Enter, Esc, X, Y, Tab e M funcionam em um terminal
  comum para testes no PC.

## Controles

| Ação | Gamepad | Teclado (testes no PC) |
| :--- | :--- | :--- |
| Mover seleção | D-pad / stick esquerdo | Setas |
| Abrir pasta / confirmar | A (físico) | Enter |
| Voltar / cancelar | B (físico) | Esc |
| Copiar selecionado para o outro painel | X | X |
| Mover selecionado para o outro painel | Y | Y |
| Página anterior / próxima | L / R | Page Up / Page Down |
| Menu de locais | Select | Tab |
| Menu de ações / sair | Start | M |
| Trocar painel ativo | Esquerda / Direita (D-pad ou stick) | Setas Esquerda/Direita |

Lembrete importante do goodluckOS: o perfil oficial do gamepad em
`/etc/profile.d/sdl_controller.sh` mapeia o **botão físico A** para `BTN_B` no evdev
(e o B para `BTN_A`). O app segue esse perfil por padrão. Se no seu R36S os botões
A/B estiverem invertidos, use `--swap-ab` (ou `GLOSFILES_SWAP_AB=1`).

### Menu Start

- Copiar para o outro painel (X)
- Mover para o outro painel (Y)
- Renomear
- Nova pasta
- Apagar
- Mostrar ocultos: sim/não
- Locais
- Ajuda
- Sair

### Teclado virtual

- Layout em 80 colunas: números, letras, `- _ . /`, barra de espaço, apagar, limpar.
- **SHIFT** alterna maiúsculas/minúsculas.
- **123 / ABC** alterna para a página de símbolos (`! @ # $ % & * ( ) ?`, etc.).
- **< / >** movem o cursor de texto; **OK** confirma; **CANCELAR** ou B fecha.
- Nomes inválidos (vazio, `.`, `..`, `/`, caracteres de controle, e no FAT/exFAT
  `<>:"/\|?*`, ponto final, espaços nas pontas) são recusados com aviso na tela.

## Instalação no R36S

O pacote pronto é `dist/glosfiles-r36s.zip`. Ele contém o binário, o instalador,
o atalho pronto, a documentação e o código-fonte.

### Opção A: instalador (mais simples)

1. Copie a pasta `glosfiles-r36s` para o console (via MTP em `GA36MB -> HOME`, ou
   `scp` com o console em modo rede USB, ou direto no cartão SD na partição HOME).
2. No console (SSH, TTY USB ou terminal), rode:

   ```sh
   sh /home/player/glosfiles-r36s/instalar-no-console.sh
   ```

3. O script:
   - copia o binário para `/home/player/glosfiles/glosfiles` com permissão 755;
   - acrescenta o bloco `[ENTRY]` em `/home/player/apps.puppy` (fazendo backup
     `apps.puppy.bak.<data>` antes);
   - é idempotente: se o atalho já existir, não duplica.

4. Volte ao menu do Puppy (ou reinicie o console). O app aparece na categoria
   **Applications** como **Explorador de Arquivos**.

### Opção B: manual / cartão SD

Com o cartão SD no PC, monte a partição HOME (a segunda partição do cartão) e:

1. Copie `glosfiles/glosfiles` para `HOME/player/glosfiles/glosfiles`.
2. Garanta permissão de execução (`chmod 755`) e dono `player` (uid 1000) ao copiar
   como root.
3. Acrescente o conteúdo de `apps.puppy.entry` ao final de `HOME/player/apps.puppy`:

   ```ini
   [ENTRY]
   CATEGORY=Applications
   NAME=Explorador de Arquivos
   DESCRIPTION=Navegue e gerencie arquivos com o gamepad
   TERMINAL=1
   COMMAND=/home/player/glosfiles/glosfiles
   ICON=/usr/share/icons/glos-logo.png
   ```

O campo `TERMINAL=1` é o que faz o Puppy entregar o `/dev/tty1` ao app via
`appctl`, exatamente como nos outros apps de terminal do goodluckOS.

### Desinstalar

- Apague `/home/player/glosfiles`.
- Remova o bloco `[ENTRY]` cujo `NAME=Explorador de Arquivos` de
  `/home/player/apps.puppy` (ou restaure o backup `.bak`).

## Segurança e comportamento

- **Onde pode gravar**: `/home/player` e `/media/external` (TF-2), ambos configuráveis
  apenas para desenvolvimento/testes com `--allow-write`. A verificação resolve o
  diretório pai com `realpath`, então um link simbólico dentro de Home apontando para
  `/etc` não permite escrita fora das raízes.
- **TF-2**: o ponto `/media/external` só é considerado gravável se aparecer em
  `/proc/self/mountinfo`. O menu de locais só mostra “Cartao TF-2” quando montado. A
  cada segundo o app verifica se o cartão sumiu; se algum painel estiver dentro dele,
  volta para Home e avisa. Remover o cartão durante uma cópia faz a escrita falhar com
  erro na tela.
- **Apagar/substituir**: nunca ocorre com um toque só. Primeiro abre confirmação com
  “Cancelar” selecionado; é preciso ir para “Apagar”/“Substituir” e confirmar. Como
  FAT/exFAT não tem lixeira, o texto avisa que não há como desfazer.
- **Cópia**: verifica espaço livre antes; grava em um arquivo temporário de nome
  curto (`.glosfiles-part-<pid>-<seq>`) na mesma pasta do destino, chama `fsync`,
  fecha e renomeia para o nome final. O temporário não usa o nome final como
  prefixo, então nomes longos (perto de 255 bytes, comuns no FAT) copiam normalmente.
  Em erro ou cancelamento remove o temporário e o que já tinha sido criado. Mover no
  mesmo sistema de arquivos usa `rename`; entre sistemas diferentes copia e só depois
  apaga a origem, avisando se a remoção da origem falhar.
- **Progresso**: arquivos grandes mostram barra, porcentagem e bytes; **B** cancela.
- **Nomes**: validação extra em FAT/exFAT (caracteres proibidos, ponto final); erros
  do sistema (arquivo em uso, permissão, disco cheio) viram mensagem na tela.
- **Links simbólicos**: são copiados como links; não são seguidos em cópias
  recursivas nem em exclusões. Copiar um link para FAT/exFAT falha com mensagem clara,
  pois esses sistemas não suportam links.
- **Tela**: 80x30 na fonte do console do R36S, adaptando-se a 60x20 ou maior. As
  strings da interface são ASCII de propósito (sem acentos), para não depender de
  glifos extras da fonte do console. Nomes UTF-8 com acentos latinos (uma célula por
  caractere) mantêm o alinhamento; caracteres largos (CJK, emoji) ou combinantes não
  são calculados em colunas e podem desalinhar a linha. No teclado virtual, o campo
  de texto rola para manter o cursor `|` visível mesmo em nomes maiores que a caixa.

## Compilação

### Testes e binário nativo (PC/servidor)

```sh
make            # gera build/glosfiles
make test       # compila e roda os testes offline
make armhf      # gera dist/glosfiles-armhf (precisa de zig ou g++ cruzado)
```

Requisitos: `g++` com C++17 para os testes nativos. Para o ARM, o script
`scripts/build-armhf.sh` usa **Zig 0.17.1** (alvo `arm-linux-musleabihf`, binário
estático) se `zig` estiver no `PATH` ou em `ZIG=/caminho/para/zig`; se não houver Zig,
tenta `arm-linux-gnueabihf-g++` com flags Cortex-A7/NEON hard-float.

Exemplo usado neste ambiente:

```sh
ZIG=/caminho/zig/zig ./scripts/build-armhf.sh
# Compilador: 0.17.1 (zig c++, alvo arm-linux-musleabihf)
# dist/glosfiles-armhf: ELF 32-bit LSB executable, ARM, EABI5, statically linked, stripped
```

Resultado gerado:

- Tamanho: **625.728 bytes**
- SHA-256: `0d85be6ae616953c051491d514cf47d854395e0b14e5f3464219e0f5c545ded0`
- `readelf`: ELF32, ARM, EABI5, hard-float ABI, CPU `cortex-a7`, arquitetura v7,
  VFPv4, sem seção dinâmica (não depende de bibliotecas do console).

### Testes realizados

- **529/529 verificações** em 15 grupos de testes offline (`make test`), cobrindo:
  caminhos, desenho/UTF-8, listagem, nomes FAT, cópia/movimentação/remoção/renomeação,
  cancelamento, espaço insuficiente, política de escrita e symlinks, teclado virtual,
  decodificação do gamepad (incluindo stick 0..255, D-pad, hat e A/B), repetição
  automática, navegação, menus, locais, confirmação de exclusão, sobrescrita,
  progresso, cancelamento, desenho em 80x30 e 60x20, nomes longos de 240 bytes,
  renomear para hardlink existente, destino pasta recusado antes da confirmação e
  cursor do teclado sempre visível. Também passam com AddressSanitizer e
  UndefinedBehaviorSanitizer.
- **Teste de ponta a ponta com pseudo-terminal** (`tests/pty_test.py`): inicia o app
  de verdade, entra e volta de pasta, copia com X, apaga com menu + confirmação,
  abre/cancela o teclado virtual, abre locais, sai pelo menu e confere o código 0 e a
  restauração do terminal. Passou tanto com o binário nativo quanto com o binário
  **armhf rodando sob `qemu-arm-static`**.
- Todos os testes são offline; nenhum acessa a rede. Os arquivos de teste são criados
  em `/tmp/opencode` e removidos ao final.

### Empacotamento

```sh
./scripts/package.sh
# gera dist/glosfiles-r36s.zip com binario, instalador, LEIA-ME, fonte e Buildroot
```

## Integração no Buildroot do goodluckOS (opcional)

Os arquivos estão em `packaging/rootfs/package/glosfiles/` (e prontos no zip em
`fonte/packaging/rootfs/package/glosfiles/`, já com os fontes ao lado). Para empacotar
o app no firmware, **sem alterar o repositório original do usuário**:

1. Copie a pasta `glosfiles/` (`.mk`, `Config.in` e os `.cpp/.hpp` de `src/`) para
   `rootfs/package/glosfiles/` no seu clone do goodluckOS.
2. Registre em `rootfs/package/Config.in`:
   ```make
   source "../package/glosfiles/Config.in"
   ```
3. Habilite em `rootfs/configs/goodluck_defconfig`:
   ```
   BR2_PACKAGE_GLOSFILES=y
   ```
4. Opcional: adicione o bloco `[ENTRY]` em `rootfs/board/my-device/rootfs-overlay/usr/share/puppy/apps.puppy`
   ou `home/overlay/apps.puppy` com `COMMAND=/usr/bin/glosfiles`.
5. Rode o build do rootfs normalmente (`rootfs/start.sh` e `scripts/build.sh`).
   O pacote instala `/usr/bin/glosfiles` e depende apenas do C++ já habilitado
   (`BR2_INSTALL_LIBSTDCPP`), sem novas bibliotecas.

## Estrutura do projeto

```
glosfiles/
  src/
    main.cpp        terminal, sinais, loop principal
    app.hpp/cpp     estado da UI, painéis, menus, confirmações, operações
    canvas.hpp/cpp  tela virtual 80x30 e renderização ANSI
    pathutil...     caminhos, tamanhos, datas, UTF-8
    fsops...        listagem, cópia/movimento/remoção/renomeação, espaço
    policy...       política de escrita e checagem de montagem
    keyboard...     teclado virtual (estado puro e testável)
    input...        leitura evdev do gamepad, stick, repetição e teclado
  tests/
    tests.cpp       testes offline
    pty_test.py     teste de ponta a ponta em pseudo-terminal
  scripts/
    build-armhf.sh  cross-compile armhf
    package.sh      monta o zip de distribuição
  packaging/
    apps.puppy.entry
    instalar-no-console.sh
    LEIA-ME.txt
    rootfs/package/glosfiles/{glosfiles.mk,Config.in}
```

## Decisões de projeto

- **C++17 com POSIX puro e estático**: o rootfs do goodluckOS não tem compilador e
  tem glibc/armhf; um binário musl estático evita depender da versão exata de
  bibliotecas e funciona sem instalar nada. Não foi usado Rust, Node ou Python.
- **Entrada direta por evdev**: a regra udev do gamepad o marca como joystick e não
  gera setas/Enter para o terminal; ler `/dev/input/event*` por conta própria permite
  que o app funcione dentro do `tty1` sem `evsieve` global e sem interferir no Puppy
  ou nos jogos. O usuário `player` já pertence ao grupo `input` no rootfs
  (`rootfs/board/my-device/users.txt`).
- **A/B do goodluckOS**: o mapeamento padrão foi tirado do perfil SDL oficial do
  firmware; `--swap-ab` cobre variações de placa.
- **Repetição**: 350 ms de espera e depois a cada 60 ms, com zona morta do stick
  (pressão em 16000, soltura em 8000 na escala SDL), imitando o Puppy.
- **Sem ncurses/SDL**: menos dependências e mais controle sobre o desenho; o custo é
  desenhar texto/estilo manualmente e manter a interface ASCII.

## Limitações e o que ainda precisa ser verificado no aparelho

- **Não foi testado no R36S físico** (o cartão não estava conectado ao PC e não havia
  imagem disponível). Validado no servidor (nativo) e com o binário armhf sob emulação
  QEMU. Ainda precisam de confirmação no hardware:
  - leitura do gamepad real em `/dev/input/event*` pelo usuário `player`;
  - aparência/fonte do console em 640x480 e as cores ANSI;
  - montagem/remoção real do TF-2 em `/media/external`;
  - desempenho de cópia em cartões SD reais.
- O mapeamento A/B pode variar por unidade/placa; se estiver trocado, use `--swap-ab`.
- Não há lixeira (FAT/exFAT não suporta); exclusão é definitiva após confirmação.
- Não há seleção múltipla, área de transferência persistente, extração de arquivos
  compactados, visualização de conteúdo nem edição de texto.
- Copiar arquivos especiais (FIFO, socket, dispositivo) é recusado; links simbólicos
  não podem ser copiados para FAT/exFAT.
- Renomear para maiúsculas/minúsculas em sistemas case-insensitive pode depender do
  suporte do sistema de arquivos; erros são mostrados.
- A exclusão não mostra barra de progresso (apenas a cópia/movimentação mostra).

## Registro

- **2026-12-22**: versão inicial 1.0.0 criada do zero; fontes, testes offline
  (497 verificações), teste de ponta a ponta em pseudo-terminal (nativo e armhf via
  QEMU), binário armhf estático e pacote de distribuição com instalador e arquivos
  de Buildroot.
- **2026-12-22 (revisão 1.0.1)**: revisão de código encontrou e corrigiu:
  cópia de arquivo com nome longo falhando por `ENAMETOOLONG` no temporário (agora o
  temporário tem nome curto próprio); pedido de “Substituir” seguido de erro quando
  o destino era uma pasta com o mesmo nome (agora recusa antes, com mensagem clara);
  renomear para um nome que já era hardlink do mesmo arquivo fingindo sucesso (agora
  recusa); cursor do teclado virtual sumindo em nomes longos (campo agora rola).
  Também corrigidos `f_frsize` zero em `statvfs` e o parâmetro `maxDepth` ignorado em
  `treeSize`. Testes: 529/529. Binário e zip regerados.
