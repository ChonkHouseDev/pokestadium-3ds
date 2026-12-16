#!/usr/bin/env python3
# hoja.py <dir de capturas> <prefijo de salida> [desde] [hasta] [multiplo]: hojas de 8x7 solo con la pantalla de arriba
import sys, os
from PIL import Image, ImageDraw
d, pre = sys.argv[1], sys.argv[2]
lo = int(sys.argv[3]) if len(sys.argv) > 3 else 0
hi = int(sys.argv[4]) if len(sys.argv) > 4 else 10**9
paso = int(sys.argv[5]) if len(sys.argv) > 5 else 1
fs = [f for f in sorted(os.listdir(d)) if f.endswith('.ppm') and lo <= int(f[5:10]) <= hi and int(f[5:10]) % paso == 0]
per, cols = 56, 8
for p in range(0, len(fs), per):
    chunk = fs[p:p + per]; rows = (len(chunk) + cols - 1) // cols
    o = Image.new('RGB', (cols * 200, rows * 132), (30, 30, 30)); dr = ImageDraw.Draw(o)
    for i, f in enumerate(chunk):
        try: im = Image.open(os.path.join(d, f)).crop((0, 0, 400, 240)).resize((200, 120))
        except Exception: continue
        x, y = (i % cols) * 200, (i // cols) * 132
        o.paste(im, (x, y + 12)); dr.text((x + 2, y), f[5:10], fill=(255, 255, 0))
    o.save('%s_%d.png' % (pre, p // per + 1)); print('%s_%d.png' % (pre, p // per + 1), o.size)
