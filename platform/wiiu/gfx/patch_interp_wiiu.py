#!/usr/bin/env python3
"""Interprete Fast3D de libultraship (utsnik, wiiu-release) para Pokemon Stadium en la Wii U.
- Segmentos: libultraship marca un segmento con el bit 0 (los juegos de PC). Stadium manda direcciones del N64
  (0x0Snnnnnn); en la Wii U todo apuntador nativo esta arriba de 0x10000000, asi que lo de abajo es segmento.
- Pantalla: como en el 3DS, por omision la imagen del juego (4:3) se estira a todo lo ancho; con 4:3 se respeta
  la proporcion. Libultraship escala x por (4/3)/(ancho/alto); aqui el 4/3 es gPsAspectBase (el host lo pone en el
  ancho/alto de la ventana para estirar, o en 4/3).
Uso: patch_interp_wiiu.py <interpreter.cpp> <salida>"""
import sys
src, out = sys.argv[1], sys.argv[2]
s = open(src).read()

def rep(a, b):
    global s
    if s.count(a) != 1:
        sys.exit(f"patch_interp_wiiu: {s.count(a)} veces: {a[:70]!r}")
    s = s.replace(a, b)

rep("""void* Interpreter::SegAddr(uintptr_t w1) {
    // Segmented?
    if (w1 & 1) {""", """void* Interpreter::SegAddr(uintptr_t w1) {
    // Pokemon Stadium: direccion del N64 en un segmento (0x0Snnnnnn); los apuntadores nativos van de 0x10000000 en adelante
    if (w1 != 0 && w1 < 0x10000000u) {
        const uintptr_t base = mSegmentPointers[(w1 >> 24) & 0xF];
        return base ? (void*)(base + (w1 & 0x00FFFFFF)) : (void*)w1;
    }
    // Segmented?
    if (w1 & 1) {""")
# Comandos que van a una imagen fuera de la pantalla: ya los dibujo el RDP por software (host/gfx_soft_wiiu.cpp).
# Se decide al ejecutar (la misma sub-lista puede dibujar en una imagen y luego en la pantalla en el mismo cuadro).
rep("""    int8_t opcode = (int8_t)(cmd->words.w0 >> 24);
    sOpRing[sOpRingPos++ & 15] = (uint8_t)opcode;
""", """    int8_t opcode = (int8_t)(cmd->words.w0 >> 24);
    sOpRing[sOpRingPos++ & 15] = (uint8_t)opcode;
    { // mientras la imagen de color no es la pantalla (ni el z-buffer), no se dibuja: eso ya lo hizo el RDP por software
        const uint8_t op8 = (uint8_t)opcode;
        if (op8 == 0xFF) { // G_SETCIMG
            Interpreter* gi = mInstance.lock().get();
            void* p = gi->SegAddr(cmd->words.w1);
            PsFbEnd(gi); // la imagen aparte anterior (si la dibujaba el GPU) termina aqui
            uint32_t tw, th;
            if (gPsScreenFb != nullptr && p != gPsScreenFb && p != gPsZImg && ps_gfx_fb_target(p, &tw, &th)) {
                PsFbBegin(gi, p, tw, th); // imagen aparte con triangulos: a un framebuffer del GPU
                gPsOffscreen = false;
            } else {
                gPsOffscreen = gPsScreenFb != nullptr && p != gPsScreenFb && p != gPsZImg;
                if (gPsOffscreen) { ++cmd; return; }
            }
        } else if (gPsOffscreen) {
            if (op8 == 0xE4 || op8 == 0xE5) { cmd += 3; return; } // texrect y sus dos G_RDPHALF
            if (op8 == 0xF6 || op8 == 0x05 || op8 == 0x06 || op8 == 0x07) { ++cmd; return; }
        }
    }
""")

PSFB = r"""// ---- G_PS_FB en la Wii U: imagenes aparte con triangulos (retratos 3D de las batallas) ----
// gfx_soft_wiiu.cpp dice cuales reciben triangulos en el cuadro; aqui se dibujan en un framebuffer del GPU del mismo
// tamano y, despues de Run, se copian a la memoria del juego (RGBA16) con ps_fb_readbacks: el juego las usa como
// textura (con un cuadro de retraso, igual que en el 3DS).
extern "C" int ps_gfx_fb_target(const void* p, uint32_t* w, uint32_t* h);
extern "C" void wiiu_log(const char*);
extern "C" uint32_t wiiu_flag(const char* name);
struct PsFbInfo { int fb; uint32_t w, h, sc; };
struct PsFbRead { int fb; uint32_t w, h, sc; void* dst; };
extern "C" int ps_gx2_read_fb_rgba8(int fbId, uint32_t* out, uint32_t w, uint32_t h);
extern "C" int gPsFbLinearNext;
// Framebuffers por tamano, reusados entre cuadros: la k-esima imagen de un tamano en el cuadro usa el k-esimo
// framebuffer de ese tamano (antes uno por direccion: la presentacion del gimnasio usa una direccion nueva por
// modelo y se creaban sin fin)
static std::map<uint64_t, std::vector<int>> sPsFbPool;
static std::map<uint64_t, uint32_t> sPsFbUsed;            // del cuadro
static std::unordered_map<void*, PsFbInfo> sPsFbFrame;    // del cuadro: imagen -> framebuffer
static std::vector<PsFbRead> sPsFbReads;
static void* sPsFbCur;
static PsFbInfo sPsFbCurInfo;
// Imagen en alta resolucion de cada destino (lo ultimo que se leyo): el juego la usa como textura y en vez de su
// copia de 100x84 (o 76x76, 128x96) en la memoria se sube esta, sc veces mas grande. Los modelos se ven nitidos.
struct PsHires { uint32_t w, h, sc, sum; std::vector<uint32_t> px; };
static uint32_t PsSum(const uint8_t* p, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i + 4 <= n; i += 4) h = (h ^ *(const uint32_t*)(p + i)) * 16777619u; return h; }
static std::unordered_map<const uint8_t*, PsHires> sPsHires;
extern "C" float gPsClearRgb[3];
extern "C" float gPsClearA;
// El juego limpia el z-buffer de la imagen pero no su color (en el N64 la imagen se usa con el bit de alfa: lo que no
// toca el modelo queda transparente y se ve el panel azul o verde de atras; el 3DS lo decide por la z). Aqui: al volver
// a la imagen despues de una limpieza de z, el color se limpia con alfa 0.
static bool sPsZCleared;
static bool sPsFbFresh;
// Traza por cuadro de las imagenes aparte ([fb] en el registro, solo cuando cambia la secuencia): B = entra a una
// imagen (direccion baja, tamano, f = primera vez en el cuadro), Z = el juego limpio el z-buffer, F = relleno de toda
// la imagen, r = relleno parcial, t = triangulos dibujados en la imagen, E = sale.
static std::string sPsTr;
static uint32_t sPsTrTris, sPsTrRej0[3];
extern "C" unsigned gPsTrRej[3];
static void PsTr(const char* fmt, ...) {
    if (sPsTr.size() > 900) return;
    char b[64]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    sPsTr += b;
}
static void PsFbNoteZClear() { sPsZCleared = true; PsTr("Z "); }
static void PsFbClearColor(Interpreter* gi, float r, float g, float b) {
    const float r0 = gPsClearRgb[0], g0 = gPsClearRgb[1], b0 = gPsClearRgb[2], a0 = gPsClearA;
    gPsClearRgb[0] = r; gPsClearRgb[1] = g; gPsClearRgb[2] = b; gPsClearA = 0.0f;
    gi->mRapi->ClearFramebuffer(true, false);
    gPsClearRgb[0] = r0; gPsClearRgb[1] = g0; gPsClearRgb[2] = b0; gPsClearA = a0;
}
static void PsFbBegin(Interpreter* gi, void* p, uint32_t w, uint32_t h) {
    RecordPerfFlush(PerfFlushReason::Explicit);
    gi->Flush();
    auto it = sPsFbFrame.find(p);
    if (it == sPsFbFrame.end()) {
        // escala: lo que mide la imagen del juego en la tele (alto de la ventana / alto nativo), de 1 a 4
        uint32_t sc = gi->mNativeDimensions.height ? (gi->mGfxCurrentWindowDimensions.height + gi->mNativeDimensions.height - 1) / gi->mNativeDimensions.height : 1;
        if (sc < 1) sc = 1;
        if (sc > 4) sc = 4;
        { static uint32_t sForce = 0xFFFFFFFEu; if (sForce == 0xFFFFFFFEu) sForce = wiiu_flag("fb_escala"); if (sForce >= 1 && sForce <= 4) sc = sForce; }
        const uint64_t key = ((uint64_t)w << 40) | ((uint64_t)h << 8) | sc;
        auto& pool = sPsFbPool[key];
        uint32_t& used = sPsFbUsed[key];
        if (used >= pool.size()) {
            if (pool.size() >= 32) used = 0; // tope: se reusa el primero (se veria mal, pero no se agota la memoria)
            else {
                gPsFbLinearNext = 1; // lineal: el CPU lo lee directo (patch_gx2_wiiu.py)
                const int fb = gi->CreateFrameBuffer(w * sc, h * sc, w, h, 0);
                gPsFbLinearNext = 0;
                gi->mFrameBuffers[fb] = { w, h, w * sc, h * sc, w, h, true }; // coordenadas del juego, pixeles x sc (resize: el viewport se escala)
                pool.push_back(fb);
            }
        }
        it = sPsFbFrame.emplace(p, PsFbInfo{ pool[used++], w, h, sc }).first;
        sPsFbFresh = true;
    }
    {   // StartFrame regresa los framebuffers sin "resize" a su tamano original al cambiar la resolucion del juego
        FBInfo& fi = gi->mFrameBuffers[it->second.fb];
        const uint32_t W = it->second.w * it->second.sc, H = it->second.h * it->second.sc;
        if (fi.applied_width != W || fi.applied_height != H || !fi.resize) {
            gPsFbLinearNext = 1;
            gi->mRapi->UpdateFramebufferParameters(it->second.fb, W, H, 1, true, true, true, true);
            gPsFbLinearNext = 0;
            fi = { it->second.w, it->second.h, W, H, it->second.w, it->second.h, true };
        }
    }
    gi->SetFrameBuffer(it->second.fb, 1.0f);
    PsTr("B%06X %ux%u%s%s ", (unsigned)((uintptr_t)p & 0xFFFFFF), (unsigned)w, (unsigned)h, sPsFbFresh ? "f" : "", sPsZCleared ? "z" : "");
    sPsTrTris = gPsTrTris; sPsTrRej0[0] = gPsTrRej[0]; sPsTrRej0[1] = gPsTrRej[1]; sPsTrRej0[2] = gPsTrRej[2];
    if (sPsFbFresh) {
        // primera vez de esta imagen en el cuadro: su framebuffer del GPU se comparte con otras imagenes del mismo
        // tamano (o es nuevo y la memoria de video trae basura: ruido alrededor de los modelos de la renta en la
        // consola). En el N64 la imagen empieza en ceros (transparente) y con la z limpia: igual aqui.
        sPsFbFresh = false;
        const float r0 = gPsClearRgb[0], g0 = gPsClearRgb[1], b0 = gPsClearRgb[2], a0 = gPsClearA;
        gPsClearRgb[0] = gPsClearRgb[1] = gPsClearRgb[2] = 0.0f; gPsClearA = 0.0f;
        gi->mRapi->ClearFramebuffer(true, true);
        gPsClearRgb[0] = r0; gPsClearRgb[1] = g0; gPsClearRgb[2] = b0; gPsClearA = a0;
    }
    if (sPsZCleared) { sPsZCleared = false; PsFbClearColor(gi, 0.0f, 0.0f, 0.0f); }
    gi->mActiveFrameBuffer = gi->mFrameBuffers.find(it->second.fb);
    gi->mFbActive = true;
    gi->mRdp->viewport_or_scissor_changed = true;
    gi->mRenderingState.viewport = {};
    gi->mRenderingState.scissor = {};
    sPsFbCur = p;
    sPsFbCurInfo = it->second;
}
extern "C" float gPsClearRgb[3];
extern "C" float gPsClearA;
static bool PsFbFillClear(Interpreter* gi, int32_t ulx, int32_t uly, int32_t lrx, int32_t lry) {
    if (!sPsFbCur || !gi->mFbActive || gi->mRdp->fill_color.a >= 128 || ulx > 0 || uly > 0 ||
        (uint32_t)(lrx >> 2) + 1 < sPsFbCurInfo.w || (uint32_t)(lry >> 2) + 1 < sPsFbCurInfo.h) {
        if (sPsFbCur) PsTr("r%d,%d,%d,%d/%u ", (int)(ulx >> 2), (int)(uly >> 2), (int)(lrx >> 2), (int)(lry >> 2), (unsigned)gi->mRdp->fill_color.a);
        return false;
    }
    PsTr("F%u ", (unsigned)gi->mRdp->fill_color.a);
    RecordPerfFlush(PerfFlushReason::Explicit);
    gi->Flush();
    const float r = gPsClearRgb[0], g = gPsClearRgb[1], b = gPsClearRgb[2], a = gPsClearA;
    gPsClearRgb[0] = gi->mRdp->fill_color.r / 255.0f;
    gPsClearRgb[1] = gi->mRdp->fill_color.g / 255.0f;
    gPsClearRgb[2] = gi->mRdp->fill_color.b / 255.0f;
    gPsClearA = 0.0f;
    gi->mRapi->ClearFramebuffer(true, false);
    gPsClearRgb[0] = r; gPsClearRgb[1] = g; gPsClearRgb[2] = b; gPsClearA = a;
    return true;
}
static void PsFbEnd(Interpreter* gi) {
    if (!sPsFbCur) return;
    RecordPerfFlush(PerfFlushReason::Explicit);
    gi->Flush();
    PsTr("t%u(-%u/%u/%u) E ", (unsigned)(gPsTrTris - sPsTrTris), (unsigned)(gPsTrRej[0] - sPsTrRej0[0]), (unsigned)(gPsTrRej[1] - sPsTrRej0[1]), (unsigned)(gPsTrRej[2] - sPsTrRej0[2]));
    gi->mFbActive = false;
    gi->mActiveFrameBuffer = gi->mFrameBuffers.end();
    gi->mRapi->StartDrawToFramebuffer(gi->mRendersToFb ? gi->mGameFb : 0,
                                      (float)gi->mCurDimensions.height / gi->mNativeDimensions.height);
    gi->mRdp->viewport_or_scissor_changed = true;
    gi->mRenderingState.viewport = {};
    gi->mRenderingState.scissor = {};
    bool dup = false;
    for (auto& r : sPsFbReads) dup |= r.dst == sPsFbCur;
    if (!dup) sPsFbReads.push_back({ sPsFbCurInfo.fb, sPsFbCurInfo.w, sPsFbCurInfo.h, sPsFbCurInfo.sc, sPsFbCur });
    sPsFbCur = nullptr;
}
static void PsFbFinish(Interpreter* gi, const PsFbRead& r) {
    PsHires& hr = sPsHires[(const uint8_t*)r.dst];
    const uint32_t W = r.w * r.sc, H = r.h * r.sc;
    hr.w = r.w; hr.h = r.h; hr.sc = r.sc;
    hr.px.resize((size_t)W * H);
    if (!ps_gx2_read_fb_rgba8(r.fb, hr.px.data(), W, H)) {
        static uint32_t sN; if (sN++ < 40) { char l[112]; snprintf(l, sizeof l, "[fb] no se pudo leer la imagen %08X (framebuffer %d, %ux%u x%u)\n", (unsigned)(uintptr_t)r.dst, r.fb, (unsigned)r.w, (unsigned)r.h, (unsigned)r.sc); wiiu_log(l); }
        sPsHires.erase((const uint8_t*)r.dst); return;
    }
    // copia de su tamano en la memoria del juego (RGBA16 del N64), con el promedio de cada bloque sc x sc
    uint16_t* dst = (uint16_t*)r.dst;
    const uint32_t n = r.sc * r.sc;
    for (uint32_t y = 0; y < r.h; y++) {
        for (uint32_t x = 0; x < r.w; x++) {
            uint32_t R = 0, G = 0, B = 0, A = 0;
            for (uint32_t v = 0; v < r.sc; v++) {
                const uint32_t* row = &hr.px[(size_t)(y * r.sc + v) * W + x * r.sc];
                for (uint32_t u = 0; u < r.sc; u++) {
                    const uint32_t c = row[u];
                    R += c >> 24; G += (c >> 16) & 0xFF; B += (c >> 8) & 0xFF; A += c & 0xFF;
                }
            }
            R /= n; G /= n; B /= n; A /= n;
            // Pokemon de 40x40 de la pantalla de carga del GB Tower: el CPU los copia y solo usa los pixeles con el bit de
            // alfa; el alfa que deja el GPU viene con ruido y con el umbral quedaban puntos sueltos. Su fondo empieza en
            // ceros: lo que tiene color se dibujo. (En los demas retratos el fondo no es cero: ahi se queda el umbral.)
            const bool opaco = (r.w == 40 && r.h == 40) ? (A >= 0x80 || (R | G | B) >= 8) : A >= 0x80;
            dst[(size_t)y * r.w + x] = (uint16_t)(((R >> 3) << 11) | ((G >> 3) << 6) | ((B >> 3) << 1) | (opaco ? 1 : 0));
        }
    }
    {   // volcar_fb.txt en la SD: cada 8a lectura (o cada N, con N en el archivo; hasta 40) se guarda lo que leyo del GPU y la copia RGBA16 en fbNN.raw
        static int sOn = -1; static uint32_t sN, sK, sPer; static void* sChk;
        if (sOn <= 0 && sChk != r.dst) { sChk = r.dst; // se revisa con cada imagen nueva: se puede poner el archivo con el juego andando
 const uint32_t v = wiiu_flag("volcar_fb"); sOn = v != 0xFFFFFFFFu; sPer = (v && v != 0xFFFFFFFFu) ? v : 8; sN = 0; } // el numero del archivo: cada cuantas
        // numero de 1000 en adelante: 1000 + ancho = solo las imagenes de ese ancho, todas (1128: las de 128x96 del VS)
        const bool sel = sPer >= 1000 ? r.w == sPer - 1000 : (sN++ % sPer) == 0;
        if (sOn && !(r.w == 40 && r.h == 40) && sK < 40 && sel) {
            char path[96]; snprintf(path, sizeof path, "fs:/vol/external01/wiiu/apps/pokestadium/fb%02u.raw", (unsigned)sK++);
            if (FILE* f = fopen(path, "wb")) {
                const uint32_t hdr[4] = { r.w, r.h, r.sc, (uint32_t)(uintptr_t)r.dst };
                fwrite(hdr, 4, 4, f);
                fwrite(hr.px.data(), 4, (size_t)W * H, f);
                fwrite(r.dst, 2, (size_t)r.w * r.h, f);
                fclose(f);
            }
            char l[96]; snprintf(l, sizeof l, "[fb] volcado %u: %ux%u x%u en %08X\n", (unsigned)(sK - 1), (unsigned)r.w, (unsigned)r.h, (unsigned)r.sc, (unsigned)(uintptr_t)r.dst);
            wiiu_log(l);
        }
    }
    const uint32_t prev = hr.sum;
    hr.sum = PsSum((const uint8_t*)r.dst, (size_t)r.w * r.h * 2);
    if (hr.sum != prev) {
        // el contenido cambio: fuera del cache de texturas todo lo que se cargo de esta imagen (tambien los
        // pedazos que empiezan mas adentro). El muestreo del host no lo veia cuando cambia solo el centro y se
        // quedaba el modelo anterior (en renta, al pasar de un Pokemon a otro)
        const uint8_t* lo = (const uint8_t*)r.dst;
        const uint8_t* hi = lo + (size_t)r.w * r.h * 2;
        auto& tc = gi->mTextureCache;
        for (auto it = tc.map.begin(); it != tc.map.end();) {
            if (it->first.texture_addr >= lo && it->first.texture_addr < hi) {
                tc.lru.erase(it->second.lru_location);
                tc.free_texture_ids.push_back(it->second.texture_id);
                it = tc.map.erase(it);
            } else {
                ++it;
            }
        }
    }
}
extern "C" void ps_fb_readbacks(void) {
    {
        static std::string sPrev;
        static uint32_t sLines, sSame;
        std::string sig; // sin el numero de triangulos: solo cambia la secuencia
        for (size_t i = 0; i < sPsTr.size(); i++) { sig += sPsTr[i]; if (sPsTr[i] == 't') { while (i + 1 < sPsTr.size() && sPsTr[i + 1] != ' ') i++; } }
        if (sig != sPrev) {
            if (sLines < 600) {
                char h[48]; snprintf(h, sizeof h, "[fb] (la anterior x%u) ", (unsigned)sSame + 1);
                std::string l = std::string(h) + sPsTr + "\n";
                wiiu_log(l.c_str());
                sLines++;
            }
            sPrev = sig; sSame = 0;
        } else {
            sSame++;
        }
        sPsTr.clear();
    }
    sPsFbUsed.clear();
    sPsFbFrame.clear();
    Interpreter* gi = mInstance.lock().get();
    // Lectura directa (como estaba): la copia asincrona congelaba la consola al entrar a la renta. Se queda asi hasta
    // encontrar por que con el registro.
    for (auto& r : sPsFbReads) PsFbFinish(gi, r);
    { extern uint32_t gPsFbReadN; gPsFbReadN += (uint32_t)sPsFbReads.size(); }
    sPsFbReads.clear();
    if (sPsHires.size() > 64) sPsHires.clear();
}
// Textura RGBA16 que sale de una imagen que dibujo el GPU: se sube el pedazo en alta resolucion
static bool PsHiresImport(Interpreter* gi, int tile) {
    static int sOff = -1;
    if (sOff < 0) sOff = wiiu_flag("sin_hires") != 0xFFFFFFFFu; // SD:/wiiu/apps/pokestadium/sin_hires.txt
    if (sOff || sPsHires.empty()) return false;
    auto& tt = gi->mRdp->texture_tile[tile];
    if (tt.fmt != G_IM_FMT_RGBA || tt.siz != G_IM_SIZ_16b) return false;
    auto& lt = gi->mRdp->loaded_texture[tt.tmem_index];
    const uint8_t* a = lt.addr;
    if (!a) return false;
    for (auto& [p, hr] : sPsHires) {
        const size_t bytes = (size_t)hr.w * hr.h * 2;
        if (a < p || a >= p + bytes) continue;
        // la memoria ya es de otra cosa (el juego la reuso): sin alta resolucion
        if (PsSum(p, bytes) != hr.sum) {
            static uint32_t sN; if (sN++ < 40) { char l[96]; snprintf(l, sizeof l, "[fb] la memoria de la imagen %08X cambio: sin alta resolucion\n", (unsigned)(uintptr_t)p); wiiu_log(l); }
            sPsHires.erase(p); return false;
        }
        const uint32_t widthBytes = GetEffectiveLineSize(lt.line_size_bytes, lt.full_image_line_size_bytes, lt.size_bytes, tt.line_size_bytes);
        if (widthBytes < 2) return false;
        const uint32_t cols = widthBytes / 2, rows = lt.size_bytes / widthBytes;
        const size_t off = (size_t)(a - p);
        const uint32_t y0 = (uint32_t)(off / (hr.w * 2)), x0 = (uint32_t)((off % (hr.w * 2)) / 2);
        if (!cols || !rows || y0 >= hr.h) return false;
        const uint32_t sc = hr.sc, W = cols * sc, H = rows * sc, srcW = hr.w * sc, srcH = hr.h * sc;
        static std::vector<uint8_t> buf;
        buf.resize((size_t)W * H * 4);
        for (uint32_t y = 0; y < H; y++) {
            const uint32_t sy = y0 * sc + y;
            for (uint32_t x = 0; x < W; x++) {
                const uint32_t sx = x0 * sc + x;
                uint32_t c = (sy < srcH && sx < srcW) ? hr.px[(size_t)sy * srcW + sx] : 0;
                uint8_t* d = &buf[((size_t)y * W + x) * 4];
                d[0] = c >> 24; d[1] = (c >> 16) & 0xFF; d[2] = (c >> 8) & 0xFF;
                d[3] = (c & 0xFF) >= 0x80 ? 0xFF : 0; // como el bit de alfa del RGBA16
            }
        }
        gi->mRapi->UploadTexture(buf.data(), W, H);
        return true;
    }
    return false;
}
// ---- Fondos JPEG en alta resolucion ----
// El juego decodifica cada fondo (JPEG de 320x240) a RGBA16 en bloques de 16x16 (0x200 bytes cada uno, 20 por renglon)
// y lo dibuja bloque por bloque (func_8001D924). Si el paquete trae su version HD (content/hd/<suma del JPEG>.jpg, del
// doble al cuadruple de tamano; va dentro del .wuhb, no en la SD), cada bloque se sube en alta resolucion. Un bloque
// que el juego cambio despues de decodificarlo (la pantalla del Game Boy del mapa, el atardecer) se dibuja como siempre.
struct PsHdBg { const uint8_t* p; uint32_t sc, bw, bh; std::vector<uint32_t> blk; std::vector<uint8_t> px; };
static std::vector<PsHdBg> sPsHdBg;
extern "C" uint32_t wiiu_flag(const char* name);
extern "C" unsigned char* stbi_load_from_memory(const unsigned char* buffer, int len, int* x, int* y, int* comp, int req_comp); // gb_saves.inc
extern "C" void stbi_image_free(void* p);
extern "C" void ps_hd_jpeg(const uint8_t* jpeg, const uint8_t* out, int w, int h) {
    static int sOff = -1;
    if (sOff < 0) sOff = wiiu_flag("sin_fondos_hd") != 0xFFFFFFFFu; // SD:/wiiu/apps/pokestadium/sin_fondos_hd.txt
    if (!jpeg || !out || w <= 0 || h <= 0 || (w & 15) || (h & 15)) return;
    const size_t bytes = (size_t)w * h * 2;
    // esa memoria ya es de otra imagen
    for (size_t i = 0; i < sPsHdBg.size();) {
        const size_t n = (size_t)sPsHdBg[i].bw * sPsHdBg[i].bh * 0x200;
        if (out < sPsHdBg[i].p + n && sPsHdBg[i].p < out + bytes) sPsHdBg.erase(sPsHdBg.begin() + i); else i++;
    }
    if (sOff) return;
    // la suma es de todo el JPEG (los mapas solo difieren en un pedazo): de FFD8 al FFD9 que cierra los datos
    size_t len = 2;
    while (len < 0x2000 && jpeg[len] == 0xFF && jpeg[len + 1] != 0xDA) len += 2 + ((size_t)jpeg[len + 2] << 8 | jpeg[len + 3]);
    if (jpeg[0] != 0xFF || jpeg[1] != 0xD8 || len >= 0x2000 || jpeg[len] != 0xFF) return;
    len += 2 + ((size_t)jpeg[len + 2] << 8 | jpeg[len + 3]);
    while (len < 0x40000 && !(jpeg[len] == 0xFF && jpeg[len + 1] == 0xD9)) len++;
    if (len >= 0x40000) return;
    len += 2;
    uint32_t sum = 2166136261u;
    for (size_t i = 0; i < len; i++) sum = (sum ^ jpeg[i]) * 16777619u;
    char path[128], l[160];
    snprintf(path, sizeof path, "fs:/vol/content/hd/%08X.jpg", (unsigned)sum);
    FILE* f = fopen(path, "rb");
    if (!f) {
        static uint32_t sN; if (sN++ < 60) { snprintf(l, sizeof l, "[hd] fondo %08X (%dx%d): el paquete no trae su version HD\n", (unsigned)sum, w, h); wiiu_log(l); }
        return;
    }
    fseek(f, 0, SEEK_END);
    const long fs = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> file(fs > 0 && fs < 0x400000 ? (size_t)fs : 0);
    const bool got = !file.empty() && fread(file.data(), 1, file.size(), f) == file.size();
    fclose(f);
    int W = 0, H = 0, comp = 0;
    uint8_t* img = got ? stbi_load_from_memory(file.data(), (int)file.size(), &W, &H, &comp, 3) : nullptr;
    const uint32_t sc = img && W > 0 ? (uint32_t)W / (uint32_t)w : 0;
    if (!img || sc < 2 || sc > 4 || (uint32_t)W != (uint32_t)w * sc || (uint32_t)H != (uint32_t)h * sc) {
        snprintf(l, sizeof l, "[hd] fondo %08X: su version HD no sirve (%ld bytes, %dx%d)\n", (unsigned)sum, fs, W, H); wiiu_log(l);
        if (img) stbi_image_free(img);
        return;
    }
    PsHdBg e;
    e.px.assign(img, img + (size_t)W * H * 3);
    stbi_image_free(img);
    e.p = out; e.sc = sc; e.bw = (uint32_t)w / 16; e.bh = (uint32_t)h / 16;
    e.blk.resize((size_t)e.bw * e.bh);
    for (size_t b = 0; b < e.blk.size(); b++) e.blk[b] = PsSum(out + b * 0x200, 0x200);
    if (sPsHdBg.size() >= 4) sPsHdBg.erase(sPsHdBg.begin()); // (el mapa usa dos a la vez)
    sPsHdBg.push_back(std::move(e));
    static uint32_t sM; if (sM++ < 60) { snprintf(l, sizeof l, "[hd] fondo %08X: en alta resolucion (%ux%u, x%u)\n", (unsigned)sum, (unsigned)W, (unsigned)H, (unsigned)sc); wiiu_log(l); }
}
static bool PsHdBgImport(Interpreter* gi, int tile) {
    if (sPsHdBg.empty()) return false;
    auto& tt = gi->mRdp->texture_tile[tile];
    if (tt.fmt != G_IM_FMT_RGBA || tt.siz != G_IM_SIZ_16b) return false;
    auto& lt = gi->mRdp->loaded_texture[tt.tmem_index];
    const uint8_t* a = lt.addr;
    if (!a) return false;
    for (auto& e : sPsHdBg) {
        const size_t bytes = (size_t)e.bw * e.bh * 0x200;
        if (a < e.p || a >= e.p + bytes) continue;
        const size_t off = (size_t)(a - e.p), b = off / 0x200;
        const uint32_t widthBytes = GetEffectiveLineSize(lt.line_size_bytes, lt.full_image_line_size_bytes, lt.size_bytes, tt.line_size_bytes);
        if ((off & 0x1FF) || lt.size_bytes != 0x200) { // solo el bloque completo de 16x16
            static uint32_t sN; if (sN++ < 10) { char l[128]; snprintf(l, sizeof l, "[hd] bloque que no es de 16x16 (desde %u, %u bytes, renglon de %u): sin alta resolucion\n", (unsigned)(off & 0x1FF), (unsigned)lt.size_bytes, (unsigned)widthBytes); wiiu_log(l); }
            return false;
        }
        if (PsSum(a, 0x200) != e.blk[b]) return false; // el juego cambio ese bloque: se dibuja lo que hay en memoria
        { static uint32_t sUp; if (sUp++ == 0) { char l[96]; snprintf(l, sizeof l, "[hd] primer bloque subido en alta resolucion (renglon de %u bytes)\n", (unsigned)widthBytes); wiiu_log(l); } }
        const uint32_t sc = e.sc, N = 16 * sc, stride = e.bw * N * 3;
        const uint8_t* src = e.px.data() + (size_t)(b / e.bw) * N * stride + (size_t)(b % e.bw) * N * 3;
        static std::vector<uint8_t> buf;
        buf.resize((size_t)N * N * 4);
        for (uint32_t y = 0; y < N; y++) {
            const uint8_t* s3 = src + (size_t)y * stride;
            uint8_t* d = &buf[(size_t)y * N * 4];
            for (uint32_t x = 0; x < N; x++, s3 += 3, d += 4) { d[0] = s3[0]; d[1] = s3[1]; d[2] = s3[2]; d[3] = 0xFF; }
        }
        gi->mRapi->UploadTexture(buf.data(), N, N);
        return true;
    }
    return false;
}
"""
rep("static void gfx_step() {", 'extern "C" void* gPsScreenFb;\nextern "C" void* gPsZImg;\nextern "C" bool gPsOffscreen;\n' + PSFB + 'static void gfx_step() {')
# al terminar la display list, una imagen aparte que siga activa se cierra (y se lee) antes del Flush final
rep("""        gfx_step();
    }

    RecordPerfFlush(PerfFlushReason::Explicit);
    Flush();
    mGfxFrameBuffer = 0;""", """        gfx_step();
    }
    PsFbEnd(this);

    RecordPerfFlush(PerfFlushReason::Explicit);
    Flush();
    mGfxFrameBuffer = 0;""")
n = s.count("(4.0f / 3.0f) /")
if n != 4:
    sys.exit(f"patch_interp_wiiu: esperaba 4 correcciones de aspecto, hay {n}")
s = s.replace("(4.0f / 3.0f) /", "gPsAspectBase /")
rep("namespace Fast {", 'extern "C" float gPsAspectBase;\nnamespace Fast {')
# IA4/IA8/IA16/I4/I8: ancho por la linea realmente cargada (como RGBA y CI y el LUS del 3DS). Con LOADTILE de un
# ancho que no es multiplo de 8 bytes (PRESS START: IA8 de 100) el renglon del G_SETTILE trae relleno (104) y la
# textura salia corrida en diagonal
_LT = "mRdp->loaded_texture[mRdp->texture_tile[tile].tmem_index]"
# Solo cuando la linea del tile es la cargada redondeada a 8 bytes: con LOADBLOCK (4b cargado como 16b) la linea
# "cargada" no sirve y los textos de 4 bits salian como barras grises
_EFF = f"PsTileLine(mRdp->texture_tile[tile].line_size_bytes, {_LT}.line_size_bytes)"
rep("void Interpreter::ImportTextureIA4(int tile", "static inline uint32_t PsTileLine(uint32_t tileLine, uint32_t loadedLine) {\n    return (loadedLine != 0 && loadedLine < tileLine && tileLine - loadedLine < 8) ? loadedLine : tileLine;\n}\n\nvoid Interpreter::ImportTextureIA4(int tile")
for fn in ("IA4", "IA8", "IA16", "I4", "I8"):
    a = s.index(f"void Interpreter::ImportTexture{fn}(int tile")
    b = s.index("\nvoid Interpreter::", a + 10)
    body = s[a:b]
    n = body.count("mRdp->texture_tile[tile].line_size_bytes")
    if n != 2:
        sys.exit(f"patch_interp_wiiu: ImportTexture{fn}: {n} usos de la linea del tile")
    s = s[:a] + body.replace("mRdp->texture_tile[tile].line_size_bytes", _EFF) + s[b:]

# IA4/IA8 con LOADTILE de un pedazo de una imagen mas ancha (renglones de la imagen completa): se juntan los renglones
# del pedazo. Antes era un SUPPORT_CHECK (assert): la consola se quedaba congelada al entrar a la batalla del
# gimnasio (presentacion de los entrenadores)
_chk = "    SUPPORT_CHECK(fullImageLineSizeBytes == lineSizeBytes);\n"
if s.count(_chk) != 2:
    sys.exit(f"patch_interp_wiiu: esperaba 2 SUPPORT_CHECK de renglones, hay {s.count(_chk)}")
s = s.replace(_chk, """    if (fullImageLineSizeBytes != lineSizeBytes && lineSizeBytes != 0 && fullImageLineSizeBytes > lineSizeBytes) {
        static std::vector<uint8_t> sPsRows;
        const uint32_t rows = sizeBytes / lineSizeBytes;
        sPsRows.resize((size_t)rows * lineSizeBytes);
        for (uint32_t r = 0; r < rows; r++) {
            memcpy(sPsRows.data() + (size_t)r * lineSizeBytes, addr + (size_t)r * fullImageLineSizeBytes, lineSizeBytes);
        }
        addr = sPsRows.data();
        sizeBytes = rows * lineSizeBytes;
        fullImageLineSizeBytes = lineSizeBytes;
    }
""")
rep("void Interpreter::ImportTexture(int i, int tile, bool importReplacement) {", "static bool PsHiresImport(Interpreter* gi, int tile);\nstatic bool PsHdBgImport(Interpreter* gi, int tile);\nvoid Interpreter::ImportTexture(int i, int tile, bool importReplacement) {")
rep("""    if (TextureCacheLookup(i, key)) {
        return;
    }

    const uint32_t compressedFlags""", """    if (TextureCacheLookup(i, key)) {
        return;
    }
    if (PsHiresImport(this, tile)) {
        return; // imagen que dibujo el GPU (retrato 3D): en alta resolucion
    }
    if (PsHdBgImport(this, tile)) {
        return; // bloque de un fondo JPEG que tiene version HD en la SD
    }

    const uint32_t compressedFlags""")

# Imagen aparte en el GPU: el juego la llena con un color de alfa 0 (fondo transparente) antes del modelo; en la
# pantalla se ve el panel de atras (azul del jugador, verde del rival). El relleno del interprete escribia alfa 1
# (fondo negro): se limpia el framebuffer con ese color y alfa 0; lo que dibuja el modelo queda con alfa 1.
rep("""void Interpreter::GfxDpFillRectangle(int32_t ulx, int32_t uly, int32_t lrx, int32_t lry) {
    if (mRdp->color_image_address == mRdp->z_buf_address) {
        // Don't clear Z buffer here since we already did it with glClear
        return;
    }""", """static bool PsFbFillClear(Interpreter* gi, int32_t ulx, int32_t uly, int32_t lrx, int32_t lry);
static void PsFbNoteZClear();
void Interpreter::GfxDpFillRectangle(int32_t ulx, int32_t uly, int32_t lrx, int32_t lry) {
    if (mRdp->color_image_address == mRdp->z_buf_address) {
        PsFbNoteZClear();
        // Don't clear Z buffer here since we already did it with glClear
        return;
    }
    if (PsFbFillClear(this, ulx, uly, lrx, lry)) {
        return;
    }""")

# Tinte parejo con el color de niebla (G_RM_FOG_PRIM_A), como el 3DS (patch_interp_fog.py): el N64 mezcla hacia el
# color de niebla con el alfa de cada vertice (niebla de distancia, G_BL_A_SHADE) o con el ALFA del registro de niebla,
# igual para todo el modelo (G_BL_A_FOG). Stadium usa el segundo para el destello blanco del Pokemon al salir de la
# Pokebola y al debilitarse (y el color de los estados): el alfa de niebla baja de 255 a 0 y el modelo pasa de blanco
# a su textura. El interprete usaba siempre el alfa del vertice (255): el Pokemon se quedaba blanco todo el tiempo que
# el juego dejaba ese modo puesto, aunque el alfa de niebla ya fuera 0.
rep("""            *out++ = byte_to_unit[v_arr[i]->color.a]; // fog factor (not alpha)""",
    """            *out++ = byte_to_unit[((mRdp->other_mode_l >> 26) & 3) == G_BL_A_FOG ? mRdp->fog_color.a : v_arr[i]->color.a]; // fog factor (not alpha)""")
# Sin el salto de sub-listas fuera de la vista (gWiiU.SubDlCull del fork de la Wii U): guarda la esfera de cada
# sub-lista por su direccion y solo la olvida cuando cambia el paquete de recursos. Stadium carga cada Pokemon en
# memoria del pool que se reusa: la lista de un Pokemon nuevo quedaba con la esfera del anterior y se saltaban
# pedazos enteros del modelo (retratos de la renta con huecos al girar, modelos del VS incompletos o sin dibujar).
rep("""GetInteger("gWiiU.SubDlCull", 1);""", """GetInteger("gWiiU.SubDlCull", 0);""")
# traza [fb]: triangulos que no se dibujan (fuera de la vista / vertices viejos / caras de atras)
rep("""        // The whole triangle lies outside the visible area
        return;""", """        // The whole triangle lies outside the visible area
        gPsTrRej[0]++;
        return;""")
rep("""        ++sPerfStaleTris;""", """        ++sPerfStaleTris;
        gPsTrRej[1]++;""")
rep("""        if (cull_type == cull_front) {
            if (cross <= 0) {
                return;
            }
        } else if (cull_type == cull_back) {
            if (cross >= 0) {
                return;
            }""", """        if (cull_type == cull_front) {
            if (cross <= 0) {
                gPsTrRej[2]++;
                return;
            }
        } else if (cull_type == cull_back) {
            if (cross >= 0) {
                gPsTrRej[2]++;
                return;
            }""")
rep("""    if (++mBufVboNumTris == MAX_TRI_BUFFER) {""", """    gPsTrTris++;
    if (++mBufVboNumTris == MAX_TRI_BUFFER) {""")
s = 'extern "C" { unsigned gPsTrTris; unsigned gPsTrRej[3]; }\n#include <cstdarg>\n' + s
open(out, 'w').write(s)
