#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
"""Executa o leitor de zip real do App Installer do goodluckOS contra um pacote.

O codigo C++ e extraido do arquivo app-installer.cpp da main do goodluckOS no
commit fixado abaixo (merge do PR #103 em 2026-12-27; o arquivo e o mesmo head
revisado em 22/12/2026) e conferido por SHA-256 antes de compilar. Assim, se o
arquivo mudar, este teste continua testando a ancora conhecida ate alguem
atualizar ANCORA_COMMIT, ANCORA_SHA256 e as regras replicadas em
tests/app_zip_test.py.

Uso:
  python3 tests/app_installer_real_test.py [--source CAMINHO] dist/glosfiles.zip

--source permite usar uma copia local do app-installer.cpp (ela precisa ter o
mesmo SHA-256 do commit fixado). Sem --source, baixa o arquivo do GitHub.
"""
import hashlib
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent

ANCORA_COMMIT = "078c829924f59c08a37246c48005c432fcc035b1"
ANCORA_URL = (
    "https://raw.githubusercontent.com/CodeZombie/goodluckOS/"
    + ANCORA_COMMIT
    + "/rootfs/package/app-installer/app-installer.cpp"
)
ANCORA_SHA256 = "b609a769820bfb6b209fa1940bf7c79e8af4babf1110c903df3de7302c7c3b46"


class Bad(Exception):
    pass


def need(cond, msg):
    if not cond:
        raise Bad(msg)


def fetch_source(dest, local_source=None):
    if local_source:
        data = pathlib.Path(local_source).read_bytes()
    else:
        try:
            with urllib.request.urlopen(ANCORA_URL, timeout=30) as resp:
                data = resp.read()
        except Exception as exc:  # noqa: BLE001
            raise Bad("nao foi possivel baixar %s: %s (use --source CAMINHO)"
                      % (ANCORA_URL, exc))
    got = hashlib.sha256(data).hexdigest()
    need(got == ANCORA_SHA256,
         "SHA-256 do app-installer.cpp nao confere com a ancora %s: obtido %s"
         % (ANCORA_SHA256, got))
    dest.write_bytes(data)
    return data.decode("utf-8")


def between(text, start, end):
    i = text.find(start)
    need(i >= 0, "trecho inicial nao encontrado em app-installer.cpp: %r" % start)
    j = text.find(end, i + len(start))
    need(j > i, "trecho final nao encontrado em app-installer.cpp: %r" % end)
    return text[i:j]


def build_harness(source):
    """Monta um harness com os trechos reais de leitura/inspecao do instalador."""
    constants = []
    for pat in (
        r"^static const char\* kManifest\s*=.*$",
        r"^constexpr size_t kMaxManifestBytes\s*=.*$",
        r"^constexpr size_t kMaxIconBytes\s*=.*$",
        r"^constexpr int kMaxIconSide\s*=.*$",
    ):
        m = re.search(pat, source, re.MULTILINE)
        need(m is not None, "constante nao encontrada em app-installer.cpp: %r" % pat)
        constants.append(m.group(0))

    helpers = between(
        source,
        "static std::string homeDir() {",
        "// ---------------------------------------------------------------------------------------------\n// app.puppy",
    )
    manifest = between(
        source,
        "struct Manifest {",
        "// ---------------------------------------------------------------------------------------------\n// Zip reading",
    )
    zip_code = between(
        source,
        "struct ZipEntry {",
        "// A path inside the app",
    )
    checks = between(
        source,
        "// A path inside the app",
        "// ---------------------------------------------------------------------------------------------\n// What the two tabs list",
    )
    inspect = between(
        source,
        "struct Item {",
        "static std::vector<Item> scanZips()",
    )

    return """\
// Gerado por tests/app_installer_real_test.py a partir de app-installer.cpp
// do goodluckOS (App Installer, PR #103 mergeado na main) no commit ANCORA_COMMIT. Nao edite a mao.
#include <zlib.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
struct SDL_Texture;

%s

%s

%s

%s

%s

%s

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "uso: harness ZIP\\n");
        return 2;
    }
    const fs::path zipPath = argv[1];
    Item it = inspectZip(zipPath);
    if (!it.error.empty()) {
        printf("ERROR: %%s\\n", it.error.c_str());
        return 1;
    }
    // O install() le de novo cada arquivo e confere tamanho e CRC; repetimos isso aqui.
    Zip z;
    if (!z.open(zipPath)) {
        printf("ERROR: %%s\\n", z.error.c_str());
        return 1;
    }
    size_t files = 0;
    for (const auto& e : z.entries) {
        if (junk(e.name) || e.dir) continue;
        std::string data;
        if (!z.readString(e, data, 64u << 20)) {
            printf("ERROR: %%s\\n", z.error.c_str());
            return 1;
        }
        ++files;
    }
    int iw = 0, ih = 0;
    pngSize(it.iconData, iw, ih);
    printf("OK\\n");
    printf("folder=%%s\\n", it.folder.c_str());
    printf("name=%%s\\n", it.m.name.c_str());
    printf("command=%%s\\n", it.m.command.c_str());
    printf("icon=%%s\\n", it.m.icon.c_str());
    printf("version=%%s\\n", it.m.version.c_str());
    printf("icon_size=%%dx%%d\\n", iw, ih);
    printf("files=%%zu\\n", files);
    printf("icon_bytes=%%zu\\n", it.iconData.size());
    return 0;
}
""" % (
        "\n".join(constants), helpers, manifest, zip_code, checks, inspect
    )


def parse_manifest_file(path):
    values = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line.startswith("["):
            continue
        if "=" not in line or line.startswith("#") or line.startswith(";"):
            continue
        k, v = line.split("=", 1)
        values[k.strip()] = v.strip()
    return values


def compile_harness(harness_cpp, exe):
    cmd = ["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
           str(harness_cpp), "-lz", "-o", str(exe)]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    need(res.returncode == 0,
         "falha ao compilar o harness com o leitor real:\n%s" % (res.stderr or res.stdout))


def run_harness(exe, zip_path):
    res = subprocess.run([str(exe), str(zip_path)],
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    return res.returncode, (res.stdout + res.stderr).strip()


def corrupt_copy(zip_path, dest):
    """Copia o zip alterando um byte dos dados de um arquivo (deve falhar no CRC)."""
    data = bytearray(pathlib.Path(zip_path).read_bytes())
    with zipfile.ZipFile(zip_path) as zf:
        info = None
        for candidate in zf.infolist():
            if not candidate.is_dir() and candidate.compress_size > 16:
                info = candidate
                break
        need(info is not None, "zip sem arquivo de dados para teste negativo")
    off = info.header_offset
    name_len = int.from_bytes(data[off + 26:off + 28], "little")
    extra_len = int.from_bytes(data[off + 28:off + 30], "little")
    pos = off + 30 + name_len + extra_len + 4
    need(pos < len(data), "offset invalido para o teste negativo")
    data[pos] ^= 0xFF
    dest.write_bytes(bytes(data))


def main():
    args = sys.argv[1:]
    source_path = None
    while args and args[0].startswith("--"):
        if args[0] == "--source" and len(args) >= 2:
            source_path = args[1]
            args = args[2:]
        else:
            print(__doc__, file=sys.stderr)
            return 2
    if len(args) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    zip_path = pathlib.Path(args[0]).resolve()
    tmp = pathlib.Path(tempfile.mkdtemp(prefix="glosfiles-app-real-"))
    try:
        need(zip_path.is_file(), "arquivo nao encontrado: %s" % zip_path)
        source = fetch_source(tmp / "app-installer.cpp", source_path)
        harness = build_harness(source)
        harness_cpp = tmp / "harness.cpp"
        harness_cpp.write_text(harness, encoding="utf-8")
        exe = tmp / "harness"
        compile_harness(harness_cpp, exe)

        rc, out = run_harness(exe, zip_path)
        lines = out.splitlines()
        need(rc == 0 and lines and lines[0] == "OK",
             "leitor real recusou %s: %s" % (zip_path, out))
        fields = {}
        for line in lines[1:]:
            if "=" in line:
                k, v = line.split("=", 1)
                fields[k] = v
        expected = parse_manifest_file(ROOT / "packaging" / "app.puppy")
        need(fields.get("folder") == "glosfiles",
             "pasta inesperada no zip: %r" % fields.get("folder"))
        for key, manifest_key in (("name", "NAME"), ("command", "COMMAND"),
                                  ("icon", "ICON"), ("version", "VERSION")):
            need(fields.get(key) == expected.get(manifest_key),
                 "%s no zip (%r) difere de packaging/app.puppy (%r)"
                 % (key, fields.get(key), expected.get(manifest_key)))
        need(fields.get("files") == "4",
             "zip deveria ter 4 arquivos (app.puppy, icon.png, binario, LICENSE), veio %r"
             % fields.get("files"))
        icon_match = re.fullmatch(r"(\d+)x(\d+)", fields.get("icon_size", ""))
        need(icon_match is not None and int(icon_match.group(1)) > 0 and
             int(icon_match.group(2)) > 0 and
             fields.get("icon_bytes") not in (None, "0"),
             "icone invalido no zip: %s" % out)
        print("ok    leitor real aceitou o zip: pasta=%s nome=%s versao=%s icone=%s arquivos=%s"
              % (fields.get("folder"), fields.get("name"), fields.get("version"),
                 fields.get("icon_size"), fields.get("files")))

        bad_zip = tmp / "corrompido.zip"
        corrupt_copy(zip_path, bad_zip)
        rc_bad, out_bad = run_harness(exe, bad_zip)
        need(rc_bad != 0 and out_bad.startswith("ERROR:"),
             "leitor real aceitou zip com CRC corrompido: %s" % out_bad)
        print("ok    leitor real recusou zip corrompido: %s" % out_bad)
    except Bad as exc:
        print("FALHA app-installer-real: %s" % exc, file=sys.stderr)
        return 1
    except Exception as exc:  # noqa: BLE001
        print("FALHA app-installer-real: %s: %s" % (type(exc).__name__, exc),
              file=sys.stderr)
        return 1
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("PASS app-installer-real: %s (ancora %s, SHA-256 %s)"
          % (zip_path, ANCORA_COMMIT[:12], ANCORA_SHA256[:12]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
