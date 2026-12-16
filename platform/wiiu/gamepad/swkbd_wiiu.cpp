// Teclado del sistema de la Wii U (nn::swkbd de wut) para el nombre del perfil, como el swkbd del 3DS: mientras esta
// abierto el juego se detiene (igual que en el 3DS) y aqui se dibuja solo el teclado, en la tele y en el GamePad.
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <coreinit/filesystem.h>
#include <coreinit/memdefaultheap.h>
#include <coreinit/time.h>
#include <coreinit/thread.h>
#include <gx2/clear.h>
#include <gx2/context.h>
#include <gx2/display.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/state.h>
#include <gx2/surface.h>
#include <gx2/swap.h>
#include <nn/swkbd.h>
#include <vpad/input.h>
#include <whb/proc.h>

extern "C" void wiiu_log(const char* s);
extern "C" void wiiu_gfx_set_context(void);
extern "C" void wiiu_gfx_own_context(void);
extern "C" void wiiu_gfx_clear_next(void);

namespace {
struct Target { GX2ColorBuffer cb; GX2DepthBuffer db; bool ok; };
Target sTv, sDrc;

bool target_init(Target& t, uint32_t w, uint32_t h) {
    if (t.ok) return true;
    memset(&t.cb, 0, sizeof t.cb);
    t.cb.surface.use = GX2_SURFACE_USE_TEXTURE_COLOR_BUFFER_TV;
    t.cb.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    t.cb.surface.width = w;
    t.cb.surface.height = h;
    t.cb.surface.depth = 1;
    t.cb.surface.mipLevels = 1;
    t.cb.surface.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
    t.cb.surface.aa = GX2_AA_MODE1X;
    t.cb.surface.tileMode = GX2_TILE_MODE_DEFAULT;
    t.cb.viewNumSlices = 1;
    GX2CalcSurfaceSizeAndAlignment(&t.cb.surface);
    GX2InitColorBufferRegs(&t.cb);
    t.cb.surface.image = memalign(t.cb.surface.alignment, t.cb.surface.imageSize);
    memset(&t.db, 0, sizeof t.db);
    t.db.surface.use = GX2_SURFACE_USE_DEPTH_BUFFER;
    t.db.surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    t.db.surface.width = w;
    t.db.surface.height = h;
    t.db.surface.depth = 1;
    t.db.surface.mipLevels = 1;
    t.db.surface.format = GX2_SURFACE_FORMAT_FLOAT_R32;
    t.db.surface.aa = GX2_AA_MODE1X;
    t.db.surface.tileMode = GX2_TILE_MODE_DEFAULT;
    t.db.viewNumSlices = 1;
    t.db.depthClear = 1.0f;
    GX2CalcSurfaceSizeAndAlignment(&t.db.surface);
    GX2InitDepthBufferRegs(&t.db);
    t.db.surface.image = memalign(t.db.surface.alignment, t.db.surface.imageSize);
    t.ok = t.cb.surface.image && t.db.surface.image;
    return t.ok;
}

void draw_to(Target& t, bool tv) {
    // en su propio contexto del GPU (gfx_wiiu_host.cpp): asi no se queda nada del teclado en el del juego
    wiiu_gfx_own_context();
    GX2ClearColor(&t.cb, 0.05f, 0.07f, 0.18f, 1.0f);
    GX2ClearDepthStencilEx(&t.db, 1.0f, 0, GX2_CLEAR_FLAGS_BOTH);
    wiiu_gfx_own_context();
    GX2SetColorBuffer(&t.cb, GX2_RENDER_TARGET_0);
    GX2SetDepthBuffer(&t.db);
    GX2SetViewport(0, 0, (float)t.cb.surface.width, (float)t.cb.surface.height, 0.0f, 1.0f);
    GX2SetScissor(0, 0, t.cb.surface.width, t.cb.surface.height);
    if (tv) nn::swkbd::DrawTV(); else nn::swkbd::DrawDRC();
    GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER, t.cb.surface.image, t.cb.surface.imageSize);
    GX2CopyColorBufferToScanBuffer(&t.cb, tv ? GX2_SCAN_TARGET_TV : GX2_SCAN_TARGET_DRC);
}

void to_u16(const char* s, char16_t* d, size_t n) { size_t i = 0; for (; s && s[i] && i + 1 < n; i++) d[i] = (unsigned char)s[i]; d[i] = 0; }
}

// Abre el teclado y espera (el juego queda detenido). 1: OK con el texto en out; 0: cancelado o sin teclado.
extern "C" int ps_swkbd_input(const char* initial, const char* hint, int maxLen, char* out, size_t n) {
    if (n) out[0] = 0;
    if (!target_init(sTv, 1280, 720) || !target_init(sDrc, 854, 480)) { wiiu_log("[teclado] sin memoria para dibujar\n"); return 0; }
    FSClient* fs = (FSClient*)MEMAllocFromDefaultHeap(sizeof(FSClient));
    if (!fs) return 0;
    FSAddClient(fs, FS_ERROR_FLAG_ALL);
    nn::swkbd::CreateArg ca;
    ca.regionType = nn::swkbd::RegionType::USA;
    ca.fsClient = fs;
    ca.workMemory = MEMAllocFromDefaultHeap(nn::swkbd::GetWorkMemorySize(0));
    if (!ca.workMemory || !nn::swkbd::Create(ca)) {
        wiiu_log("[teclado] no se pudo crear el teclado del sistema\n");
        if (ca.workMemory) MEMFreeToDefaultHeap(ca.workMemory);
        FSDelClient(fs, FS_ERROR_FLAG_ALL);
        MEMFreeToDefaultHeap(fs);
        return 0;
    }
    static char16_t sInit[64], sHint[64], sOk[4] = u"OK";
    to_u16(initial, sInit, 64);
    to_u16(hint, sHint, 64);
    nn::swkbd::AppearArg aa;
    aa.keyboardArg.configArg.languageType = nn::swkbd::LanguageType::English;
    aa.keyboardArg.configArg.okString = sOk;
    aa.keyboardArg.configArg.disableNewLine = true;
    aa.inputFormArg.initialText = sInit;
    aa.inputFormArg.hintText = sHint;
    aa.inputFormArg.maxTextLength = maxLen > 0 ? maxLen : -1;
    aa.inputFormArg.higlightInitialText = true;
    int result = -1;
    if (!nn::swkbd::AppearInputForm(aa)) { wiiu_log("[teclado] no aparecio\n"); result = 0; }
    else wiiu_log("[teclado] abierto\n");
    while (result < 0) {
        if (!WHBProcIsRunning()) { result = 0; break; }
        VPADStatus vp;
        VPADReadError err;
        memset(&vp, 0, sizeof vp);
        VPADRead(VPAD_CHAN_0, &vp, 1, &err);
        VPADGetTPCalibratedPoint(VPAD_CHAN_0, &vp.tpNormal, &vp.tpNormal);
        nn::swkbd::ControllerInfo ci;
        ci.vpad = &vp;
        nn::swkbd::Calc(ci);
        if (nn::swkbd::IsNeedCalcSubThreadFont()) nn::swkbd::CalcSubThreadFont();
        if (nn::swkbd::IsNeedCalcSubThreadPredict()) nn::swkbd::CalcSubThreadPredict();
        if (nn::swkbd::IsDecideOkButton(nullptr)) {
            const char16_t* s = nn::swkbd::GetInputFormString();
            size_t i = 0;
            for (; s && s[i] && i + 1 < n; i++) out[i] = s[i] < 128 ? (char)s[i] : '?';
            if (n) out[i] = 0;
            result = 1;
        } else if (nn::swkbd::IsDecideCancelButton(nullptr)) result = 0;
        draw_to(sTv, true);
        draw_to(sDrc, false);
        GX2SwapScanBuffers();
        GX2Flush();
        GX2WaitForVsync();
    }
    nn::swkbd::DisappearInputForm();
    nn::swkbd::Destroy();
    MEMFreeToDefaultHeap(ca.workMemory);
    FSDelClient(fs, FS_ERROR_FLAG_ALL);
    MEMFreeToDefaultHeap(fs);
    wiiu_gfx_set_context();
    wiiu_gfx_clear_next(); // la imagen del juego se vuelve a dibujar completa
    char b[96]; snprintf(b, sizeof b, "[teclado] %s: '%s'\n", result ? "OK" : "cancelado", result ? out : ""); wiiu_log(b);
    return result;
}
