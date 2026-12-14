#!/usr/bin/env python3
# Sonatron by DarthPoti - portada de la release y logo del README
# (norma gama Tron: SONA claro, TRON azul #3e8fd6). Usa el icono de tools/instalador/icono.png.
# Uso: python3 tools/marca/portada.py <carpeta salida>
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
import sys, os
from PIL import Image, ImageDraw, ImageFont
OUT = sys.argv[1]; os.makedirs(OUT, exist_ok=True)
HERE = os.path.dirname(os.path.abspath(__file__))
OSW = os.path.join(HERE, 'fonts/TK3_WkUHHAIjg75cFRf3bXL8LICs1xZogUE.ttf')
MONO = os.path.join(HERE, 'fonts/J7aHnp1uDWRBEqV98dVQztYldFc7pA.ttf')
BG, RED, BLUE, LIGHT, GREY = (17, 22, 29), (207, 70, 85), (62, 143, 214), (230, 235, 240), (125, 136, 150)
ic = Image.open(os.path.join(HERE, '../instalador/icono.png')).convert('RGBA')

def name(d, xy, h, first=LIGHT, sp=0.04):
    f = ImageFont.truetype(OSW, h); x, y = xy
    for text, col in (('SONA', first), ('TRON', BLUE)):
        for ch in text:
            d.text((x, y), ch, font=f, fill=col); x += d.textlength(ch, font=f) + h * sp
    return x

ic.resize((512, 512), Image.LANCZOS).save(f'{OUT}/sonatron-logo-512.png')
W, H = 1280, 640
im = Image.new('RGB', (W, H), BG); d = ImageDraw.Draw(im)
for x in range(0, W, 40): d.line((x, 0, x, H), fill=(22, 28, 36))
for y in range(0, H, 40): d.line((0, y, W, y), fill=(22, 28, 36))
i3 = ic.resize((300, 300), Image.LANCZOS); im.paste(i3, (110, 150), i3)
name(d, (460, 190), 96)
fm = ImageFont.truetype(MONO, 28)
d.text((466, 345), 'LA MÚSICA QUE SUENA, EN TU DIRECTO', font=fm, fill=GREY)
d.text((466, 385), 'CUALQUIER APP · 7 DISEÑOS · VISUALIZADOR', font=fm, fill=GREY)
d.text((466, 435), 'by DarthPoti', font=ImageFont.truetype(MONO, 38), fill=LIGHT)
d.rectangle((0, H - 10, W // 2, H), fill=RED); d.rectangle((W // 2, H - 10, W, H), fill=BLUE)
im.save(f'{OUT}/sonatron-social-1280x640.png')
