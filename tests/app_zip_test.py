#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
"""Valida dist/glosfiles.zip no formato do App Installer do goodluckOS (main).

Ancora de versao do instalador (nao mudar sem reler o arquivo):
  - PR: https://github.com/CodeZombie/goodluckOS/pull/103 (mergeado na main)
  - commit fixado: 078c829924f59c08a37246c48005c432fcc035b1
  - arquivo: rootfs/package/app-installer/app-installer.cpp
  - SHA-256 do arquivo: b609a769820bfb6b209fa1940bf7c79e8af4babf1110c903df3de7302c7c3b46

O instalador do goodluckOS le o zip com codigo proprio e recusa o arquivo inteiro
antes de gravar qualquer coisa. Este teste reproduz essas regras de inspecao e,
se o binario ARM puder rodar (--qemu), extrai o zip para uma HOME temporaria
como o instalador faz e executa o app como o launcher executa (pasta do app
como cwd). O leitor C++ real do commit fixado e compilado e executado por
tests/app_installer_real_test.py; se o arquivo mudar, atualize a ancora nos dois
testes e em AGENTS.md.

Uso:
  python3 tests/app_zip_test.py [--qemu CAMINHO] [--skip-run] dist/glosfiles.zip
"""
import io
import os
import shutil
import struct
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
sys.dont_write_bytecode = True  # nao deixar tests/__pycache__ no repositorio

ROOT = os.path.dirname(HERE)
FOLDER = "glosfiles"
APP_NAME = "glosfiles"
APP_DESCRIPTION = "Browse and manage files with the gamepad"
LICENSE_NAME = "LICENSE"
BIN_NAME = "glosfiles"
ICON_NAME = "icon.png"
KB = 1024
MAX_ICON_SIDE = 1024
MAX_ICON_BYTES = 1 << 20
SPARE_BYTES = 8 << 20  # o instalador exige espaco para o app + 8 MiB


class Bad(Exception):
    pass


def need(cond, msg):
    if not cond:
        raise Bad(msg)


def trim(s):
    return s.strip(" \t\r\n")


def valid_folder_name(s):
    if not s or len(s) > 128 or s[0] == "." or s[-1] in " .":
        return False
    for ch in s:
        if ord(ch) < 0x20 or ord(ch) == 0x7F or ch in '/\\:*?"<>|':
            return False
    return True


def junk(name):
    if name.startswith("__MACOSX/"):
        return True
    base = name.rstrip("/").rsplit("/", 1)[-1].lower()
    return base.startswith("._") or base in (".ds_store", "thumbs.db", "desktop.ini")


def safe_relative(rel):
    if not rel or rel.startswith("/"):
        return False
    for part in rel.split("/"):
        if part in ("", ".", ".."):
            return False
        for ch in part:
            if ord(ch) < 0x20 or ord(ch) == 0x7F or ch in '\\:*?"<>|':
                return False
    return True


def parse_zip_strict(data):
    """Espelha Zip::open e checkEntry de app-installer.cpp."""
    size = len(data)
    need(size >= 22, "zip: arquivo pequeno demais")
    tail = min(size, 22 + 0xFFFF)
    base = size - tail
    eocd = -1
    for i in range(tail - 22, -1, -1):
        if data[base + i:base + i + 4] == b"PK\x05\x06":
            eocd = base + i
            break
    need(eocd >= 0, "zip: assinatura final (EOCD) nao encontrada")
    sig, disk, cd_disk, n_disk, count, cd_size, cd_offset, _ = struct.unpack_from(
        "<IHHHHIIH", data, eocd)
    need(disk == 0 and cd_disk == 0 and n_disk == count, "zip: nao deveria ser multi-parte")
    need(count != 0xFFFF and cd_size != 0xFFFFFFFF and cd_offset != 0xFFFFFFFF,
         "zip: formato zip64/maior que 4 GB nao e aceito pelo instalador")
    need(cd_offset + cd_size <= size, "zip: diretorio central fora do arquivo")
    entries = []
    p = cd_offset
    for _ in range(count):
        need(p + 46 <= cd_offset + cd_size, "zip: diretorio central truncado")
        (csig, made_by, _need, flags, method, _mt, _md, crc, csize, usize,
         nlen, elen, clen, disk_start, _iattr, eattr, off) = struct.unpack_from(
            "<IHHHHHHIIIHHHHHII", data, p)
        need(csig == 0x02014B50, "zip: entrada central invalida")
        need(disk_start == 0, "zip: entrada de disco multi-parte nao suportada")
        need(p + 46 + nlen + elen + clen <= cd_offset + cd_size, "zip: entrada central truncada")
        raw_name = data[p + 46:p + 46 + nlen]
        try:
            raw = raw_name.decode("utf-8")
        except UnicodeDecodeError:
            raise Bad("zip: nome de entrada nao e UTF-8 valido")
        p += 46 + nlen + elen + clen
        need(csize != 0xFFFFFFFF and usize != 0xFFFFFFFF and off != 0xFFFFFFFF,
             "zip: campo zip64 numa entrada (nao suportado)")
        need(off < size and data[off:off + 4] == b"PK\x03\x04",
             "zip: cabecalho local invalido em %r" % raw)
        need(not (flags & 1), "zip: protegido por senha (%r)" % raw)
        need(method in (0, 8), "zip: metodo de compressao nao aceito em %r" % raw)
        is_link = (made_by >> 8) == 3 and ((eattr >> 16) & 0xF000) == 0xA000
        need(not is_link, "zip: contem link simbolico (%r)" % raw)
        need("\\" not in raw, "zip: nome com barra invertida (%r)" % raw)
        name = raw
        is_dir = name.endswith("/")
        rel = name[:-1] if is_dir else name
        need(safe_relative(rel), "zip: nome que o cartao nao aceita ou caminho fora do app: %r" % name)
        entries.append({
            "name": name, "dir": is_dir, "method": method, "flags": flags,
            "crc": crc, "csize": csize, "usize": usize, "offset": off,
        })
    need(p == cd_offset + cd_size, "zip: sobra lixo no diretorio central")
    return entries


def parse_manifest(text):
    """Primeiro [ENTRY], igual a parseManifest() de app-installer.cpp."""
    m = {}
    section = ""
    done = False
    pos = 0
    while pos <= len(text) and not done:
        end = text.find("\n", pos)
        if end < 0:
            end = len(text)
        line = trim(text[pos:end])
        pos = end + 1
        if not line or line[0] in "#;":
            continue
        if line[0] == "[" and line[-1] == "]":
            if section == "ENTRY":
                done = True
            section = trim(line[1:-1]).upper()
            continue
        eq = line.find("=")
        if section != "ENTRY" or eq < 0:
            continue
        key = trim(line[:eq]).upper()
        value = trim(line[eq + 1:])
        if key in ("NAME", "DESCRIPTION", "COMMAND", "ICON", "VERSION", "TERMINAL"):
            m[key] = value
    return m


def check_elf_arm_static(binary):
    need(binary[:4] == b"\x7fELF", "binario: nao e ELF")
    need(binary[4] == 1 and binary[5] == 1, "binario: esperado ELF32 little-endian")
    e_type, e_machine = struct.unpack_from("<HH", binary, 16)
    e_phoff, = struct.unpack_from("<I", binary, 28)
    e_phentsize, e_phnum = struct.unpack_from("<HH", binary, 42)
    e_flags, = struct.unpack_from("<I", binary, 36)
    need(e_machine == 40, "binario: maquina %d nao e ARM (40)" % e_machine)
    need(e_type in (2, 3), "binario: tipo ELF inesperado %d" % e_type)
    need(e_flags & 0x400, "binario: nao e hard-float (EF_ARM_ABI_FLOAT_HARD ausente)")
    load = False
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, = struct.unpack_from("<I", binary, off)
        need(p_type != 3, "binario: tem interpretador (PT_INTERP), nao e estatico")
        if p_type == 1:
            load = True
    need(load, "binario: sem segmento carregavel")


def png_size(data):
    need(len(data) >= 24 and data[:8] == b"\x89PNG\r\n\x1a\n" and data[12:16] == b"IHDR",
         "icone: nao e PNG")
    w, h = struct.unpack_from(">II", data, 16)
    return w, h


def validate(zip_path):
    data = open(zip_path, "rb").read()
    entries = parse_zip_strict(data)
    print("ok    zip estrito: %d entradas, %d bytes, sem zip64/senha/link" %
          (len(entries), len(data)))

    manifests = []
    for e in entries:
        if e["dir"] or junk(e["name"]):
            continue
        if e["name"] == "app.puppy":
            manifests.append(e)
            prefix = ""
        else:
            slash = e["name"].find("/")
            if slash >= 0 and e["name"][slash + 1:] == "app.puppy":
                manifests.append(e)
                prefix = e["name"][:slash + 1]
    need(len(manifests) == 1, "zip: precisa de exatamente um app.puppy (achou %d)" % len(manifests))
    manifest = manifests[0]
    slash = manifest["name"].find("/")
    prefix = manifest["name"][:slash + 1] if slash >= 0 else ""
    need(prefix == FOLDER + "/", "zip: app.puppy deveria estar em %s/app.puppy" % FOLDER)
    need(valid_folder_name(FOLDER), "zip: nome de pasta invalido")
    for e in entries:
        need(not junk(e["name"]), "zip: entrada de lixo %r" % e["name"])
        need(e["name"].startswith(prefix), "zip: entrada fora da pasta do app: %r" % e["name"])
        need(len(e["name"]) > len(prefix) or e["dir"], "zip: entrada vazia dentro do app")
        need(not e["dir"] or e["name"].endswith("/"), "zip: entrada de pasta invalida")
    names = [e["name"] for e in entries if not e["dir"]]
    need(len(names) == len(set(names)), "zip: nomes duplicados")
    print("ok    estrutura: %s/app.puppy unico, tudo dentro de %s/" % (FOLDER, FOLDER))

    zf = zipfile.ZipFile(io.BytesIO(data))
    need(zf.testzip() is None, "zip: CRC/conteudo de alguma entrada nao confere")
    for e in entries:
        info = zf.getinfo(e["name"])
        need(info.file_size == e["usize"] and info.compress_size == e["csize"] and
             info.CRC == e["crc"], "zip: metadados divergem de %r" % e["name"])
        need(zf.read(e["name"]) is not None, "zip: nao foi possivel ler %r" % e["name"])

    text = zf.read(prefix + "app.puppy").decode("utf-8")
    need(len(text.encode()) <= 64 * KB, "app.puppy grande demais")
    m = parse_manifest(text)
    need(m.get("NAME") == APP_NAME, "app.puppy: NAME inesperado: %r" % m.get("NAME"))
    need(m.get("COMMAND") == "./" + BIN_NAME,
         "app.puppy: COMMAND deveria ser ./%s, veio %r" % (BIN_NAME, m.get("COMMAND")))
    need(m.get("ICON") == ICON_NAME, "app.puppy: ICON deveria ser %s" % ICON_NAME)
    need(m.get("TERMINAL"), "app.puppy: TERMINAL=1 ausente (app de terminal)")
    need(m.get("VERSION") and all(x.isdigit() for x in m["VERSION"].split(".")) and
         len(m["VERSION"].split(".")) == 3, "app.puppy: VERSION invalida: %r" % m.get("VERSION"))
    need(m.get("DESCRIPTION") == APP_DESCRIPTION,
         "app.puppy: DESCRIPTION inesperada: %r" % m.get("DESCRIPTION"))
    print("ok    app.puppy: NAME=%s VERSION=%s COMMAND=%s TERMINAL=%s" %
          (m["NAME"], m["VERSION"], m["COMMAND"], m["TERMINAL"]))

    license_entry = prefix + LICENSE_NAME
    need(license_entry in zf.namelist(), "licenca: %s ausente no zip" % license_entry)
    license_bytes = zf.read(license_entry)
    expected_license = open(os.path.join(ROOT, LICENSE_NAME), "rb").read()
    need(license_bytes == expected_license,
         "licenca: %s difere do LICENSE do repositorio" % license_entry)
    need(b"GNU GENERAL PUBLIC LICENSE" in license_bytes[:200] and
         b"Version 2, June 1991" in license_bytes[:200],
         "licenca: texto da GPLv2 ausente no inicio do LICENSE")
    lic_mode = (zf.getinfo(license_entry).external_attr >> 16) & 0o777
    need(lic_mode == 0o644, "licenca: permissao %o no zip (esperado 644)" % lic_mode)
    print("ok    licenca: %s (GPL-2.0-only, igual ao LICENSE do repositorio)" % license_entry)

    buildroot_dir = os.path.join(ROOT, "packaging", "rootfs", "package", "glosfiles")
    buildroot_license = os.path.join(buildroot_dir, LICENSE_NAME)
    need(os.path.isfile(buildroot_license), "licenca: LICENSE ausente no pacote Buildroot")
    need(open(buildroot_license, "rb").read() == license_bytes,
         "licenca: LICENSE do pacote Buildroot difere da raiz")
    mk_text = open(os.path.join(buildroot_dir, "glosfiles.mk"), encoding="utf-8").read()
    need("GLOSFILES_LICENSE = GPL-2.0-only" in mk_text and
         "GLOSFILES_LICENSE_FILES = LICENSE" in mk_text,
         "licenca: metadata GPL-2.0-only ausente em glosfiles.mk")
    need("/usr/share/licenses/glosfiles/LICENSE" in mk_text,
         "licenca: glosfiles.mk nao instala o aviso de licenca")
    print("ok    licenca: Buildroot com LICENSE, metadata GPL-2.0-only e aviso instalado")

    icon_entry = prefix + ICON_NAME
    need(icon_entry in zf.namelist(), "icone: %s ausente no zip" % icon_entry)
    icon = zf.read(icon_entry)
    need(len(icon) <= MAX_ICON_BYTES, "icone: maior que 1 MiB")
    w, h = png_size(icon)
    need(1 <= w <= MAX_ICON_SIDE and 1 <= h <= MAX_ICON_SIDE,
         "icone: %dx%d excede o limite %dx%d" % (w, h, MAX_ICON_SIDE, MAX_ICON_SIDE))
    # making-apps.md: ate 192x128 e desenhado no tamanho original; 48x48 e o
    # mesmo tamanho dos icones do sistema (apps, instalador, guia etc.).
    need((w, h) == (48, 48),
         "icone: precisa ser 48x48 como os icones do sistema (obtido %dx%d)" % (w, h))
    print("ok    icone: PNG %dx%d, %d bytes" % (w, h, len(icon)))

    bin_entry = prefix + BIN_NAME
    need(bin_entry in zf.namelist(), "binario: %s ausente no zip" % bin_entry)
    binary = zf.read(bin_entry)
    check_elf_arm_static(binary)
    print("ok    binario: ELF32 ARM hard-float estatico, %d bytes" % len(binary))

    total = sum(e["usize"] for e in entries if not e["dir"])
    need(total + SPARE_BYTES <= (4 << 30), "zip: grande demais")
    print("ok    espaco: %d bytes descompactado; instalador exige + %d MiB livres na HOME" %
          (total, SPARE_BYTES // (1 << 20)))
    return zf, prefix


def check_classic_sibling(zip_path):
    """Confere o pacote classico ao lado (quando existe) e o atalho na linha Apps."""
    classic = os.path.join(os.path.dirname(os.path.abspath(zip_path)), "glosfiles-r36s.zip")
    if not os.path.isfile(classic):
        return
    expected = open(os.path.join(ROOT, LICENSE_NAME), "rb").read()
    with zipfile.ZipFile(classic) as z:
        names = set(z.namelist())
        for rel in ("glosfiles-r36s/LICENSE", "glosfiles-r36s/fonte/LICENSE"):
            need(rel in names, "pacote classico: %s ausente" % rel)
            need(z.read(rel) == expected,
                 "pacote classico: %s difere do LICENSE do repositorio" % rel)
            mode = (z.getinfo(rel).external_attr >> 16) & 0o777
            need(mode == 0o644, "pacote classico: %s com permissao %o (esperado 644)" % (rel, mode))
        entry_rel = "glosfiles-r36s/apps.puppy.entry"
        need(entry_rel in names, "pacote classico: %s ausente" % entry_rel)
        entry_text = z.read(entry_rel).decode("utf-8")
        need("\nCATEGORY=Apps\n" in "\n" + entry_text,
             "pacote classico: apps.puppy.entry precisa usar CATEGORY=Apps (linha Apps da main)")
        need("goodluckos-applications-row.patch" not in "\n".join(names),
             "pacote classico: patch obsoleto do launcher ainda esta em fonte/")
        for rel in ("glosfiles-r36s/fonte/packaging/instalar-no-console.sh",
                    "glosfiles-r36s/fonte/packaging/apps.puppy.entry",
                    "glosfiles-r36s/fonte/packaging/rootfs/package/glosfiles/glosfiles.mk",
                    "glosfiles-r36s/fonte/packaging/rootfs/package/glosfiles/Config.in"):
            need(rel in names, "pacote classico: %s ausente em fonte/" % rel)
        br_license = "glosfiles-r36s/fonte/packaging/rootfs/package/glosfiles/LICENSE"
        need(br_license in names and z.read(br_license) == expected,
             "pacote classico: LICENSE do Buildroot ausente ou diferente em fonte/")
        br_mk = z.read("glosfiles-r36s/fonte/packaging/rootfs/package/glosfiles/glosfiles.mk")
        need(b"GLOSFILES_LICENSE = GPL-2.0-only" in br_mk,
             "pacote classico: metadata de licenca ausente no Buildroot em fonte/")
    print("ok    pacote classico: LICENSE na raiz, em fonte/ e no Buildroot; fonte/ completa")


def check_update_sibling(zip_path):
    """Confere update.zip ao lado: mesmo pacote aceito como atualizacao pelo App Installer."""
    upd = os.path.join(os.path.dirname(os.path.abspath(zip_path)), "update.zip")
    if not os.path.isfile(upd):
        return
    need(open(upd, "rb").read() == open(zip_path, "rb").read(),
         "update.zip difere do pacote valido do App Installer")
    # Extrair update.zip por cima de uma instalacao existente nao pode tocar em data/.
    tmp = tempfile.mkdtemp(prefix="glosfiles-update-")
    try:
        app_dir = os.path.join(tmp, FOLDER)
        os.makedirs(os.path.join(app_dir, "data"))
        lang_file = os.path.join(app_dir, "data", "language")
        with open(lang_file, "w") as f:
            f.write("en\n")
        with zipfile.ZipFile(upd) as z:
            for name in z.namelist():
                need(not name.startswith(FOLDER + "/data/"),
                     "update.zip nao pode carregar data/")
            z.extractall(tmp)
        need(open(lang_file).read() == "en\n", "update.zip apagou data/language existente")
        need(os.path.isfile(os.path.join(app_dir, BIN_NAME)), "update.zip nao trouxe o binario")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("ok    update.zip: mesmo layout do App Installer (atualiza preservando data/)")


def run_pty_tests(zf, prefix, qemu):
    from pty_test import Session

    tmp = tempfile.mkdtemp(prefix="glosfiles-appzip-")
    s = None
    try:
        home = os.path.join(tmp, "home")
        other = os.path.join(tmp, "other")
        apps = os.path.join(home, "apps")
        app_dir = os.path.join(apps, FOLDER)
        os.makedirs(os.path.join(home, "roms", "nes"))
        os.makedirs(other)
        # Instala como o App Installer: extrai o conteudo da pasta do zip em HOME/apps/<pasta>.
        for e in zf.infolist():
            if e.is_dir() or not e.filename.startswith(prefix):
                continue
            rel = e.filename[len(prefix):]
            out = os.path.join(app_dir, rel)
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(out, "wb") as f:
                f.write(zf.read(e.filename))
        os.chmod(os.path.join(app_dir, BIN_NAME), 0o755)
        with open(os.path.join(home, "alfa.txt"), "w") as f:
            f.write("conteudo-alfa")
        with open(os.path.join(other, "keep.txt"), "w") as f:
            f.write("k")

        env = dict(os.environ)
        env["HOME"] = home
        env["TERM"] = "linux"
        env["GLOSFILES_LANG"] = "pt"
        env.pop("GLOSFILES_LANG_FILE", None)

        # 1) Launcher: cd <pasta do app> && ./glosfiles (aqui com flags de desenvolvimento).
        s = Session([qemu, "./" + BIN_NAME, "--path", home, "--other", other,
                     "--allow-write", home + ":" + other], env, cwd=app_dir)
        s.wait_for("Explorador R36S", label="inicio pela pasta do app")
        s.wait_for("alfa.txt", label="listagem da HOME")
        s.send(b"\x1b[B")  # apps -> roms
        s.send(b"\x1b[B")  # roms -> alfa.txt
        s.wait_for("Selecionado: alfa.txt", label="selecao de alfa")
        s.send(b"x")       # X copia para o outro painel
        s.wait_for("Copiado: alfa.txt", label="copia com X")
        need(open(os.path.join(other, "alfa.txt")).read() == "conteudo-alfa", "copia nao chegou ao outro painel")
        s.send(b"\r")
        s.wait_for("Leitor: alfa.txt", label="leitor ARM abriu alfa")
        s.wait_for("conteudo-alfa", label="conteudo no leitor ARM")
        s.send(b"\x1b", pause=0.25)
        s.wait_for("Selecionado: alfa.txt", label="voltou do leitor ARM")
        s.send(b"m")
        s.wait_for("Menu", label="menu Start")
        s.send(b"\x1b[A")  # primeira opcao -> ultima (Sair)
        s.send(b"\r")
        rc = s.finish()
        need(rc == 0, "saida pelo menu deveria terminar com codigo 0, veio %r" % rc)
        need("\x1b[?1049l" in s.text, "terminal nao foi restaurado")
        print("ok    execucao: ./glosfiles na pasta do app abriu, copiou com X e saiu com codigo 0")
        s = None

        # 2) Comando exato do app.puppy, sem argumentos (so os overrides de desenvolvimento).
        env2 = dict(env)
        env2["GLOSFILES_LEFT"] = home
        env2["GLOSFILES_RIGHT"] = os.path.join(home, "roms")
        s = Session([qemu, "./" + BIN_NAME], env2, cwd=app_dir)
        s.wait_for("Explorador R36S", label="comando exato do app.puppy")
        s.wait_for("alfa.txt", label="painel A na HOME")
        s.wait_for("Selecionado:", label="barra de detalhes")
        s.send(b"m")
        s.wait_for("Menu", label="menu Start sem flags")
        s.send(b"\x1b[A")
        s.send(b"\r")
        rc = s.finish()
        need(rc == 0, "comando do app.puppy deveria sair com codigo 0, veio %r" % rc)
        need("\x1b[?1049l" in s.text, "terminal nao foi restaurado no comando do app.puppy")
        print("ok    execucao: comando exato do app.puppy (./glosfiles, sem argumentos) abriu e saiu com 0")
        s = None

        # 3) Idioma: sem GLOSFILES_LANG/override, troca para ingles e grava no data/language real.
        env3 = dict(env)
        env3.pop("GLOSFILES_LANG", None)
        env3.pop("GLOSFILES_LANG_FILE", None)
        env3["LANG"] = "C"
        env3["LC_ALL"] = "C"
        env3["GLOSFILES_LEFT"] = home
        env3["GLOSFILES_RIGHT"] = os.path.join(home, "roms")
        s = Session([qemu, "./" + BIN_NAME], env3, cwd=app_dir)
        s.wait_for("Explorador R36S", label="inicio em portugues pela pasta do app")
        s.wait_for("Selecionado:", label="detalhes antes de trocar idioma")
        s.send(b"m")
        s.wait_for("Menu", label="menu antes de trocar idioma")
        for _ in range(8):
            s.send(b"\x1b[B", pause=0.08)
        s.send(b"\r")
        s.wait_for("R36S File Explorer", label="ingles em ARM pelo menu")
        s.wait_for("Language changed to English.", label="mensagem de idioma em ARM")
        lang_path = os.path.join(app_dir, "data", "language")
        need(os.path.isfile(lang_path), "ARM nao gravou data/language ao lado do app.puppy")
        need(open(lang_path).read().strip() == "en", "data/language ARM nao contem en")
        s.send(b"m")
        s.wait_for("Language / Idioma: English", label="menu em ingles em ARM")
        s.send(b"\x1b[A")
        s.send(b"\r")
        rc = s.finish()
        need(rc == 0, "saida ARM depois de trocar idioma deveria ser 0, veio %r" % rc)
        need("\x1b[?1049l" in s.text, "terminal ARM nao foi restaurado")
        s = None

        # 4) Reabrir o comando exato: data/language real mantem o ingles em ARM.
        s = Session([qemu, "./" + BIN_NAME], env3, cwd=app_dir)
        s.wait_for("R36S File Explorer", label="ingles persistido em ARM")
        s.wait_for("Selected:", label="detalhes em ingles em ARM")
        s.send(b"m")
        s.wait_for("Language / Idioma: English", label="menu em ingles apos reabrir em ARM")
        s.send(b"\x1b[A")
        s.send(b"\r")
        rc = s.finish()
        need(rc == 0, "saida ARM ao reabrir deveria ser 0, veio %r" % rc)
        need("\x1b[?1049l" in s.text, "terminal ARM nao foi restaurado ao reabrir")
        print("ok    idioma: ARM trocou para ingles, gravou data/language e manteve ao reabrir")
        s = None
    finally:
        if s is not None and s.proc.poll() is None:
            s.proc.terminate()
            try:
                s.proc.wait(timeout=2)
            except Exception:
                s.proc.kill()
        shutil.rmtree(tmp, ignore_errors=True)


def main():
    args = sys.argv[1:]
    qemu = None
    skip_run = False
    while args and args[0].startswith("--"):
        if args[0] == "--qemu" and len(args) >= 2:
            qemu = args[1]
            args = args[2:]
        elif args[0] == "--skip-run":
            skip_run = True
            args = args[1:]
        else:
            print(__doc__, file=sys.stderr)
            return 2
    if len(args) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    zip_path = os.path.abspath(args[0])
    try:
        need(os.path.isfile(zip_path), "arquivo nao encontrado: %s" % zip_path)
        zf, prefix = validate(zip_path)
        check_classic_sibling(zip_path)
        check_update_sibling(zip_path)
        if skip_run:
            print("SKIP execucao (--skip-run)")
        elif not qemu:
            print("SKIP execucao: o binario e ARM; informe --qemu CAMINHO para rodar")
        else:
            run_pty_tests(zf, prefix, qemu)
    except Bad as exc:
        print("FALHA app-zip: %s" % exc, file=sys.stderr)
        return 1
    except Exception as exc:  # noqa: BLE001
        print("FALHA app-zip: %s: %s" % (type(exc).__name__, exc), file=sys.stderr)
        return 1
    print("PASS app-zip: %s" % zip_path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
