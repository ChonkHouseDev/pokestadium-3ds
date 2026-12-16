#!/usr/bin/env python3
# gf.py <sdlog> <cuadro del emulador>...: cuadro del juego aproximado (de las lineas [t], 60 cuadros cada una)
import sys, re
ms = [int(m.group(1)) for m in re.finditer(rb'\[t\] 60f en (\d+)ms', open(sys.argv[1], 'rb').read())]
OFF = float(sys.argv[sys.argv.index('-o') + 1]) if '-o' in sys.argv else 0.0
def game(emu):
    t = (emu - OFF) * 1000.0 / 60.0; acc = 0.0
    for i, m in enumerate(ms):
        if acc + m >= t: return i * 60 + (t - acc) / m * 60
        acc += m
    return len(ms) * 60
for a in sys.argv[2:]:
    if a == '-o': break
    print(a, round(game(float(a))))
