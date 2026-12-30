#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
"""Gera packaging/icon.png: icone de pasta 48x48 no estilo do goodluckOS.

O launcher desenha icones de ate 192x128 no tamanho original; 48x48 e o mesmo
tamanho dos icones do sistema (apps, instalador, guia etc.). A arte e cinza
clara (#D2D2D2, a mesma cor dos icones do sistema) sobre fundo transparente,
com traco de 4 px e margem interna semelhante a dos outros icones.
"""
import math
import pathlib
import struct
import zlib

W, H = 48, 48
COLOR = (210, 210, 210)
STROKE = 4.0

# Silhueta de pasta com aba, em sentido horario, centralizada no canvas 48x48.
POINTS = [
    (6.0, 10.0),
    (17.0, 10.0),
    (23.0, 16.0),
    (41.0, 16.0),
    (41.0, 38.0),
    (6.0, 38.0),
]


def dist_to_segment(px, py, ax, ay, bx, by):
    vx, vy = bx - ax, by - ay
    wx, wy = px - ax, py - ay
    c1 = wx * vx + wy * vy
    c2 = vx * vx + vy * vy
    if c2 <= 0.0:
        return math.hypot(wx, wy)
    t = max(0.0, min(1.0, c1 / c2))
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))


def build():
    half = STROKE / 2.0
    segs = []
    for i, (ax, ay) in enumerate(POINTS):
        bx, by = POINTS[(i + 1) % len(POINTS)]
        segs.append((ax, ay, bx, by))
    rows = []
    for y in range(H):
        row = bytearray([0])  # filtro None
        for x in range(W):
            d = min(dist_to_segment(x + 0.5, y + 0.5, *seg) for seg in segs)
            a = max(0.0, min(1.0, half + 0.5 - d))
            row += bytes((COLOR[0], COLOR[1], COLOR[2], round(a * 255)))
        rows.append(bytes(row))
    raw = b"".join(rows)

    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data +
                struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    ihdr = struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    out = pathlib.Path(__file__).resolve().parent.parent / "packaging" / "icon.png"
    out.write_bytes(build())
    print("icone: %s (%dx%d, %d bytes)" % (out, W, H, out.stat().st_size))


if __name__ == "__main__":
    main()
