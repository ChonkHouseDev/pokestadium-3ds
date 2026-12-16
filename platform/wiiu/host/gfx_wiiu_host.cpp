#include <gx2/display.h>
// Graficos de la Wii U: el interprete Fast3D de libultraship con el backend GX2 (utsnik, rama wiiu-release).
// El juego y el interprete corren en big-endian, asi que la display list del juego se pasa tal cual (en el 3DS
// habia que convertirla). Los segmentos del N64 se resuelven dentro del interprete (patch_interp_wiiu.py).
#include <cstdio>
#include <cstring>
#include <gx2/event.h>
#include <coreinit/time.h>
#include <memory>
#include <algorithm>
#include <vector>
#include <unordered_map>
#include "fast/interpreter.h"
#include "fast/backends/gfx_gx2.h"
#include "fast/backends/gfx_window_backend_wiiu.h"
#include "ship/Context.h"

namespace Fast { void GfxSetInstance(std::shared_ptr<Interpreter> gfx); }

static std::shared_ptr<Fast::Interpreter> sInterp;
// GB Tower: cada cuadro del framebuffer del CPU reusa los mismos bufferes de mosaicos: olvidar la textura vieja
extern "C" void ps_gfx_tex_forget(const void* p) { if (sInterp) sInterp->TextureCacheDelete((const uint8_t*)p); }
static Fast::GfxWindowBackendWiiU* sWin;
static Fast::GfxRenderingAPIGX2* sRapi;
static const std::unordered_map<Mtx*, MtxF> sNoReplacements;
extern "C" { float gPsClearRgb[3]; float gPsClearA = 1.0f; float gPsAspectBase = 4.0f / 3.0f; }
static bool sClearNext = true;
extern "C" void wiiu_gfx_clear_next(void) { sClearNext = true; }

extern "C" void wiiu_log(const char* s);
extern "C" uint32_t ps_gfx_soft_frame(const void* dl);
extern "C" const uint8_t* const* ps_gfx_soft_textures(uint32_t* n);
extern "C" int wiiu_screen_43; // pantalla_43.txt en la SD

extern "C" void wiiu_gfx_init(void) {
    wiiu_log("[gfx] iniciando\n");
    auto ctx = Ship::Context::GetInstance();
    sWin = new Fast::GfxWindowBackendWiiU();
    sRapi = new Fast::GfxRenderingAPIGX2(ctx->GetConsoleVariables(), ctx->GetResourceManager());
    wiiu_log("[gfx] backend creado\n");
    sInterp = std::make_shared<Fast::Interpreter>();
    wiiu_log("[gfx] interprete creado\n");
    Fast::GfxSetInstance(sInterp);
    sInterp->Init(sWin, sRapi, "Pokemon Stadium", true, 1280, 720, 0, 0);
    // Pantalla: como en el 3DS, por omision se estira a todo lo ancho; 4:3 respeta la proporcion del N64
    uint32_t w = 0, h = 0; int32_t x = 0, y = 0;
    sWin->GetDimensions(&w, &h, &x, &y);
    gPsAspectBase = wiiu_screen_43 ? 4.0f / 3.0f : (h ? (float)w / (float)h : 16.0f / 9.0f);
    wiiu_log(wiiu_screen_43 ? "[gfx] pantalla 4:3\n" : "[gfx] pantalla completa\n");
    { char b[96]; snprintf(b, sizeof b, "[gfx] tele: modo %d, formato %s, imagen %ux%u\n", (int)GX2GetSystemTVScanMode(),
                           GX2GetSystemTVAspectRatio() == GX2_ASPECT_RATIO_4_3 ? "4:3" : "16:9", (unsigned)w, (unsigned)h); wiiu_log(b); }
    wiiu_log("[gfx] GX2 listo\n");
}

// ---- Memoria del juego que cambio -> texturas viejas fuera del cache ----
// El cache de texturas del interprete se busca por direccion y no revisa el contenido: cuando el juego carga otro
// Pokemon (u otra imagen) en la misma memoria, se seguia usando la textura del anterior (modelos de la renta y del VS
// que no cargaban o salian con pedazos de otros). Como el 3DS (host_mem_event): el juego avisa lo que copio de la ROM,
// lo que escribio para el RSP y lo que solto del pool; antes de dibujar el cuadro se tiran las texturas de esos rangos.
// Al soltar 2 MB o mas (cambio de modo, inicio/fin de pelea) se tira el cache completo, como en el 3DS.
extern "C" uint32_t wiiu_flag(const char* name);
static std::vector<std::pair<uintptr_t, uintptr_t>> sPsDirty;
static bool sPsDirtyAll;
static uint32_t sPsDirtyDropped, sPsDirtyClears;
extern "C" void ps_mem_event(uint32_t kind, void* addr, uint32_t size) {
    // 1 = asset copiado, 5 = escrito para el RSP o soltado del pool, 6 = llega un DMA, 8 = lectura de la ROM
    if ((kind != 1 && kind != 5 && kind != 6 && kind != 8) || size == 0) return;
    { static int sOff = -1; if (sOff < 0) { sOff = wiiu_flag("sin_invalidar") != 0xFFFFFFFFu; } if (sOff) return; } // prueba: SD:/wiiu/apps/pokestadium/sin_invalidar.txt
    if (kind == 5 && size >= 2048u * 1024u) { sPsDirtyAll = true; return; }
    const uintptr_t a = (uintptr_t)addr;
    if (!sPsDirty.empty() && sPsDirty.back().second == a) { sPsDirty.back().second = a + size; return; }
    sPsDirty.push_back({ a, a + size });
    if (sPsDirty.size() > 8192) { // demasiados pedazos: se juntan
        std::sort(sPsDirty.begin(), sPsDirty.end());
        std::vector<std::pair<uintptr_t, uintptr_t>> m;
        for (auto& r : sPsDirty) { if (!m.empty() && r.first <= m.back().second) m.back().second = std::max(m.back().second, r.second); else m.push_back(r); }
        sPsDirty.swap(m);
    }
}
static void ps_apply_dirty(void) {
    if (!sInterp || (!sPsDirtyAll && sPsDirty.empty())) return;
    auto& tc = sInterp->mTextureCache;
    if (sPsDirtyAll) {
        { static uint32_t sN; if (sN++ < 50) { char l[80]; snprintf(l, sizeof l, "[fb] el juego solto 2 MB o mas: cache de texturas vaciado (%u)\n", (unsigned)tc.map.size()); wiiu_log(l); } }
        for (auto it = tc.map.begin(); it != tc.map.end(); ++it) tc.free_texture_ids.push_back(it->second.texture_id);
        sPsDirtyDropped += (uint32_t)tc.map.size();
        tc.map.clear();
        tc.lru.clear();
        sPsDirtyClears++;
    } else {
        std::sort(sPsDirty.begin(), sPsDirty.end());
        std::vector<std::pair<uintptr_t, uintptr_t>> m;
        for (auto& r : sPsDirty) { if (!m.empty() && r.first <= m.back().second) m.back().second = std::max(m.back().second, r.second); else m.push_back(r); }
        auto hit = [&m](const uint8_t* p) {
            if (!p) return false;
            const uintptr_t x = (uintptr_t)p;
            auto it = std::upper_bound(m.begin(), m.end(), std::make_pair(x, UINTPTR_MAX));
            return it != m.begin() && x < (--it)->second;
        };
        for (auto it = tc.map.begin(); it != tc.map.end();) {
            const auto& k = it->first;
            if (hit(k.texture_addr) || hit(k.palette_addrs[0]) || hit(k.palette_addrs[1])) {
                tc.lru.erase(it->second.lru_location);
                tc.free_texture_ids.push_back(it->second.texture_id);
                it = tc.map.erase(it);
                sPsDirtyDropped++;
            } else {
                ++it;
            }
        }
    }
    sPsDirty.clear();
    sPsDirtyAll = false;
}

extern "C" void ps_fb_readbacks(void);
extern "C" uint32_t gPsFbReadN = 0;
extern "C" void wiiu_audio_stats(char* b, int n);
/* Diagnostico (cada segundo): cuadros, el mas lento, tiempo de dibujo y de copias del GPU, swaps y flips de la tele,
 * atraso del GPU (comandos enviados contra terminados), resolucion del juego y el audio */
extern "C" uint32_t gPsTexReuse;
static uint32_t sReuse0;
static void diag_segundo(uint64_t usFrame, uint64_t usRead, uint32_t width) {
    static OSTime sT0;
    static uint32_t sFr, sSw0, sFl0, sRead0, sW;
    static uint64_t sMax, sSum, sReadUs;
    const OSTime now = OSGetSystemTime();
    sFr++; sSum += usFrame; sReadUs += usRead; if (usFrame > sMax) sMax = usFrame;
    if (width) sW = width;
    if (!sT0) { sT0 = now; return; }
    if (OSTicksToMilliseconds(now - sT0) < 1000) return;
    uint32_t swaps = 0, flips = 0; OSTime lastFlip = 0, lastVsync = 0;
    GX2GetSwapStatus(&swaps, &flips, &lastFlip, &lastVsync);
    const OSTime sub = GX2GetLastSubmittedTimeStamp(), ret = GX2GetRetiredTimeStamp();
    char a[128], b[400];
    wiiu_audio_stats(a, sizeof a);
    snprintf(b, sizeof b, "[diag] %u cuadros (max %u ms, dibujo %u ms) copias GPU %u (%u ms) swaps %u flips %u atraso GPU %u us ancho %u texturas tiradas %u (cache %u, vaciados %u, resubidas %u) | %s\n",
             (unsigned)sFr, (unsigned)(sMax / 1000), (unsigned)(sSum / 1000), (unsigned)(gPsFbReadN - sRead0), (unsigned)(sReadUs / 1000),
             (unsigned)(swaps - sSw0), (unsigned)(flips - sFl0), (unsigned)(sub > ret ? OSTicksToMicroseconds(sub - ret) : 0), (unsigned)sW, (unsigned)sPsDirtyDropped,
             (unsigned)(sInterp ? sInterp->mTextureCache.map.size() : 0), (unsigned)sPsDirtyClears, (unsigned)(gPsTexReuse - sReuse0), a);
    sPsDirtyDropped = 0; sPsDirtyClears = 0; sReuse0 = gPsTexReuse;
    wiiu_log(b);
    sT0 = now; sFr = 0; sMax = sSum = sReadUs = 0; sSw0 = swaps; sFl0 = flips; sRead0 = gPsFbReadN;
}
extern "C" void wiiu_gfx_frame(void* dl) {
    const OSTime tFrame0 = OSGetSystemTime();
    uint64_t usRead = 0;
    uint32_t diagW = 0;
    if (!sInterp || !dl) return;
    static unsigned sN;
    const bool trace = ++sN <= 3; /* los primeros cuadros, paso por paso (si se traba en la consola, el registro dice donde) */
    char b[64];
    // Resolucion del juego (al cambiar se limpia la imagen: lo que dibujo la otra resolucion no se queda en las franjas): Stadium cambia entre 320x240 y 640x480 (menus en alta resolucion). Libultraship escala
    // todo desde mNativeDimensions (fijo en 320x240): se toma el ancho del primer G_SETCIMG del cuadro, como el 3DS
    // (GfxConvertFramebufferWidth).
    {
        // de paso, el RDP por software dibuja lo que va fuera de la pantalla (gfx_soft_wiiu.cpp)
        const uint32_t width = ps_gfx_soft_frame(dl);
        // Texturas cuyo contenido cambio en la memoria del juego (letras, fondos JPEG, imagenes que dibujo el RDP por
        // software): se borran del cache del interprete. Igual que el 3DS: muestreo, una vez por textura por cuadro.
        {
            struct TexState { uint32_t hash, frame; };
            static std::unordered_map<const uint8_t*, TexState> sTexHash;
            uint32_t n = 0;
            const uint8_t* const* tex = ps_gfx_soft_textures(&n);
            for (uint32_t i = 0; i < n; i++) {
                const uint8_t* p = tex[i];
                auto it = sTexHash.find(p);
                if (it != sTexHash.end() && it->second.frame == sN) continue;
                const uint32_t* w = (const uint32_t*)((uintptr_t)p & ~3u);
                const uint32_t words = 1024; // 4 KB
                uint32_t h = 2166136261u;
                for (uint32_t k = 0; k < 16; k++) h = (h ^ w[k]) * 16777619u;
                for (uint32_t k = 0; k < 16; k++) h = (h ^ w[words - 1 - k]) * 16777619u;
                for (uint32_t k = 0; k < 64; k++) h = (h ^ w[k * (words / 64) + (k & 3)]) * 16777619u;
                if (it == sTexHash.end()) { sTexHash.emplace(p, TexState{ h, sN }); continue; }
                it->second.frame = sN;
                if (it->second.hash != h) { it->second.hash = h; sInterp->TextureCacheDelete(p); }
            }
            if (sTexHash.size() > 8192) sTexHash.clear();
        }
        diagW = width;
        if (width >= 160 && width <= 1024) {
            static uint32_t sLastW;
            const uint32_t height = width * 3 / 4;
            if (width != sLastW) { sClearNext = true; snprintf(b, sizeof b, "[gfx] resolucion del juego %ux%u\n", width, height); wiiu_log(b); sLastW = width; }
            sInterp->mNativeDimensions.width = width;
            sInterp->mNativeDimensions.height = height;
        }
    }
    // Al empezar (y al volver de HOME) la imagen se limpia una vez en negro: el juego conserva el color entre cuadros
    // como el N64 y nunca dibuja en las franjas de los lados (modo 4:3)
    if (trace) { snprintf(b, sizeof b, "[gfx] cuadro %u: inicio\n", sN); wiiu_log(b); }
    sInterp->StartFrame();
    if (sClearNext) { // se limpia y en el mismo cuadro se dibuja el juego (no se pierde ningun cuadro)
        sClearNext = false;
        sRapi->StartFrame();
        sRapi->StartDrawToFramebuffer(0, 1);
        sRapi->ClearFramebuffer(true, true);
    }
    if (trace) wiiu_log("[gfx]   StartFrame listo\n");
    // Sin la GUI de Ship: el juego se dibuja directo en la ventana (sin bufer intermedio)
    sInterp->mGameWindowViewport.x = sInterp->mGameWindowViewport.y = 0;
    sInterp->mGameWindowViewport.width = sInterp->mGfxCurrentWindowDimensions.width;
    sInterp->mGameWindowViewport.height = sInterp->mGfxCurrentWindowDimensions.height;
    sInterp->mCurDimensions.width = sInterp->mGfxCurrentWindowDimensions.width;
    sInterp->mCurDimensions.height = sInterp->mGfxCurrentWindowDimensions.height;
    ps_apply_dirty();
    sInterp->Run(reinterpret_cast<Gfx*>(dl), sNoReplacements);
    { const OSTime t = OSGetSystemTime(); ps_fb_readbacks(); usRead = OSTicksToMicroseconds(OSGetSystemTime() - t); } // imagenes aparte que dibujo el GPU (retratos 3D) -> memoria del juego
    if (trace) wiiu_log("[gfx]   Run listo\n");
    sInterp->EndFrame();
    diag_segundo(OSTicksToMicroseconds(OSGetSystemTime() - tFrame0), usRead, diagW);
    if (trace) wiiu_log("[gfx]   EndFrame listo\n");
    if (sN == 3 || sN % 300 == 0) { // se presentan imagenes? (en la consola real la pantalla se veia negra)
        uint32_t swaps = 0, flips = 0; OSTime lastFlip = 0, lastVsync = 0;
        GX2GetSwapStatus(&swaps, &flips, &lastFlip, &lastVsync);
        snprintf(b, sizeof b, "[gfx] cuadro %u: swaps %u flips %u\n", sN, (unsigned)swaps, (unsigned)flips);
        wiiu_log(b);
    }
}

void gfx_wiiu_teardown(void);
extern "C" void wiiu_gfx_shutdown(void) {
    wiiu_log("[gfx] cerrando GX2\n");
    gfx_wiiu_teardown(); // GX2, ProcUI y WHBProcShutdown
    wiiu_log("[gfx] GX2 cerrado\n");
}

#include <atomic>
extern std::atomic<bool> has_foreground;
extern "C" int wiiu_gfx_foreground(void) { return has_foreground.load() ? 1 : 0; }

extern "C" void ps_spdlog_line(char level, const char* text) {
    static unsigned sInfo, sOther;
    if (level == 'I' ? sInfo++ >= 300 : sOther++ >= 200) return;
    char b[200];
    snprintf(b, sizeof b, "[lus %c] %s\n", level, text);
    wiiu_log(b);
}

// Variables de libultraship (cvars): por ahora los valores de fabrica
extern "C" int ps_cvar_int(const char* name, int fallback) {
    (void)name;
    return fallback;
}

void gfx_wiiu_set_context_state(void);
extern "C" void wiiu_gfx_set_context(void) { gfx_wiiu_set_context_state(); }
// Copias y limpiezas fuera del interprete (GamePad, lectura de imagenes): en su propio contexto del GPU. En la consola
// GX2CopySurface y GX2ClearColor cambian registros (textura, sombreador, destino) y se quedaban en el contexto del
// juego: lo siguiente que dibujaba el interprete sin volver a poner su textura tomaba la imagen del GamePad (los fondos
// JPEG salian como ruido). Cemu no lo imita. Despues se vuelve con wiiu_gfx_set_context().
#include <gx2/state.h>
#include <malloc.h>
extern "C" void wiiu_gfx_own_context(void) {
    static GX2ContextState* sCtx;
    if (!sCtx) {
        sCtx = static_cast<GX2ContextState*>(memalign(GX2_CONTEXT_STATE_ALIGNMENT, sizeof(GX2ContextState)));
        if (!sCtx) return;
        GX2SetupContextStateEx(sCtx, TRUE); // (tambien lo deja puesto)
        return;
    }
    GX2SetContextState(sCtx);
}

// GB Tower: la pantalla del Game Boy siempre en 4:3 como en el N64 (estirada a lo ancho se ve aplastada); al salir
// vuelve el formato que estaba
extern "C" void wiiu_gfx_gbtower_43(int on) {
    static float sAntes;
    static bool sPuesto;
    if (on && !sPuesto) { sAntes = gPsAspectBase; gPsAspectBase = 4.0f / 3.0f; sPuesto = true; sClearNext = true; }
    else if (!on && sPuesto) { gPsAspectBase = sAntes; sPuesto = false; sClearNext = true; }
}

// formato elegido en la pantalla de cartuchos del GamePad (como el 3DS): 4:3 o pantalla completa
extern "C" void wiiu_gfx_set_43(int on) {
    if (!sWin) return;
    wiiu_screen_43 = on;
    uint32_t w = 0, h = 0; int32_t x = 0, y = 0;
    sWin->GetDimensions(&w, &h, &x, &y);
    gPsAspectBase = on ? 4.0f / 3.0f : (h ? (float)w / (float)h : 16.0f / 9.0f);
    sClearNext = true;
}
