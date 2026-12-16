// Lo que el juego dibuja FUERA de la pantalla (paneles de Game Pak Check, cuadros de los menus, el mapa): el mismo
// RDP por software del 3DS (platform/3ds/host/soft_rdp.cpp) lo dibuja en la memoria del juego antes de que el
// interprete corra el cuadro; el interprete no dibuja mientras la imagen de color no sea la pantalla (gPsOffscreen).
// Es el recorrido softWalk de gfx_convert.cpp, sin la conversion: en la Wii U la display list ya es nativa.
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "soft_rdp.h"

extern "C" uint32_t gPsNotScreenFb;
extern "C" void wiiu_log(const char* s);
extern "C" uint32_t wiiu_flag(const char* name);
#include <cstdio> // port/ps_jp.c: imagen de 320 que no es la pantalla (VS japones)

namespace {
SoftRdp sSoft;

std::vector<const uint8_t*> sTex; // G_SETTIMG del cuadro (para saber si su contenido cambio)
uint32_t sSeg[16];

// Imagenes aparte que reciben triangulos (retratos 3D de las batallas): las dibuja el GPU en un framebuffer del
// interprete y se copian a la memoria del juego al terminar el cuadro (como G_PS_FB del 3DS). El RDP por software no
// las toca: lo que el GPU copio (fondo + modelo) no se debe pisar con el fondo del siguiente cuadro.
struct FbTarget { uint32_t w = 0, h = 0, rectH = 0; bool tris = false; };
std::unordered_map<const uint8_t*, FbTarget> sTargets;   // del cuadro
std::unordered_map<const uint8_t*, FbTarget> sGpu;       // del cuadro, solo las que tienen triangulos
std::unordered_map<const uint8_t*, uint32_t> sPrevGpu;   // destino -> cuadros desde que el GPU lo dibujo

uint8_t* resolve(uint32_t a) {
    if (a >= 0x10000000u) return reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(a));
    if (a == 0) return nullptr;
    const uint32_t b = sSeg[(a >> 24) & 0xF];
    return b ? reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(b + (a & 0x00FFFFFF))) : nullptr;
}
}

// Pantalla y z-buffer del cuadro: el interprete no dibuja mientras la imagen de color sea otra
extern "C" { void* gPsScreenFb; void* gPsZImg; bool gPsOffscreen; }

// Regresa el ancho de la pantalla (320 o 640) o 0 si no se vio
extern "C" uint32_t ps_gfx_soft_frame(const void* dl) {
    sTex.clear();
    std::memset(sSeg, 0, sizeof sSeg);
    const uint32_t* stack[32];
    int sp = 0;
    const uint32_t* pc = static_cast<const uint32_t*>(dl);
    uint8_t *mainFb = nullptr, *zImg = nullptr;
    uint32_t mainW = 0;
    uint32_t sig = 0, nimg = 0; char desc[160]; int dn = 0; // registro: imagenes de color del cuadro
    sSoft.ResetFrame();
    sSoft.SetDrawing(false);
    sTargets.clear();
    FbTarget* cur = nullptr;
    for (uint32_t guard = 0; pc && guard < 400000; guard++) {
        const uint32_t w0 = pc[0], w1 = pc[1];
        const uint8_t op = w0 >> 24;
        const uint32_t* next = pc + 2;
        switch (op) {
            case 0xDE: { // G_DL
                const uint32_t* t = reinterpret_cast<const uint32_t*>(resolve(w1));
                if (!t) break;
                if (((w0 >> 16) & 0xFF) == 0) { if (sp < 32) stack[sp++] = next; else break; }
                next = t;
                break;
            }
            case 0xDF: next = sp ? stack[--sp] : nullptr; break; // G_ENDDL
            case 0xDB: // G_MOVEWORD
                if (((w0 >> 16) & 0xFF) == 0x06) sSeg[((w0 & 0xFFFF) >> 2) & 0xF] = w1;
                break;
            case 0xFE: zImg = resolve(w1); break; // G_SETZIMG
            case 0xFF: { // G_SETCIMG
                uint8_t* p = resolve(w1);
                const uint32_t w = (w0 & 0xFFF) + 1;
                if (!mainFb && (w == 320 || w == 640) && p && (uint32_t)(uintptr_t)p != gPsNotScreenFb && p != zImg) { mainFb = p; mainW = w; }
                const bool off = p && p != mainFb && p != zImg; // el z-buffer se limpia con SETCIMG + relleno: eso lo hace el interprete
                sig = sig * 31 + (off ? (uint32_t)(uintptr_t)p : 1u) + w;
                if (nimg++ < 6 && dn < 140) dn += snprintf(desc + dn, sizeof desc - dn, " %08x/%u%s", (unsigned)(uintptr_t)p, (unsigned)w, off ? "*" : "");
                sSoft.Command(w0, w1, p, 0, 0);
                sSoft.SetDrawing(off && !sPrevGpu.count(p));
                cur = off ? &sTargets[p] : nullptr;
                if (cur) cur->w = w;
                break;
            }
            case 0xFD: { // G_SETTIMG
                uint8_t* p = resolve(w1);
                sSoft.Command(w0, w1, p, 0, 0);
                if (p && (sTex.empty() || sTex.back() != p)) sTex.push_back(p);
                break;
            }
            case 0xE4: case 0xE5: // texrect + G_RDPHALF_1 + G_RDPHALF_2
                if (cur) { const uint32_t y = ((w0 & 0xFFF) + 3) >> 2; if (y > cur->rectH) cur->rectH = y; }
                sSoft.Command(w0, w1, nullptr, pc[3], pc[5]);
                next = pc + 6;
                break;
            case 0xF6: case 0x05: case 0x06: case 0x07: // rectangulo de relleno, triangulos
                if (cur) {
                    if (op == 0xF6) { const uint32_t y = ((w0 & 0xFFF) >> 2) + 1; if (y > cur->rectH) cur->rectH = y; }
                    else cur->tris = true;
                }
                sSoft.Command(w0, w1, nullptr, 0, 0);
                break;
            case 0xED: // G_SETSCISSOR: alto de la imagen aparte
                if (cur) { const uint32_t y = (w1 & 0xFFF) >> 2; if (y > cur->h) cur->h = y; }
                sSoft.Command(w0, w1, nullptr, 0, 0);
                break;
            default:
                if (op >= 0xE2) sSoft.Command(w0, w1, nullptr, 0, 0);
                break;
        }
        pc = next;
    }
    sSoft.EndFrame();
    sSoft.SetDrawing(false);
    sGpu.clear();
    for (auto it = sPrevGpu.begin(); it != sPrevGpu.end();) { if (++it->second > 8) it = sPrevGpu.erase(it); else ++it; }
    for (auto& [p, t] : sTargets) {
        if (!t.tris || !t.w) continue;
        FbTarget g = t;
        if (!g.h || (g.rectH && g.rectH < g.h)) g.h = g.rectH ? g.rectH : g.w; // el scissor suele ser de la pantalla
        if (g.h > 480) g.h = 480;
        const bool nuevo = !sPrevGpu.count(p);
        sGpu[p] = g;
        sPrevGpu[p] = 0;
        static uint32_t sLogsFb;
        if (nuevo && sLogsFb < 100) {
            sLogsFb++;
            char b[96];
            snprintf(b, sizeof b, "[fb] imagen con triangulos %08x %ux%u (GPU)\n", (unsigned)(uintptr_t)p, (unsigned)g.w, (unsigned)g.h);
            wiiu_log(b);
        }
    }
    gPsScreenFb = mainFb;
    gPsZImg = zImg;
    gPsOffscreen = false;
    static uint32_t sLastSig, sLogs;
    if (sig != sLastSig && sLogs < 200) {
        sLastSig = sig; sLogs++;
        char b[256];
        snprintf(b, sizeof b, "[soft] imagenes:%s\n", nimg ? desc : " ninguna");
        wiiu_log(b);
    }
    return mainW;
}

extern "C" const uint8_t* const* ps_gfx_soft_textures(uint32_t* n) { *n = (uint32_t)sTex.size(); return sTex.data(); }

// La imagen p recibe triangulos este cuadro: la dibuja el GPU (ancho y alto de la imagen)
extern "C" int ps_gfx_fb_target(const void* p, uint32_t* w, uint32_t* h) {
    static int sOff = -1;
    if (sOff < 0) sOff = wiiu_flag("sin_fb") != 0xFFFFFFFFu; // SD:/wiiu/apps/pokestadium/sin_fb.txt: sin imagenes en el GPU
    if (sOff) return 0;
    auto it = sGpu.find(static_cast<const uint8_t*>(p));
    if (it == sGpu.end()) return 0;
    *w = it->second.w;
    *h = it->second.h;
    return 1;
}
