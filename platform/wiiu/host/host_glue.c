/* Wii U: lado del juego de la frontera con el host (host_wiiu.c).
 * El Wii U es PowerPC big-endian de 32 bits, como el N64: el juego, los assets de la ROM y las listas de
 * graficos se usan tal cual, sin convertir. Este archivo ve los tipos de libultra; host_wiiu.c ve los de wut. */
#include "global.h"
#include "os/ps_os.h"
#include "ps_assets.h"

void ps_game_start(const PsHost* host);
void Yay0_Decompress(void* src, void* dst);
int strcmp(const char* a, const char* b);
void* memcpy(void* d, const void* s, unsigned int n);
void* memset(void* d, int c, unsigned int n);

/* ---- servicios de host_wiiu.c ---- */
void wiiu_log(const char* s);
u64 wiiu_time_us(void);
void wiiu_sleep_us(u32 us);
int wiiu_pump(void);
void wiiu_pad(u32 ch, u16* buttons, s8* x, s8* y, int* present);
const u8* wiiu_rom(u32* size);
void wiiu_text_range(u32* start, u32* end);
void wiiu_data_range(u32* start, u32* end);
void* wiiu_alloc(u32 size);
void wiiu_frame(u32 frames, const OSTask* t);
void wiiu_exit(void);
void wiiu_save_load(void* buf, u32 size);
void wiiu_save_store(const void* buf, u32 size);

static const u8* sRom;
static u32 sRomSize;
static u32 sFrames;

static u32 be32(const u8* p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

/* ---- assets: directo de la ROM; los PERS-SZP se descomprimen igual que func_80003890 ---- */
static const void* res_get(const char* path, unsigned int* size) {
    static struct { const char* path; u8* data; u32 size; } cache[1024];
    static int count;
    for (int i = 0; i < count; i++) {
        if (cache[i].path == path || strcmp(cache[i].path, path) == 0) { *size = cache[i].size; return cache[i].data; }
    }
    const PsAssetEntry* e = NULL;
    for (u32 i = 0; i < gPsAssetIndexCount; i++) {
        if (gPsAssetIndex[i].path == path || strcmp(gPsAssetIndex[i].path, path) == 0) { e = &gPsAssetIndex[i]; break; }
    }
    if (!e || !sRom || e->rom >= sRomSize) return NULL;
    const u8* src = sRom + e->rom;
    u8* data;
    u32 n;
    if (e->type == PS_ASSET_PERS_SZP) {
        u32 hsize = be32(src + 8), size2 = be32(src + 16), patches = be32(src + 20);
        u32 size1 = be32(src + hsize + 4);
        n = size2;
        data = wiiu_alloc((size1 > size2 ? size1 : size2) + 16);
        if (!data) return NULL;
        Yay0_Decompress((void*)(src + hsize), data);
        for (u32 i = 0; i < patches; i++) {
            u32 val = be32(src + 24 + i * 8), at = be32(src + 28 + i * 8);
            memcpy(data + at, &val, 4); /* big-endian igual que el N64 */
        }
        if (size2 > size1) memset(data + size1, 0, size2 - size1);
    } else {
        n = e->size;
        data = wiiu_alloc(n);
        if (!data) return NULL;
        memcpy(data, src, n);
    }
    if (count < 1024) { cache[count].path = path; cache[count].data = data; cache[count].size = n; count++; }
    *size = n;
    return data;
}

/* ---- direcciones nativas ----
 * El codigo del Wii U vive en 0x02000000-0x0FFFFFFF: ahi tambien caen las direcciones de segmento del N64.
 * Lo que este dentro del codigo del ejecutable es nativo. Los datos (0x10000000+) nunca se confunden. */
int ps_platform_is_native(u32 a) {
    static u32 lo, hi;
    if (!hi) wiiu_text_range(&lo, &hi);
    return a >= lo && a < hi;
}
void ps_platform_data_range(u32** start, u32** end) {
    u32 a, b;
    wiiu_data_range(&a, &b);
    *start = (u32*)((a + 3) & ~3u);
    *end = (u32*)(b & ~3u);
}
/* La tabla de statics (gen_static_syms.py) trae las direcciones del enlace; el cargador del Wii U puede mover
 * el codigo y los datos: se corrige con la diferencia de cada segmento */
extern const u32 gPsLinkText, gPsLinkData;
extern const struct { unsigned int vram; unsigned int native; } gPsStaticSyms[];
s32 ps_call_fragment_func(void* fn, s32 a0, s32 a1);
u32 ps_platform_reloc(u32 a) {
    if (a == 0) return 0;
    if (a < 0x10000000u) return a + ((u32)ps_call_fragment_func - gPsLinkText);
    return a + ((u32)gPsStaticSyms - gPsLinkData);
}

/* ---- servicios para el juego ---- */
static void h_print(const char* s) { wiiu_log(s); }
static u64 h_time_us(void) { return wiiu_time_us(); }
static void h_sleep_us(u32 us) { wiiu_sleep_us(us); }
static u32 h_rom_read(u32 rom, void* dst, u32 size) {
    if (sRom && rom < sRomSize) {
        if (rom + size > sRomSize) size = sRomSize - rom;
        memcpy(dst, sRom + rom, size);
        return size;
    }
    return 0;
}
extern int sPsFlashDirty;
const u8* ps_flash_data(void);
static int h_pump(void) {
    static int quiet;
    /* la partida se escribe a la SD un rato despues del ultimo cambio (el juego programa muchas paginas seguidas) */
    if (sPsFlashDirty) { sPsFlashDirty = 0; quiet = 30; }
    else if (quiet > 0 && --quiet == 0) wiiu_save_store(ps_flash_data(), 0x20000);
    return wiiu_pump();
}
static void h_read_pad(OSContPad* pads) {
    memset(pads, 0, sizeof(OSContPad) * MAXCONTROLLERS);
    for (int i = 0; i < MAXCONTROLLERS; i++) {
        u16 b = 0; s8 x = 0, y = 0; int present = 0;
        wiiu_pad((u32)i, &b, &x, &y, &present);
        if (!present) { pads[i].errno = CONT_NO_RESPONSE_ERROR; continue; }
        pads[i].button = b;
        pads[i].stick_x = x;
        pads[i].stick_y = y;
    }
}
static void h_gfx_task(OSTask* t) { sFrames++; wiiu_frame(sFrames, t); }
static void h_exit(void) { wiiu_exit(); }

void ps_save_load(void* buf, u32 size) { wiiu_save_load(buf, size); }

/* Un archivo suelto de la ROM de la US (p. ej. un retrato): descomprimido si es PERS-SZP */
static int is_pers_szp(const u8* p) { return p[0] == 'P' && p[1] == 'E' && p[2] == 'R' && p[3] == 'S' && p[4] == '-' && p[5] == 'S' && p[6] == 'Z' && p[7] == 'P'; }
const void* ps_us_res_get(u32 rom, u32 size, u32* outSize) {
    *outSize = 0;
    if (!sRom || rom + size > sRomSize || size < 0x18) return NULL;
    const u8* src = sRom + rom;
    if (!is_pers_szp(src)) { *outSize = size; return src; }
    u32 hsize = be32(src + 8), size2 = be32(src + 16), patches = be32(src + 20);
    u32 size1 = be32(src + hsize + 4);
    u8* data = wiiu_alloc((size1 > size2 ? size1 : size2) + 16);
    if (!data) return NULL;
    Yay0_Decompress((void*)(src + hsize), data);
    for (u32 i = 0; i < patches; i++) { u32 val = be32(src + 24 + i * 8), at = be32(src + 28 + i * 8); memcpy(data + at, &val, 4); }
    if (size2 > size1) memset(data + size1, 0, size2 - size1);
    *outSize = size2;
    return data;
}
u32 ps_us_rom_read(u32 rom, void* dst, u32 size) { return h_rom_read(rom, dst, size); }
/* Sin segunda ROM (japonesa) ni paquete de idioma en el Wii U por ahora */
const void* ps_jp_res_get(u32 rom, u32 size, u32* outSize) { (void)rom; (void)size; *outSize = 0; return NULL; }
u32 ps_jp_rom_read(u32 rom, void* dst, u32 size) { (void)rom; (void)dst; (void)size; return 0; }
u32 ps_lang_read(u32 off, void* dst, u32 size) { (void)off; (void)dst; (void)size; return 0; }

/* Banderas en la SD para prender/apagar cosas sin recompilar (igual que en el 3DS): <nombre>.txt */
u32 wiiu_flag(const char* name);
s32 ps_flag(const char* name, s32 dflt) {
    u32 v = wiiu_flag(name);
    return v == 0xFFFFFFFFu ? dflt : (s32)v;
}
s32 gPsVoicesPeak, gPsVoicesStolen; /* medidor de voces de audio (n_synallocvoice.c) */

/* Audio: salida por AX (host_wiiu.c). Las tareas de audio corren aqui mismo (HLE); la salida que el juego anuncio
 * con ps_audio_next_out (3D140.c) se entrega al terminar su tarea, como el 3DS con su otro nucleo. osAiSetNextBuffer
 * (un cuadro despues) ya no entrega nada. */
void wiiu_audio_push(const void* buf, u32 bytes, u32 freq); /* buf NULL: silencio */
u32 wiiu_audio_pending(void);
static const void* sNextOut;
static u32 sNextOutSize, sNextOutFreq;
void ps_audio_next_out(const void* buf, u32 size, u32 freq) { sNextOut = buf; sNextOutSize = size; if (freq) sNextOutFreq = freq; }
void ps_audio_pad(u32 bytes, u32 freq) { if (bytes) wiiu_audio_push(NULL, bytes, freq); }
u32 ps_audio_inflight(void) { return 0; }
void ps_audio_frame_begin(void) {}
void ps_audio_push(const void* buf, u32 size, u32 freq) { (void)buf; (void)size; (void)freq; }
u32 ps_audio_pending(void) { return wiiu_audio_pending(); }
void ps_audio_push_direct(const void* buf, u32 size, u32 freq) {
    wiiu_audio_push(buf, size, freq);
}
int ps_rsp_hle_task(OSTask* t);
int ps_audio_async_early = 1;
int ps_audio_async_start(OSTask* t) {
    ps_rsp_hle_task(t);
    if (sNextOut && sNextOutSize) wiiu_audio_push(sNextOut, sNextOutSize, sNextOutFreq);
    sNextOut = NULL; sNextOutSize = 0;
    return 1;
}

static const PsHost sHost = { h_print, h_time_us, h_sleep_us, h_rom_read, h_pump, h_read_pad, h_gfx_task, h_exit };

void ps_wiiu_game_main(void) {
    sRom = wiiu_rom(&sRomSize);
    gPsResGet = res_get;
    { extern int gPsAudioEnabled; gPsAudioEnabled = 1; } /* en big-endian las tablas de audio ya son validas */
    wiiu_log("[wiiu] arrancando el juego\n");
    ps_game_start(&sHost);
}
