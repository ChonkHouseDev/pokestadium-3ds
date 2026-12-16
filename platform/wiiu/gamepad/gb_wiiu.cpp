// La pantalla de abajo del 3DS en el GamePad: el mismo codigo (platform/3ds/host/gb_*.inc) con ctru_wiiu.h.
// Su imagen de 320x240 (formato del 3DS: BGR, girada) se pasa a un color buffer lineal RGBA8 que el backend GX2 manda
// al GamePad en cada cuadro en lugar de la imagen del juego (gfx/patch_gx2_wiiu.py). Antes de que arranque el juego
// (pantalla de cartuchos) se presenta directo.
#include "ctru_wiiu.h"
#include "gb_blob_wiiu.h"
#include <cstdarg>
#include <gx2/surface.h>
#include <gx2/swap.h>
#include <gx2/mem.h>
#include <gx2/event.h>
#include <gx2/display.h>
#include <gx2/state.h>
#include <gx2/clear.h>
#include <coreinit/cache.h>
extern "C" void wiiu_log(const char* s);
static void logf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf(const char* fmt, ...) { char b[512]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); wiiu_log(b); }
static bool ps_romfs(void) { return true; }
static u32 intro_be(u32 a) { return *(const volatile u32*)(uintptr_t)a; } // la Wii U ya es big-endian
extern "C" bool gPsAspect43_3DS;
extern "C" bool gPsOneScreen; // gb_saves.inc: una sola pantalla
bool gPsAspect43_3DS;
extern "C" s32 gPsTimeMode, gPsHour3DS;
// La hora del dia del juego (como el 3DS): la del reloj de la Wii U (Clock) o la que se escogio en Options (Day,
// Sunset, Night). La opcion vive en el juego (gPsTimeMode) y se guarda en la SD (hora.cfg); el fondo del mapa y la
// pantalla libre leen gPsHour3DS. horaprueba.txt = hora, para probar en el emulador.
static void ps_time_mode_sync(void) {
    static int sLoaded, sSaved = -1;
    if (!sLoaded) {
        sLoaded = 1;
        int v = 0;
        if (FILE* f = fopen("sdmc:/3ds/pokestadium/hora.cfg", "rb")) { if (fscanf(f, "%d", &v) != 1) v = 0; fclose(f); }
        if (v < 0 || v > 3) v = 0;
        gPsTimeMode = v;
        sSaved = v;
    }
    int mode = gPsTimeMode;
    if (mode < 0 || mode > 3) mode = 0;
    if (mode != sSaved) {
        if (FILE* f = fopen("sdmc:/3ds/pokestadium/hora.cfg", "wb")) { fprintf(f, "%d\n", mode); fclose(f); }
        sSaved = mode;
    }
}
extern "C" int ps_hour_now(void) {
    static int sH = -2;
    if (sH == -2) { const u32 v = wiiu_flag("horaprueba"); sH = v < 24 ? (int)v : -1; }
    ps_time_mode_sync();
    if (gPsTimeMode == 1) return 12;
    if (gPsTimeMode == 2) return 18;
    if (gPsTimeMode == 3) return 22;
    if (sH >= 0) return sH;
    const time_t tt = time(nullptr); struct tm tmv; localtime_r(&tt, &tmv);
    return tmv.tm_hour;
}

// ---- pantallas ----
static u8 sBot[240 * 320 * 3]; // como el framebuffer de abajo del 3DS
static u8 sTop[240 * 400 * 3]; // la de arriba no se usa (el logo de arranque se dibuja aqui y se tira)
static volatile bool sBotDirty;
static bool sGameFrames; // ya corre el juego: el backend presenta en cada cuadro
static GX2ColorBuffer sCb;  // en el formato del GPU (lo que se copia al GamePad)
static GX2Surface sLin;     // lineal: aqui escribe la CPU; el GPU lo copia a sCb
static bool sCbOk;
extern "C" void wiiu_gfx_set_context(void);
extern "C" void wiiu_gfx_own_context(void);
extern "C" u8* ps_drc_fb(gfxScreen_t s) { return s == GFX_BOTTOM ? sBot : sTop; }
// Un aviso que hay que contestar (gb_link.inc: un invitado se fue a media batalla): la imagen de la pantalla de abajo
// sale tambien en la tele, porque puede no haber GamePad o estar en "una pantalla".
extern "C" { volatile int gPsTvNotice; }
static void cb_init(void) {
    if (sCbOk) return;
    memset(&sCb, 0, sizeof sCb);
    sCb.surface.use = GX2_SURFACE_USE_TEXTURE_COLOR_BUFFER_TV;
    sCb.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    sCb.surface.width = 320;
    sCb.surface.height = 240;
    sCb.surface.depth = 1;
    sCb.surface.mipLevels = 1;
    sCb.surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    sCb.surface.aa = GX2_AA_MODE1X;
    sCb.surface.tileMode = GX2_TILE_MODE_DEFAULT;
    sCb.viewNumSlices = 1;
    GX2CalcSurfaceSizeAndAlignment(&sCb.surface);
    GX2InitColorBufferRegs(&sCb);
    sCb.surface.image = memalign(sCb.surface.alignment, sCb.surface.imageSize);
    memset(&sLin, 0, sizeof sLin);
    sLin.use = GX2_SURFACE_USE_TEXTURE;
    sLin.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    sLin.width = 320;
    sLin.height = 240;
    sLin.depth = 1;
    sLin.mipLevels = 1;
    sLin.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    sLin.aa = GX2_AA_MODE1X;
    sLin.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
    GX2CalcSurfaceSizeAndAlignment(&sLin);
    sLin.image = memalign(sLin.alignment, sLin.imageSize);
    if (!sCb.surface.image || !sLin.image) return;
    memset(sLin.image, 0, sLin.imageSize);
    DCFlushRange(sCb.surface.image, sCb.surface.imageSize);
    wiiu_gfx_own_context();
    GX2ClearColor(&sCb, 0.0f, 0.0f, 0.0f, 1.0f); // que el GPU (y el emulador) lo conozcan como imagen de color
    wiiu_gfx_set_context();
    sCbOk = true;
}
extern "C" void wiiu_gfx_set_context(void);
// del formato del 3DS (columna x de 240 pixeles BGR, de abajo hacia arriba) a RGBA8 renglon por renglon, y al GPU
static void cb_convert(void) {
    u32* dst = (u32*)sLin.image;
    const u32 pitch = sLin.pitch;
    for (int y = 0; y < 240; y++) {
        u32* row = dst + (size_t)y * pitch;
        for (int x = 0; x < 320; x++) {
            const u8* p = &sBot[((size_t)x * 240 + (239 - y)) * 3];
            row[x] = (u32)p[2] << 24 | (u32)p[1] << 16 | (u32)p[0] << 8 | 0xFF;
        }
    }
    DCFlushRange(sLin.image, sLin.imageSize);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, sLin.image, sLin.imageSize);
    wiiu_gfx_own_context();
    GX2CopySurface(&sLin, 0, 0, &sCb.surface, 0, 0);
    GX2Invalidate(static_cast<GX2InvalidateMode>(GX2_INVALIDATE_MODE_COLOR_BUFFER | GX2_INVALIDATE_MODE_TEXTURE),
                  sCb.surface.image, sCb.surface.imageSize);
    wiiu_gfx_set_context(); // la copia usa el GPU y cambia el estado
}
// el backend la pide al copiar al GamePad (null: la imagen del juego)
extern "C" GX2ColorBuffer* ps_drc_colorbuf(void) {
    sGameFrames = true;
    if (!sCbOk || (gPsOneScreen && !gPsTvNotice)) return nullptr; // una pantalla: el GamePad muestra el juego, igual que la tele
    if (sBotDirty) { sBotDirty = false; cb_convert(); }
    return &sCb;
}
extern "C" void ps_drc_present(gfxScreen_t s) {
    if (s != GFX_BOTTOM) return;
    cb_init();
    if (!sCbOk) return;
    sBotDirty = true;
    if (sGameFrames) return;
    // antes del juego (pantalla de cartuchos): se presenta aqui
    sBotDirty = false;
    cb_convert();
    GX2CopyColorBufferToScanBuffer(&sCb, GX2_SCAN_TARGET_DRC);
    GX2SwapScanBuffers();
    GX2Flush();
    GX2SetDRCEnable(TRUE);
    wiiu_gfx_set_context();
}

// ---- rutas ----
extern "C" const char* ps_wiiu_path(const char* p, char* buf, size_t n) {
    static const char kSd[] = "sdmc:/3ds/pokestadium";
    if (!strncmp(p, kSd, sizeof kSd - 1)) { snprintf(buf, n, "fs:/vol/external01/wiiu/apps/pokestadium%s", p + sizeof kSd - 1); return buf; }
    if (!strncmp(p, "sdmc:/", 6)) { snprintf(buf, n, "fs:/vol/external01/%s", p + 6); return buf; }
    if (!strncmp(p, "romfs:/", 7)) { snprintf(buf, n, "fs:/vol/content/%s", p + 7); return buf; }
    return p;
}

static void log_sync(void) {} // el registro de la Wii U se escribe al momento (host_wiiu.c)
#include "gb_saves.inc"

// ---- lo que usa el host (host_wiiu.c) ----
extern "C" int ps_gb_present(int ch) { return (int)host_gb_present((u32)ch); }
extern "C" void ps_gb_power(int ch, int on) { host_gb_power((u32)ch, (u32)on); }
extern "C" int ps_gb_rw(int ch, int write, u32 addr, u8* buf, u32 size) { return (int)host_gb_rw((u32)ch | (write ? 0x100u : 0u), addr, buf, size); }
extern "C" void ps_gb_boot(void) { cb_init(); gb_boot_menu(); }
extern "C" void ps_gb_frame(void) {
    {   // (pruebas en el emulador) tecladoprueba.txt: abre el teclado del nombre a los 10 s
        static int sT = -1; static u64 sAt;
        if (sT < 0) { sT = host_flag("tecladoprueba") == 1; sAt = svcGetSystemTick() + 268111856ull * 10; }
        if (sT == 1 && svcGetSystemTick() > sAt) { sT = 2; sPfKb = true; }
    }
    gPsHour3DS = ps_hour_now(); // fondo del mapa segun la hora
    gb_tick(); ps_link_host_frame(); gb_bat_tick(); pf_kb_run();
}
extern "C" uint16_t ps_gb_buttons(void) { return (uint16_t)(gb_bat_buttons() | gb_sel_buttons()); }
extern "C" void ps_gb_exit(void) { ps_link_host_exit(); gb_flush("al salir"); gb_close(); }

// Yay0 (como host_3ds.cpp): gb_prof.inc descomprime con esto los retratos del perfil
void yay0(const u8* src, u8* dst, u32 avail) {
    u32 size = be32(src + 4);
    const u8* link = src + be32(src + 8);
    const u8* chunk = src + be32(src + 12);
    const u8* maskp = src + 16;
    u8* end = dst + size;
    u32 mask = 0;
    int bits = 0;
    (void)avail;
    while (dst < end) {
        if (bits == 0) { mask = be32(maskp); maskp += 4; bits = 32; }
        if (mask & 0x80000000u) {
            *dst++ = *chunk++;
        } else {
            u32 l = ((u32)link[0] << 8) | link[1];
            link += 2;
            u32 dist = (l & 0xFFF) + 1, n = l >> 12;
            n = n ? n + 2 : (u32)(*chunk++) + 0x12;
            u8* from = dst - dist;
            while (n-- && dst < end) *dst++ = *from++;
        }
        mask <<= 1;
        bits--;
    }
}

extern "C" int ps_drc_on_tv(void) {
    static int s = -1;
    if (s < 0) s = wiiu_flag("gamepad_en_tele") != 0xFFFFFFFFu;
    return s || gPsTvNotice;
}
