#!/usr/bin/env python3
"""s2c_datos.py: en los datos de un .s (spimdisasm), cambia `.word SIMBOLO` por la palabra original del N64 cuando el
simbolo es una etiqueta del codigo traducido por s2c.py (tablas de saltos del emulador): ese codigo usa las direcciones
del N64 como etiquetas, asi que la tabla debe guardar esas mismas direcciones.
Uso: s2c_datos.py <entrada.s> <salida.s> <codigo.s>...
"""
import sys, re

src, dst = sys.argv[1], sys.argv[2]
code = set()
for fn in sys.argv[3:]:
    for l in open(fn):
        m = re.match(r'^\s*(?:glabel|jlabel|alabel)\s+(\S+)', l) or re.match(r'^\s*(\.L[0-9A-Fa-f]+):', l)
        if m: code.add(m.group(1))
out = []
n = 0
for l in open(src):
    m = re.match(r'^(\s*/\* [0-9A-F]+ [0-9A-F]+ ([0-9A-F]+) \*/\s+)\.word\s+(\S+)\s*$', l)
    if m and (m.group(3) in code or m.group(3).startswith('.L')):
        l = '%s.4byte 0x%s\n' % (m.group(1), m.group(2)); n += 1
    out.append(l)
open(dst, 'w').write(''.join(out))
sys.stderr.write('s2c_datos: %s: %d direcciones de codigo\n' % (src, n))
