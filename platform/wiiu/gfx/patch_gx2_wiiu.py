#!/usr/bin/env python3
"""Backend GX2 (utsnik/libultraship) para Stadium: el color con que se limpia la imagen se puede cambiar desde el
host (prueba de presentacion en la consola: si se ve el color, GX2 si llega a la pantalla).
Uso: patch_gx2_wiiu.py <gfx_gx2.cpp> <salida>"""
import sys
src, out = sys.argv[1], sys.argv[2]
s = open(src).read()
a = "        GX2ClearColor(&buffer->color_buffer, 0.0f, 0.0f, 0.0f, 1.0f);"
if s.count(a) != 1: sys.exit("patch_gx2_wiiu: no encontre GX2ClearColor")
s = s.replace(a, "        GX2ClearColor(&buffer->color_buffer, gPsClearRgb[0], gPsClearRgb[1], gPsClearRgb[2], gPsClearA);")
a = "namespace Fast {"
i = s.find(a)
if i < 0: sys.exit("patch_gx2_wiiu: no encontre namespace Fast")
s = s[:i] + 'extern "C" float gPsClearRgb[3];\nextern "C" float gPsClearA;\n' + s[i:]

# Lectura de un framebuffer a la CPU (G_PS_FB: imagenes aparte con triangulos, como los retratos 3D de los
# Pokemon en las batallas): se copia a una superficie lineal, se espera al GPU y se convierte a RGBA16 del N64
old = """    // New upstream, used for screenshots//framebuffer effects. Not implemented for
    // GX2 yet: leave the caller's buffer untouched rather than returning garbage.
    (void)fbId;
    (void)width;
    (void)height;
    (void)rgba16Buf;
}"""
new = """    (void)fbId;
    (void)width;
    (void)height;
    (void)rgba16Buf;
}

// Stadium (G_PS_FB): el framebuffer completo en RGBA8 (R en el byte alto), renglon por renglon (w x h)
extern "C" void wiiu_gfx_own_context(void);
extern "C" void wiiu_log(const char*);
extern "C" uint32_t wiiu_flag(const char* name);
extern "C" int ps_gx2_read_fb_rgba8(int fbId, uint32_t* out, uint32_t w, uint32_t h) {
    struct Framebuffer* fb = gfx_gx2_lookup_framebuffer(fbId);
    if (!fb || !fb->color_buffer.surface.image || !out) {
        return 0;
    }
    // Framebuffer lineal (los de las imagenes aparte, ver ps_fb_linear): el GPU ya dibuja en renglones seguidos y el CPU
    // los lee directo de su memoria al terminar el GPU. GX2CopySurface a una superficie lineal la hace el CPU pixel por
    // pixel: 49 ms por cada imagen de 300x252 medidos en la consola (la renta bajaba a 15 cuadros por segundo).
    static bool sForceCopy;
    if (fb->color_buffer.surface.tileMode == GX2_TILE_MODE_LINEAR_ALIGNED && !sForceCopy) {
        const GX2Surface& sf = fb->color_buffer.surface;
        const OSTime t0 = OSGetSystemTime();
        gfx_gx2_draw_done("ps readback (lineal)");
        const OSTime t1 = OSGetSystemTime();
        DCInvalidateRange(sf.image, sf.imageSize);
        const uint32_t cw = w < sf.width ? w : sf.width, ch = h < sf.height ? h : sf.height;
        for (uint32_t y = 0; y < ch; y++) {
            memcpy(out + (size_t)y * w, static_cast<const uint32_t*>(sf.image) + (size_t)y * sf.pitch, cw * 4);
        }
        const OSTime t2 = OSGetSystemTime();
        static uint32_t sN;
        static std::map<uint32_t, uint32_t> sPorAncho; // comprobacion: las primeras 3 de cada tamano se leen tambien con la copia de antes y se comparan
        if (sPorAncho[sf.width]++ < 3) {
            std::vector<uint32_t> tmp((size_t)w * h);
            sForceCopy = true;
            const int ok = ps_gx2_read_fb_rgba8(fbId, tmp.data(), w, h);
            sForceCopy = false;
            uint32_t dif = 0, difA = 0;
            for (uint32_t y = 0; y < ch; y++) for (uint32_t x = 0; x < cw; x++) {
                const uint32_t p = tmp[(size_t)y * w + x], q = out[(size_t)y * w + x];
                dif += p != q; difA += (p & 0xFF) != (q & 0xFF);
            }
            char l[224];
            snprintf(l, sizeof l, "[fb] lectura lineal %u (%ux%u, renglon de %u): %u pixeles distintos de la copia de antes (%u en el alfa; primero %08X contra %08X)%s\\n", (unsigned)sN, (unsigned)sf.width,
                     (unsigned)sf.height, (unsigned)sf.pitch, (unsigned)dif, (unsigned)difA, (unsigned)out[0], (unsigned)tmp[0], ok ? "" : " (la copia fallo)");
            wiiu_log(l);
        }
        if (sN < 24 || (sN & 255) == 0) {
            char l[128];
            snprintf(l, sizeof l, "[fb] lectura lineal %u: espera %u us, copia %u us\\n", (unsigned)sN, (unsigned)OSTicksToMicroseconds(t1 - t0), (unsigned)OSTicksToMicroseconds(t2 - t1));
            wiiu_log(l);
        }
        sN++;
        return 1;
    }
    static GX2Surface lin;
    static uint32_t linW, linH;
    const uint32_t sw = fb->color_buffer.surface.width, sh = fb->color_buffer.surface.height;
    if (linW != sw || linH != sh || !lin.image) {
        if (lin.image) {
            free(lin.image);
        }
        memset(&lin, 0, sizeof lin);
        lin.use = GX2_SURFACE_USE_TEXTURE;
        lin.dim = GX2_SURFACE_DIM_TEXTURE_2D;
        lin.width = sw;
        lin.height = sh;
        lin.depth = 1;
        lin.mipLevels = 1;
        lin.format = GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8;
        lin.aa = GX2_AA_MODE1X;
        lin.tileMode = GX2_TILE_MODE_LINEAR_SPECIAL;
        GX2CalcSurfaceSizeAndAlignment(&lin);
        lin.image = memalign(lin.alignment, lin.imageSize);
        linW = sw;
        linH = sh;
        if (!lin.image) {
            linW = linH = 0;
            return 0;
        }
    }
    // Orden de la lectura. Antes: copia y luego espera al GPU. Si GX2CopySurface a una superficie lineal la hace el CPU
    // (lee la memoria del framebuffer en el momento), el GPU aun no habia dibujado el modelo de este cuadro: se leia
    // el cuadro anterior o uno a medias (ruido al girar el modelo en la renta, el primer modelo del VS vacio, retratos
    // con el Pokemon anterior), y el DCInvalidateRange de despues tiraba lo que el CPU acababa de escribir. Ahora:
    // se espera al GPU ANTES de copiar, el CPU suelta lo que tenia guardado de esa memoria, y al final se usa
    // DCFlushRange (vale tanto si copio el CPU como si copio el GPU). lectura_vieja.txt: el orden de antes.
    static int sOld = -1;
    if (sOld < 0) sOld = wiiu_flag("lectura_vieja") != 0xFFFFFFFFu;
    const OSTime t0 = OSGetSystemTime();
    if (!sOld) gfx_gx2_draw_done("ps readback (antes)");
    const OSTime t1 = OSGetSystemTime();
    wiiu_gfx_own_context(); // la copia cambia registros: fuera del contexto del interprete (gfx_wiiu_host.cpp)
    GX2Invalidate(static_cast<GX2InvalidateMode>(GX2_INVALIDATE_MODE_COLOR_BUFFER | GX2_INVALIDATE_MODE_TEXTURE),
                  fb->color_buffer.surface.image, fb->color_buffer.surface.imageSize);
    if (!sOld) DCInvalidateRange(fb->color_buffer.surface.image, fb->color_buffer.surface.imageSize);
    DCFlushRange(lin.image, lin.imageSize);
    const OSTime t2 = OSGetSystemTime();
    GX2CopySurface(&fb->color_buffer.surface, 0, 0, &lin, 0, 0);
    const OSTime t3 = OSGetSystemTime();
    GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER, lin.image, lin.imageSize);
    gfx_gx2_draw_done("ps readback");
    const OSTime t4 = OSGetSystemTime();
    if (sOld) DCInvalidateRange(lin.image, lin.imageSize);
    else DCFlushRange(lin.image, lin.imageSize);
    {   // medicion: cuanto tarda cada paso (si la copia tarda milisegundos y la espera de despues casi nada, copia el CPU)
        static uint32_t sN;
        if (sN < 24 || (sN & 255) == 0) {
            char l[160];
            snprintf(l, sizeof l, "[fb] lectura %u (%ux%u%s): espera antes %u us, copia %u us, espera despues %u us\\n", (unsigned)sN, (unsigned)sw, (unsigned)sh,
                     sOld ? ", orden viejo" : "", (unsigned)OSTicksToMicroseconds(t1 - t0), (unsigned)OSTicksToMicroseconds(t3 - t2), (unsigned)OSTicksToMicroseconds(t4 - t3));
            wiiu_log(l);
        }
        sN++;
    }
    const uint32_t cw = w < sw ? w : sw, ch = h < sh ? h : sh;
    for (uint32_t y = 0; y < ch; y++) {
        memcpy(out + (size_t)y * w, static_cast<const uint32_t*>(lin.image) + (size_t)y * lin.pitch, cw * 4);
    }
    gfx_wiiu_set_context_state();
    if (current_framebuffer) {
        GX2SetColorBuffer(&current_framebuffer->color_buffer, GX2_RENDER_TARGET_0);
        GX2SetDepthBuffer(&current_framebuffer->depth_buffer);
    }
    return 1;
}"""
if s.count(old) != 1: sys.exit("patch_gx2_wiiu: no encontre ReadFramebufferToCPU")
s = s.replace(old, new)

# GamePad: la pantalla de abajo del 3DS (gamepad/gb_wiiu.cpp) en lugar de la imagen del juego
a = "    GX2CopyColorBufferToScanBuffer(&main_framebuffer.color_buffer, GX2_SCAN_TARGET_DRC);"
if s.count(a) != 1: sys.exit("patch_gx2_wiiu: no encontre la copia al GamePad")
s = s.replace(a, """    {
        GX2ColorBuffer* drc = ps_drc_colorbuf();
        GX2CopyColorBufferToScanBuffer(drc ? drc : &main_framebuffer.color_buffer, GX2_SCAN_TARGET_DRC);
    }""")
a2 = "    GX2CopyColorBufferToScanBuffer(&main_framebuffer.color_buffer, GX2_SCAN_TARGET_TV);"
if s.count(a2) != 1: sys.exit("patch_gx2_wiiu: no encontre la copia a la tele")
# (pruebas en el emulador) gamepad_en_tele.txt: la imagen del GamePad tambien en la tele
s = s.replace(a2, """    {
        GX2ColorBuffer* tv = ps_drc_on_tv() ? ps_drc_colorbuf() : nullptr;
        GX2CopyColorBufferToScanBuffer(tv ? tv : &main_framebuffer.color_buffer, GX2_SCAN_TARGET_TV);
    }""")
i = s.find("namespace Fast {")
s = s[:i] + 'extern "C" GX2ColorBuffer* ps_drc_colorbuf(void);\nextern "C" int ps_drc_on_tv(void);\n' + s[i:]

# Texturas que se vuelven a subir en un id que ya tenia imagen (el cache solto el id y se reusa, o el juego cambio la
# imagen): el backend copiaba los pixeles nuevos encima de la misma memoria mientras el GPU podia estar dibujando aun el
# cuadro anterior con la textura vieja. En la consola el GPU va atrasado y lee mitad vieja, mitad nueva (bloques de ruido
# en los retratos de la renta); en Cemu no se ve. Ahora cada subida a un id usado va a memoria nueva y la vieja se suelta
# cuando el GPU ya paso (gfx_gx2_defer_image_free). subir_encima.txt regresa a como estaba, para comparar.
a = "static void gfx_gx2_upload_texture(const uint8_t* rgba32_buf, uint32_t width, uint32_t height) {"
if s.count(a) != 1: sys.exit("patch_gx2_wiiu: no encontre gfx_gx2_upload_texture")
s = s.replace(a, """extern "C" uint32_t wiiu_flag(const char* name);
extern "C" uint32_t gPsTexReuse;
uint32_t gPsTexReuse = 0;
static bool ps_tex_used(const struct GX2TextureEntry* tex) {
    static int sOff = -1;
    if (sOff < 0) sOff = wiiu_flag("subir_encima") != 0xFFFFFFFFu;
    if (!tex->texture_uploaded || !tex->texture.surface.image) return false;
    gPsTexReuse++;
    return !sOff;
}
""" + a)
for a in ["""    if ((tex->texture.surface.width != width) || (tex->texture.surface.height != height) ||
        (tex->texture.surface.format != GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8) ||""",
          """    if ((tex->texture.surface.width != width) || (tex->texture.surface.height != height) ||
        (tex->texture.surface.format != format) || !tex->texture.surface.image) {"""]:
    if s.count(a) != 1: sys.exit("patch_gx2_wiiu: no encontre la condicion de subida")
    s = s.replace(a, a.replace("    if ((tex", "    if (ps_tex_used(tex) || (tex", 1))

# Framebuffers de las imagenes aparte en renglones seguidos (GX2_TILE_MODE_LINEAR_ALIGNED) para leerlos directo con el
# CPU (ver ps_gx2_read_fb_rgba8). El interprete pone gPsFbLinearNext al crearlos; el que nace lineal se queda lineal
# aunque cambie de tamano. fb_tiled.txt en la SD: como antes (y en Cemu, que no pasa lo dibujado a la memoria).
a = "static void gfx_gx2_update_framebuffer_parameters(int fb, uint32_t width, uint32_t height, uint32_t msaa_level,"
if s.count(a) != 1: sys.exit("patch_gx2_wiiu: no encontre update_framebuffer_parameters")
s = s.replace(a, """extern "C" int gPsFbLinearNext;
int gPsFbLinearNext = 0;
static std::vector<const void*> sPsFbLinear;
static bool ps_fb_linear(const void* buffer) {
    static int sOff = -1;
    if (sOff < 0) sOff = wiiu_flag("fb_tiled") != 0xFFFFFFFFu;
    if (sOff) return false;
    const bool known = std::find(sPsFbLinear.begin(), sPsFbLinear.end(), buffer) != sPsFbLinear.end();
    if (!known && gPsFbLinearNext) sPsFbLinear.push_back(buffer);
    return known || gPsFbLinearNext;
}
""" + a)
a = "    gfx_gx2_init_framebuffer(buffer, width, height);\n"
if s.count(a) != 1: sys.exit("patch_gx2_wiiu: no encontre init_framebuffer")
s = s.replace(a, a + "    if (ps_fb_linear(buffer)) buffer->color_buffer.surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;\n")
a = "    buffer->texture.surface.tileMode = GX2_TILE_MODE_DEFAULT;"
if s.count(a) != 1: sys.exit("patch_gx2_wiiu: no encontre el tileMode de la textura del framebuffer")
s = s.replace(a, "    buffer->texture.surface.tileMode = buffer->color_buffer.surface.tileMode;")
open(out, 'w').write(s)
