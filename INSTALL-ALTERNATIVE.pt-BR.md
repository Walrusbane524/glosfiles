# Métodos alternativos de instalação

A instalação padrão no goodluckOS atual é pelo App Installer (`glosfiles.zip`); veja [README.pt-BR.md](README.pt-BR.md). Este documento cobre o instalador clássico para builds do goodluckOS sem o App Installer e as demais opções alternativas de instalação. Versão em inglês: [INSTALL-ALTERNATIVE.md](INSTALL-ALTERNATIVE.md).

## Instalador clássico (goodluckOS sem App Installer)

Use o instalador clássico em builds do goodluckOS anteriores ao App Installer (sem o PR #103) ou
se preferir instalar por script em `apps.puppy`; na `main` atual, prefira o App Installer acima.
O pacote pronto está em [Releases](https://github.com/Walrusbane524/glosfiles/releases/latest):
`glosfiles-r36s.zip`. Ele contém o binário ARM, o instalador, o `SHA256SUMS`, a documentação em
português e inglês e o código-fonte.
O instalador não compila nada e não altera o rootfs do sistema; ele só grava em `/home/player/`
(pasta `glosfiles/`, arquivo de menu `apps.puppy` e backup `apps.puppy.bak.*`).

Se depois você for migrar para o App Installer, desinstale antes a instalação clássica com
`sh instalar-no-console.sh --uninstall` para não ficar com duas entradas no launcher.

### Opção A: pelo leitor de cartão SD (não precisa de OTG)

Funciona mesmo quando o USB/OTG do console não conecta ao PC. A partição HOME do goodluckOS
é FAT32 e fica no **cartão TF-1** (o cartão do sistema); no console ela aparece como
`/home/player`.

1. Desligue o console e remova o cartão TF-1. O slot TF-2 é só para jogos e não serve para
   esta etapa.
2. Coloque o cartão num leitor de microSD no PC e abra a partição com rótulo **HOME**. No
   Windows ela aparece como uma unidade comum (por exemplo `E:`); não é a partição de boot.
3. Baixe `glosfiles-r36s.zip` na página de Releases e extraia no PC.
4. Instale em uma das duas formas:

   **Linux ou macOS (script):**

   ```sh
   # Linux: a pasta da partição HOME costuma ser /media/$USER/HOME
   # macOS: /Volumes/HOME
   sh glosfiles-r36s/instalar-no-console.sh --sd /media/$USER/HOME
   ```

   O `--sd` copia o binário para `HOME/glosfiles/glosfiles` e atualiza `HOME/apps.puppy`
   gravando o caminho do console, `COMMAND=/home/player/glosfiles/glosfiles`. Ele confere o
   SHA-256, cria backup do menu e recusa uma pasta que não pareça a partição HOME.

   **Windows (cópia manual):**

   - Copie a pasta `glosfiles-r36s\glosfiles` para a raiz da unidade HOME, ficando
     `HOME\glosfiles\glosfiles` (o arquivo `glosfiles` dentro da pasta `glosfiles`).
   - Se `HOME\apps.puppy` existir, faça uma cópia de segurança dele e acrescente no final o
     conteúdo de `glosfiles-r36s\apps.puppy.entry`. Salve mantendo o nome `apps.puppy` (sem
     `.txt`) e **sem BOM** (no Bloco de Notas, escolha codificação UTF-8 sem BOM; “UTF-8 com
     BOM” faz o Puppy ignorar a primeira entrada). O Bloco de Notas pode converter as quebras de
     linha para CRLF; o Puppy aceita, e o instalador clássico remove o BOM ao migrar o bloco.
   - Se `apps.puppy` não existir, copie `glosfiles-r36s\apps.puppy.entry` para a raiz da
     unidade HOME e renomeie a cópia para `apps.puppy`. Assim o arquivo fica sem BOM.
   - Não substitua as entradas que já existem no menu; só acrescente o bloco novo.
5. Ejete o cartão com segurança, recoloque no console e ligue. Abra o menu do Puppy de novo
   e entre em **Apps > glosfiles** (logo abaixo de System na `main` atual do goodluckOS; no fim
   da lista em builds antigos).

### Opção B: por MTP ou SSH (quando o OTG funciona)

1. Baixe `glosfiles-r36s.zip` na página de Releases.
2. Copie o zip para `/home/player/` por MTP (em `GA36MB -> HOME`) ou por `scp`.
3. No console (SSH, TTY USB ou terminal), rode:

   ```sh
   cd /home/player
   unzip -oq glosfiles-r36s.zip -d glosfiles-install
   sh glosfiles-install/glosfiles-r36s/instalar-no-console.sh
   ```

### Opção C: baixando direto no console

Com o R36S conectado à internet (Wi-Fi ou USB Network), rode como root no SSH:

```sh
cd /home/player
wget -O glosfiles-r36s.zip https://github.com/Walrusbane524/glosfiles/releases/latest/download/glosfiles-r36s.zip
unzip -oq glosfiles-r36s.zip -d glosfiles-install
sh glosfiles-install/glosfiles-r36s/instalar-no-console.sh
```

Depois de qualquer uma das opções, abra o menu do Puppy de novo (ou reinicie o console) e
entre em **Apps > glosfiles**. O instalador confere o SHA-256 do
binário antes de copiar.

> O repositório é público, então o `wget` sem login (Opção C) funciona quando o GitHub está
> acessível.

O campo `TERMINAL=1` faz o Puppy entregar o `/dev/tty1` ao app pelo `appctl`, como nos outros
apps de terminal do goodluckOS.

### Ativar SSH no R36S

O USB do R36S vem em modo MTP. Para usar SSH e `scp`, ative **System Settings > USB > Network**
no console (ou rode `doas usb-mode.sh network` pelo console serial). O PC recebe `192.168.36.2`
e o console fica em `192.168.36.1`:

```sh
scp glosfiles-r36s.zip root@192.168.36.1:/home/player/
ssh root@192.168.36.1
```

As credenciais padrão do goodluckOS são `root` / `root`; troque a senha se ainda não trocou.
Enquanto a rede USB está ativa, o MTP fica desligado. `usb-mode.sh mtp` volta ao MTP.

### Atualizar e desinstalar (instalador clássico)

- **Atualizar:** baixe o zip novo e rode o instalador de novo (no console, ou no PC com
  `--sd` apontando para a partição HOME montada). O binário é trocado de forma atômica e o
  bloco do app em `apps.puppy` é atualizado sem duplicar a entrada.
- **Desinstalar:** rode `sh instalar-no-console.sh --uninstall` dentro da pasta extraída
  (ou `--uninstall --sd /media/$USER/HOME` pelo cartão). Isso remove o binário, o ícone, o
  idioma salvo e somente o bloco do glosfiles; os demais apps são preservados.

O instalador clássico também copia `icon.png` (pasta clara em traço fino sobre transparente,
48x48, no mesmo tamanho dos ícones do sistema do goodluckOS) e aponta
`ICON=/home/player/glosfiles/icon.png` no `apps.puppy`. O launcher desenha ícones de até
192x128 no tamanho original; o ícone quadrado antigo do logo do goodluckOS era maior e
acabava cortado em cima e embaixo.

## Ordem dos grupos no launcher (instalador clássico)

O instalador clássico grava `CATEGORY=Apps` em `HOME/apps.puppy`. Na `main` atual do goodluckOS
(que inclui o App Installer do PR #103), o launcher coloca a linha **Apps** logo abaixo de
**System**, então a instalação clássica também aparece ali, junto com os apps instalados pelo App
Installer; quem decide essa ordem é o goodluckOS e o glosfiles só escreve o bloco no menu da HOME.
Em builds antigos do goodluckOS, sem a rotação da linha Apps, a mesma entrada aparece como grupo
**Apps** no fim da lista. O antigo patch opcional `goodluckos-applications-row.patch` foi removido
na 1.3.1 porque o launcher da main já inclui a rotação e o patch não se aplica mais; a instalação
pelo App Installer (`glosfiles.zip`) é o método padrão na `main` atual.
