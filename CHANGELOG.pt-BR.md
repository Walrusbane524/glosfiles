# Registro de alterações

Veja também a versão em inglês: [CHANGELOG.md](CHANGELOG.md).

## 1.5.0 (2026-12-31)

- **Extração de ZIP no menu Start:** **Extrair ZIP** extrai o `.zip` selecionado na pasta atual,
  com progresso, cancelamento, textos PT/EN, conferência de CRC e limpeza em falha. O módulo
  interno `zipops` trata stored e Deflate (blocos fixos e dinâmicos) sem bibliotecas externas;
  recusa caminho absoluto, `..`, barra invertida, nomes duplicados, symlinks, senha, ZIP64 e
  outros métodos, e nunca sobrescreve itens existentes. **Compactar em ZIP foi removido do
  menu**; a criação de ZIP não é mais um recurso do app.
- **Rolagem rápida pelos arquivos:** segurar o D-pad ou o analógico agora repete sem esperar o
  timeout de 200 ms (o loop de entrada acorda a cada 10 ms enquanto há direção segurada), começa
  após 350 ms a cada 60 ms e acelera para 25 ms depois de seis passos; L1/R1 continuam paginando.
- **Ícone do app:** regenerado em 48x48 RGBA com traço de 4 px `#D2D2D2`, no mesmo padrão dos
  ícones do sistema do goodluckOS, em vez de preencher um canvas 192x128.
- **Pacotes da release:** `glosfiles.zip` é o pacote do App Installer para instalação do zero e
  `update.zip` usa o mesmo layout para atualizar uma instalação existente preservando `data/`
  (incluindo o idioma salvo).
- **Reorganização da documentação:** o changelog saiu de `README.md` e `README.pt-BR.md` para
  arquivos próprios (`CHANGELOG.md` e `CHANGELOG.pt-BR.md`); os READMEs agora documentam somente
  a instalação padrão pelo App Installer, e os métodos alternativos com o instalador clássico
  foram para `INSTALL-ALTERNATIVE.md` e `INSTALL-ALTERNATIVE.pt-BR.md`.

- **1.4.0 (2026-12-27):** o App Installer (`glosfiles.zip`) passa a ser o método padrão de
  instalação na documentação PT/EN, nos guias dos pacotes e no `AGENTS.md`; o instalador clássico
  (`glosfiles-r36s.zip`) fica como alternativa para builds do goodluckOS sem o App Installer. Sem
  mudança de comportamento do binário; versão atualizada nos 8 arquivos/10 pontos.
- **1.3.1 (2026-12-27):** compatibilidade com a `main` do goodluckOS depois do PR #103 (App
  Installer e linha **Apps** do launcher mergeados): âncora do App Installer movida para o commit
  `078c829` da main (mesmo SHA-256 do `app-installer.cpp`); o instalador clássico e o
  `apps.puppy.entry` agora gravam `CATEGORY=Apps`, então a instalação clássica aparece na linha
  Apps logo abaixo de System na `main` atual (no fim da lista em builds antigos); removido o patch
  obsoleto do launcher `goodluckos-applications-row.patch` e atualizados documentação, scripts do
  pacote e testes; sem mudança de comportamento do binário do app.
- **1.3.0 (2026-12-23):** leitor de arquivos de texto somente leitura embutido: **A** em um
  arquivo de texto abre em tela cheia com suporte a UTF-8, UTF-16 (BOM) e ANSI/Windows-1252,
  recusa de binários, quebra de linhas, expansão de TAB, rolagem por linha/página, textos PT/EN,
  limite de 16 MB e 100.000 linhas visuais. Inclui as mudanças pós-1.2.0: L1/R1 movem o cursor
  do texto ao renomear ou criar pasta; o cursor de texto pisca durante a edição; o launcher e o
  App Installer mostram o
  app como `glosfiles` com a descrição em inglês `Browse and manage files with the gamepad`; o
  instalador clássico migra a entrada antiga `Explorador de Arquivos`; o projeto é licenciado sob
  GPL-2.0-only (`LICENSE` nos pacotes, avisos SPDX e aviso GPLv2 no patch opcional do launcher);
  job ARM do CI fixado no Ubuntu 24.04.
- **1.2.0 (2026-12-22):** feedback do uso real no R36S. Nome selecionado rola como letreiro
  quando não cabe (sem perder linhas da lista); linha de ociosidade mostra tipo, tamanho e data
  do item; interface em português e inglês no mesmo binário, com troca no menu Start, `--lang`,
  `GLOSFILES_LANG` e persistência em `data/language`; ícone de pasta 192x128 no estilo dos
  ícones do goodluckOS (o logo quadrado era cortado pelo launcher), usado tanto no pacote
  clássico quanto no App Installer; patch opcional para o launcher colocar Applications abaixo
  de System na instalação clássica. Testes novos para letreiro, linha de ociosidade, erros em
  inglês, troca de idioma/persistência, ícone e desinstalação. Correções da revisão: rollback
  seguro ao cancelar mover com substituição entre volumes, revalidação da identidade do TF-2
  durante cópia/movida, temporários privados no instalador, `data/language` sem travar em FIFO,
  validação UTF-8 completa, erros de `errno` traduzidos e BOM/CRLF no `apps.puppy`.
  Documentação em inglês e português (`README.md`, `README.pt-BR.md` e guias rápidos nos pacotes).
- **1.1.0 (2026-12-22):** pacote `glosfiles.zip` no formato do App Installer do goodluckOS
  (PR #103, branch `appInstaller`): `app.puppy` com `TERMINAL=1` e `COMMAND=./glosfiles`, ícone
  `glos-logo-sm.png` do goodluckOS, binário estático. `scripts/package.sh` gera os dois pacotes
  (e ignora `__pycache__`/`.pyc`); `tests/app_zip_test.py` valida o zip pelas regras do instalador
  e executa o app extraído a partir da pasta do app; `tests/app_installer_real_test.py` compila o
  leitor C++ real do commit fixado (`a7c9b18e14bdb46e25bd65d7373902e645c5ac12`, SHA-256 conferido)
  e testa o zip e um zip corrompido. Revisão pós-entrega: `AGENTS.md` e template de PR com o
  portão de revisão em duas frentes; CI com `check`, `shellcheck` e `arm-package` (QEMU + leitor
  real); `-Werror` no build nativo e ARM; `make check-version`, `test-sanitize`, `test-busybox` e
  `verify-all`; `check-app-zip` detecta `qemu-arm-static` no `PATH`; ponto de injeção de `EIO` em
  `readdir` coberto por testes (591 verificações); título de `REVISAO.md` alinhado à versão.
  Testes clássicos seguem passando. Não testado no console físico nem com o App
  Installer/launcher compilados de verdade.
- **1.0.2 (2026-12-22):** instalação sem OTG pelo leitor de cartão SD na partição HOME
  (TF-1), com `--sd` no instalador e instruções para Windows, Linux e macOS; instalador
  aceita `shasum`/`openssl` quando não há `sha256sum`. Testes do instalador cobrem o modo
  cartão e a recusa de pasta errada.
- **1.0.1 (2026-12-22):** revisão de código; correções de segurança e confiabilidade em
  `fsops`, política de escrita, TF-2, renomeação, teclado virtual e terminal; instalador atômico
  com SHA-256, atualização idempotente e desinstalação; testes portáveis e CI. Ver
  [REVISAO.md](REVISAO.md).
- **1.0.0 (2026-12-22):** versão inicial.
