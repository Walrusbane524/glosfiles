#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
"""Confere se a versao do glosfiles esta igual em todos os lugares documentados.

Locais verificados (veja AGENTS.md, README.md secao "Publishing a release" e
README.pt-BR.md secao "Publicar uma versao"; o historico fica em CHANGELOG.md e
CHANGELOG.pt-BR.md, fora desta checagem):
  - src/main.cpp
  - packaging/app.puppy
  - packaging/rootfs/package/glosfiles/glosfiles.mk
  - packaging/LEIA-ME.txt
  - packaging/README.en.txt
  - README.md (versao atual e o exemplo de app.puppy)
  - README.pt-BR.md (versao atual e o exemplo de app.puppy)
  - REVISAO.md (titulo)
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

CHECKS = [
    ("src/main.cpp", r'"glosfiles (\d+\.\d+\.\d+)\\n"'),
    ("packaging/app.puppy", r"^VERSION=(\d+\.\d+\.\d+)[ \t]*$"),
    ("packaging/rootfs/package/glosfiles/glosfiles.mk",
     r"^GLOSFILES_VERSION\s*=\s*(\d+\.\d+\.\d+)[ \t]*$"),
    ("packaging/LEIA-ME.txt", r"versao (\d+\.\d+\.\d+)"),
    ("packaging/README.en.txt", r"version (\d+\.\d+\.\d+)"),
    ("README.md", r"Current version: \*\*(\d+\.\d+\.\d+)\*\*"),
    ("README.md", r"^VERSION=(\d+\.\d+\.\d+)[ \t]*$"),
    ("README.pt-BR.md", r"Vers\u00e3o atual: \*\*(\d+\.\d+\.\d+)\*\*"),
    ("README.pt-BR.md", r"^VERSION=(\d+\.\d+\.\d+)[ \t]*$"),
    ("REVISAO.md", r"^# Revis\u00e3o do glosfiles (\d+\.\d+\.\d+)[ \t]*$"),
]


def main():
    version_found = {}
    errors = []
    for rel, pattern in CHECKS:
        path = ROOT / rel
        try:
            text = path.read_text(encoding="utf-8")
        except OSError as exc:
            errors.append("%s: nao foi possivel ler (%s)" % (rel, exc))
            continue
        matches = re.findall(pattern, text, re.MULTILINE)
        if len(matches) != 1:
            errors.append("%s: padrao %r encontrado %d vez(es), esperado 1"
                          % (rel, pattern, len(matches)))
            continue
        version_found[(rel, pattern)] = matches[0]

    if not errors and len(set(version_found.values())) != 1:
        errors.append("versoes divergentes: " + ", ".join(
            "%s=%s" % (rel, ver) for (rel, _), ver in sorted(version_found.items())
        ))

    if errors:
        for msg in errors:
            print("FALHA versao: %s" % msg, file=sys.stderr)
        return 1
    version = next(iter(version_found.values()))
    files = {rel for rel, _ in version_found}
    print("PASS versao: %s (igual em %d arquivos, %d pontos)"
          % (version, len(files), len(version_found)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
