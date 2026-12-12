#!/usr/bin/env python3
# Sonatron by DarthPoti - icono provisional (disco de vinilo con ondas azul y roja)
# Uso: python3 icono.py salida.png salida.ico
# Copyright (C) 2026 DarthPoti · SPDX-License-Identifier: GPL-3.0-or-later
import sys, math
from PIL import Image, ImageDraw
S = 1024
im = Image.new('RGBA', (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
d.rounded_rectangle([40, 40, S - 40, S - 40], radius=200, fill='#11161d')
cx, cy, r = S // 2, S // 2 + 10, 330
d.ellipse([cx - r, cy - r, cx + r, cy + r], fill='#05070a')
for k in range(8):
    rr = r - 30 - k * 26
    d.ellipse([cx - rr, cy - rr, cx + rr, cy + rr], outline='#1d2733', width=4)
lr = 120
d.pieslice([cx - lr, cy - lr, cx + lr, cy + lr], 90, 270, fill='#cf4655')
d.pieslice([cx - lr, cy - lr, cx + lr, cy + lr], 270, 90, fill='#3e8fd6')
d.ellipse([cx - 18, cy - 18, cx + 18, cy + 18], fill='#11161d')
# barras del visualizador arriba
for i in range(9):
    h = 60 + 90 * abs(math.sin(i * 0.9 + 0.5))
    x = 250 + i * 60
    col = '#3e8fd6' if i < 5 else '#cf4655'
    d.rounded_rectangle([x, 150 - h / 2 + 40, x + 36, 150 + h / 2 + 40], radius=10, fill=col)
im.save(sys.argv[1])
im.save(sys.argv[2], sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
