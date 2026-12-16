#!/usr/bin/env python3
"""Ventana GX2 de libultraship (utsnik, rama wiiu-release) sin ImGui, SDL ni la GUI de Ship.
Stadium no usa menus de ImGui; el control lo lee el host directo de VPAD/KPAD.
Uso: patch_gfx_wiiu.py <gfx_wiiu.cpp original> <salida>"""
import re, sys

src, out = sys.argv[1], sys.argv[2]
s = open(src).read()

def rep(a, b, count=1):
    global s
    if s.count(a) < 1:
        sys.exit(f"patch_gfx_wiiu: no encontre: {a[:70]!r}")
    s = s.replace(a, b) if count == 0 else s.replace(a, b, count)

rep('#include <SDL2/SDL.h>\n', '')
rep('#include "fast/backends/imgui_impl_wiiu.h"\n', '', 0)
rep('#include "fast/backends/imgui_impl_wiiu.h" // ImGui_ImplWiiU_ControllerInput\n', '', 0)
rep('#include "ship/window/gui/Gui.h"\n', '')

# Gui::Init al final de gfx_wiiu_init
m = re.search(r'\n[^\n]*Ship::GuiWindowInitData window_impl;.*?GetGui\(\)->Init\(window_impl\);\n', s, re.S)
if not m: sys.exit("patch_gfx_wiiu: no encontre Gui::Init")
s = s[:m.start()] + '\n' + s[m.end():]

# Eventos: el host lee VPAD/KPAD; aqui no hay nada que hacer
m = re.search(r'static void gfx_wiiu_handle_events\(void\) \{\n.*?\n\}\n', s, re.S)
if not m: sys.exit("patch_gfx_wiiu: no encontre gfx_wiiu_handle_events")
s = s[:m.start()] + 'static void gfx_wiiu_handle_events(void) {\n}\n' + s[m.end():]

# Tele en 480 con formato 4:3 (configuracion de la Wii U): libultraship siempre usaba el modo ancho (854x480), que no
# corresponde a esa salida. Con 4:3 va el modo estandar de 640x480.
rep("""        case GX2_TV_SCAN_MODE_480I:
        case GX2_TV_SCAN_MODE_480P:
            tv_render_mode = GX2_TV_RENDER_MODE_WIDE_480P;
            tv_width = 854;
            tv_height = 480;
            break;""", """        case GX2_TV_SCAN_MODE_480I:
        case GX2_TV_SCAN_MODE_480P:
            if (GX2GetSystemTVAspectRatio() == GX2_ASPECT_RATIO_4_3) {
                tv_render_mode = GX2_TV_RENDER_MODE_STANDARD_480P;
                tv_width = 640;
                tv_height = 480;
            } else {
                tv_render_mode = GX2_TV_RENDER_MODE_WIDE_480P;
                tv_width = 854;
                tv_height = 480;
            }
            break;""")

if 'ImGui' in s.replace('// ', ''):
    for i, l in enumerate(s.split('\n')):
        if 'ImGui' in l and not l.strip().startswith('//'): print(i + 1, l)
    pass
open(out, 'w').write(s)
