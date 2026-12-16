#!/usr/bin/env python3
"""gx2_shader_gen.cpp para Pokemon Stadium.

En el segundo ciclo del combinador del RDP, TEXEL0 y TEXEL1 se intercambian (el interprete ya marca las texturas
usadas asi, y el generador GLSL de libultraship los intercambia). El generador de GX2 no lo hacia: los textos con
degradado (Castillo de lideres: ciclo 1 = degradado en TEXEL1, ciclo 2 = letra) salian como barras grises.

Uso: patch_gx2gen_wiiu.py gx2_shader_gen.cpp salida.cpp
"""
import sys

src, out = sys.argv[1], sys.argv[2]
s = open(src).read()

old = """    for (int c = 0; c < (cc_features->opt_2cyc ? 2 : 1); c++) {
        append_formula(&reg_table, &writer, cc_features->c[c], cc_features->do_single[c][0], cc_features->do_multiply[c][0], cc_features->do_mix[c][0], false);
        if (cc_features->opt_alpha) {
            append_formula(&reg_table, &writer, cc_features->c[c], cc_features->do_single[c][1], cc_features->do_multiply[c][1], cc_features->do_mix[c][1], true);
        }
    }"""
new = """    for (int c = 0; c < (cc_features->opt_2cyc ? 2 : 1); c++) {
        int cyc[2][4];
        for (int k = 0; k < 2; k++) {
            for (int j = 0; j < 4; j++) {
                int v = cc_features->c[c][k][j];
                if (c == 1) { // segundo ciclo: TEXEL0 <-> TEXEL1
                    if (v == SHADER_TEXEL0) v = SHADER_TEXEL1;
                    else if (v == SHADER_TEXEL1) v = SHADER_TEXEL0;
                    else if (v == SHADER_TEXEL0A) v = SHADER_TEXEL1A;
                    else if (v == SHADER_TEXEL1A) v = SHADER_TEXEL0A;
                }
                cyc[k][j] = v;
            }
        }
        append_formula(&reg_table, &writer, cyc, cc_features->do_single[c][0], cc_features->do_multiply[c][0], cc_features->do_mix[c][0], false);
        if (cc_features->opt_alpha) {
            append_formula(&reg_table, &writer, cyc, cc_features->do_single[c][1], cc_features->do_multiply[c][1], cc_features->do_mix[c][1], true);
        }
    }"""
if s.count(old) != 1:
    sys.exit("patch_gx2gen_wiiu: no encontre el ciclo de formulas")
s = s.replace(old, new)
open(out, 'w').write(s)
