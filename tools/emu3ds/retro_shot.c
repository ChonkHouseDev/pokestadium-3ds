/* Mini frontend libretro para ver el .3dsx como en la consola (Azahar, dibujado por software).
 * Guarda capturas (PPM) en los cuadros pedidos y presiona botones por guion.
 *
 * Uso: retro_shot core.so juego.3dsx dir_sistema dir_salida cuadros max [boton@cuadro ...]
 *   cuadros: lista separada por comas (cuadros de la consola, 60 por segundo)
 *   boton: S=START A B X Y L R U D l(izq) r(der) s(SELECT); se mantiene 6 cuadros */
#include <dlfcn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libretro.h"

static const char* sSysDir;
static const char* sOutDir;
static const char* sShots;
static unsigned sFrame;
static enum retro_pixel_format sFmt = RETRO_PIXEL_FORMAT_0RGB1555;
static struct { unsigned id, frame; } sScript[4096];
static int sScriptN;

static int want_shot(unsigned f) {
    const char* p = sShots;
    while (p && *p) {
        if ((unsigned)atoi(p) == f) return 1;
        p = strchr(p, ',');
        if (p) p++;
    }
    return 0;
}

static void log_cb(enum retro_log_level level, const char* fmt, ...) {
    if (level < RETRO_LOG_WARN && !getenv("RS_VERBOSE")) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

static bool env_cb(unsigned cmd, void* data) {
    switch (cmd) {
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback*)data)->log = log_cb; return true;
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: sFmt = *(enum retro_pixel_format*)data; return true;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char**)data = sSysDir; return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            struct retro_variable* v = data;
            /* opciones extra: RS_OPTS="clave=valor;clave=valor" */
            const char* o = getenv("RS_OPTS");
            static char val[128];
            while (o && *o) {
                const char* eq = strchr(o, '=');
                const char* end = strchr(o, ';');
                if (!end) end = o + strlen(o);
                if (eq && eq < end && (size_t)(eq - o) == strlen(v->key) && !strncmp(o, v->key, eq - o)) {
                    size_t n = end - eq - 1; if (n > 127) n = 127;
                    memcpy(val, eq + 1, n); val[n] = 0; v->value = val; return true;
                }
                o = *end ? end + 1 : end;
            }
            if (!strcmp(v->key, "citra_graphics_api")) { v->value = "Software"; return true; }
            if (!strcmp(v->key, "citra_is_new_3ds")) { v->value = "disabled"; return true; } /* Old 3DS como la de Miguel */
            if (!strcmp(v->key, "citra_layout_option")) { v->value = "default"; return true; }
            v->value = NULL;
            return false;
        }
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool*)data = false; return true;
        case RETRO_ENVIRONMENT_GET_JIT_CAPABLE: *(bool*)data = true; return true;
        case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *(unsigned*)data = 0; return true;
        case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER: return false;
        case RETRO_ENVIRONMENT_SET_HW_RENDER: return false;
        default: return false;
    }
}

static void video_cb(const void* data, unsigned w, unsigned h, size_t pitch) {
    if (!data || !want_shot(sFrame)) return;
    char path[512];
    snprintf(path, sizeof path, "%s/shot_%05u.ppm", sOutDir, sFrame);
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%u %u\n255\n", w, h);
    for (unsigned y = 0; y < h; y++) {
        const uint8_t* row = (const uint8_t*)data + y * pitch;
        for (unsigned x = 0; x < w; x++) {
            uint8_t rgb[3];
            if (sFmt == RETRO_PIXEL_FORMAT_XRGB8888) {
                uint32_t p = ((const uint32_t*)row)[x];
                rgb[0] = p >> 16; rgb[1] = p >> 8; rgb[2] = p;
            } else {
                uint16_t p = ((const uint16_t*)row)[x];
                if (sFmt == RETRO_PIXEL_FORMAT_RGB565) { rgb[0] = (p >> 11) << 3; rgb[1] = ((p >> 5) & 63) << 2; rgb[2] = (p & 31) << 3; }
                else { rgb[0] = ((p >> 10) & 31) << 3; rgb[1] = ((p >> 5) & 31) << 3; rgb[2] = (p & 31) << 3; }
            }
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
    fprintf(stderr, "[captura] %s (%ux%u)\n", path, w, h);
}
// RS_WAV=archivo: guarda el sonido crudo (s16 estereo) y, en archivo.idx, cuantos cuadros de sonido iban al
// terminar cada cuadro de video (para ubicar un momento del juego en el sonido)
static FILE* sWav;
static unsigned long sWavFrames;
static void audio_cb(int16_t l, int16_t r) { if (sWav) { int16_t v[2] = { l, r }; fwrite(v, 2, 2, sWav); sWavFrames++; } }
static size_t audio_batch_cb(const int16_t* d, size_t n) { if (sWav) { fwrite(d, 4, n, sWav); sWavFrames += n; } return n; }
static void input_poll_cb(void) {}
static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id);
static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (port) return 0;
    if (device == RETRO_DEVICE_ANALOG) {
        /* 1..4 = stick derecho izq/arriba/der/abajo (botones C en parallel-n64); 5..8 = stick izquierdo igual */
        int v = 0;
        for (int i = 0; i < sScriptN; i++) {
            unsigned b = sScript[i].id;
            if (b < 1000 || sFrame < sScript[i].frame || sFrame >= sScript[i].frame + 6) continue;
            unsigned k = b - 1000, st = k >= 4 ? RETRO_DEVICE_INDEX_ANALOG_LEFT : RETRO_DEVICE_INDEX_ANALOG_RIGHT;
            k &= 3;
            if (index != st) continue;
            if (id == RETRO_DEVICE_ID_ANALOG_X && (k == 0 || k == 2)) v = k == 0 ? -0x7FFF : 0x7FFF;
            if (id == RETRO_DEVICE_ID_ANALOG_Y && (k == 1 || k == 3)) v = k == 1 ? -0x7FFF : 0x7FFF;
        }
        return v;
    }
    if (device != RETRO_DEVICE_JOYPAD || index) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) {
        int16_t m = 0;
        for (unsigned b = 0; b < 16; b++) if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, b)) m |= 1 << b;
        return m;
    }
    for (int i = 0; i < sScriptN; i++)
        if (sScript[i].id == id && sFrame >= sScript[i].frame && sFrame < sScript[i].frame + 6) return 1;
    return 0;
}

static unsigned button_id(char c) {
    switch (c) {
        case 'S': return RETRO_DEVICE_ID_JOYPAD_START; case 's': return RETRO_DEVICE_ID_JOYPAD_SELECT;
        case 'A': return RETRO_DEVICE_ID_JOYPAD_A; case 'B': return RETRO_DEVICE_ID_JOYPAD_B;
        case 'X': return RETRO_DEVICE_ID_JOYPAD_X; case 'Y': return RETRO_DEVICE_ID_JOYPAD_Y;
        case 'L': return RETRO_DEVICE_ID_JOYPAD_L; case 'R': return RETRO_DEVICE_ID_JOYPAD_R;
        case 'U': return RETRO_DEVICE_ID_JOYPAD_UP; case 'D': return RETRO_DEVICE_ID_JOYPAD_DOWN;
        case 'l': return RETRO_DEVICE_ID_JOYPAD_LEFT; case 'r': return RETRO_DEVICE_ID_JOYPAD_RIGHT;
        case 'z': return RETRO_DEVICE_ID_JOYPAD_L2; case 'Z': return RETRO_DEVICE_ID_JOYPAD_R2;
        case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8': return 1000 + (c - '1');
    }
    return 999;
}

#define SYM(name) name##_t name = (name##_t)dlsym(h, #name); if (!name) { fprintf(stderr, "falta %s\n", #name); return 1; }
typedef void (*retro_set_environment_t)(retro_environment_t);
typedef void (*retro_set_video_refresh_t)(retro_video_refresh_t);
typedef void (*retro_set_audio_sample_t)(retro_audio_sample_t);
typedef void (*retro_set_audio_sample_batch_t)(retro_audio_sample_batch_t);
typedef void (*retro_set_input_poll_t)(retro_input_poll_t);
typedef void (*retro_set_input_state_t)(retro_input_state_t);
typedef void (*retro_init_t)(void);
typedef bool (*retro_load_game_t)(const struct retro_game_info*);
typedef void (*retro_run_t)(void);
typedef void (*retro_unload_game_t)(void);
typedef void (*retro_deinit_t)(void);

int main(int argc, char** argv) {
    if (argc < 7) { fprintf(stderr, "uso: %s core.so juego.3dsx dir_sistema dir_salida cuadros max [boton@cuadro ...]\n", argv[0]); return 1; }
    sSysDir = argv[3]; sOutDir = argv[4]; sShots = argv[5];
    unsigned maxFrames = (unsigned)atoi(argv[6]);
    for (int i = 7; i < argc && sScriptN < 4096; i++) {
        char* at = strchr(argv[i], '@');
        if (!at) continue;
        sScript[sScriptN].id = button_id(argv[i][0]);
        sScript[sScriptN].frame = (unsigned)atoi(at + 1);
        sScriptN++;
    }
    void* h = dlopen(argv[1], RTLD_NOW);
    if (!h) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    SYM(retro_set_environment) SYM(retro_set_video_refresh) SYM(retro_set_audio_sample) SYM(retro_set_audio_sample_batch)
    SYM(retro_set_input_poll) SYM(retro_set_input_state) SYM(retro_init) SYM(retro_load_game) SYM(retro_run)
    retro_set_environment(env_cb);
    retro_set_video_refresh(video_cb);
    retro_set_audio_sample(audio_cb);
    retro_set_audio_sample_batch(audio_batch_cb);
    retro_set_input_poll(input_poll_cb);
    retro_set_input_state(input_state_cb);
    retro_init();
    struct retro_game_info gi = { argv[2], NULL, 0, NULL };
    if (!retro_load_game(&gi)) { fprintf(stderr, "no cargo el juego\n"); return 1; }
    if (getenv("RS_CHEATS")) { // codigos tipo GameShark separados por ';' (cada uno "XXXXXXXX YYYY")
        typedef void (*retro_cheat_set_t)(unsigned, bool, const char*);
        retro_cheat_set_t cs = (retro_cheat_set_t)dlsym(h, "retro_cheat_set");
        char buf[4096]; strncpy(buf, getenv("RS_CHEATS"), sizeof buf - 1); buf[sizeof buf - 1] = 0;
        unsigned n = 0;
        for (char* t = strtok(buf, ";"); t && cs; t = strtok(NULL, ";")) { cs(n++, true, t); fprintf(stderr, "[truco] %s\n", t); }
    }
    FILE* idx = NULL;
    if (getenv("RS_WAV")) {
        char ip[1024];
        sWav = fopen(getenv("RS_WAV"), "wb");
        snprintf(ip, sizeof ip, "%s.idx", getenv("RS_WAV"));
        idx = fopen(ip, "w");
    }
    for (sFrame = 0; sFrame < maxFrames; sFrame++) {
        retro_run();
        if (idx) fprintf(idx, "%u %lu\n", sFrame, sWavFrames);
        if ((sFrame % 300) == 0) fprintf(stderr, "[cuadro %u]\n", sFrame);
    }
    if (sWav) fclose(sWav);
    if (idx) fclose(idx);
    return 0;
}
