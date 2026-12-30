## O que mudou

<!-- Resumo curto e por que. -->

## Portao de revisao

- [ ] Rodei `make verify-all` (ou justifique o que ficou de fora).
- [ ] **Frente 1, seguranca e correcao:** revisei o diff procurando limpeza em erro, cancelamento, `readdir`/`errno`, symlinks, limites (64 niveis, 255 bytes, espaco), TF-2 e sanitizacao do terminal.
- [ ] **Frente 2, instalacao e especificacao:** conferi cada afirmacao de README/README.pt-BR, INSTALL-ALTERNATIVE, CHANGELOG e REVISAO contra o codigo e os testes; validei instalador POSIX/BusyBox, pacote do App Installer e versao.
- [ ] Mudancas em sistema de arquivos, terminal/entrada ou instalador passaram por revisao independente nas duas frentes acima.
- [ ] Casos limite afetados foram testados ou registrados como risco/pendencia em `REVISAO.md`.
- [ ] Se a versao mudou, `make check-version` passa (8 arquivos documentados, 10 pontos).

## Evidencia

<!-- Cole comandos e resultados relevantes, e o que nao deu para testar (ex.: R36S fisico). -->
