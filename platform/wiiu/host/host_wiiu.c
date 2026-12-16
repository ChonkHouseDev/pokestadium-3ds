/* Host del Wii U (Aroma, wut): arranque, ROM, controles, partida, excepciones y pantalla.
 * Fase 1: el juego corre completo y la pantalla muestra el registro (tele y GamePad). Los graficos (Fast3D + GX2)
 * y el audio entran en las siguientes fases.
 *
 * Archivos (SD): sd:/wiiu/apps/pokestadium/
 *   baserom.z64   tu ROM (US 1.0). Tambien se acepta dentro del .wuhb (content/baserom.z64), .n64 o .v64
 *   save.fla      partida del juego (flash de 128 KB) */
#include <coreinit/dynload.h>
#include <coreinit/exception.h>
#include <coreinit/context.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <coreinit/memory.h>
#include <vpad/input.h>
#include <padscore/kpad.h>
#include <padscore/wpad.h>
#include <whb/proc.h>
#include <proc_ui/procui.h>
#include <whb/log.h>
#include <whb/log_console.h>
#include <whb/log_cafe.h>
#include <malloc.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DIR_SD "fs:/vol/external01/wiiu/apps/pokestadium/"

void ps_wiiu_game_main(void);
int ps_is_pool_code(uint32_t pc);
void ps_ppc_mips_shim(void);
void ps_wiiu_text_begin(void);
void ps_wiiu_text_end(void);
extern const uint32_t gPsWiiuDataBegin[], gPsWiiuDataEnd[];

static uint8_t* sRom;
static uint32_t sRomSize;
static OSTime sStart;
static int sQuit;
void wiiu_quit(void);

/* ---------------- registro ---------------- */
static int sGfx; /* 1: GX2 dibuja el juego; la consola de WHB ya no existe */
int wiiu_screen_43;
static int sCon; /* 1: la consola de WHB (OSScreen) esta activa; con GX2 nunca se inicia */
static void con_draw(void) { if (sCon) WHBLogConsoleDraw(); }
/* registro tambien en la SD (log.txt): con GX2 la consola ya no se ve en la consola real */
/* se abre y se cierra en cada renglon: si la consola se apaga con POWER el
   tamano del archivo en la FAT ya quedo escrito (con fflush quedaba en 0 bytes) */
static int sLogOn;
static void file_log(const char* msg) {
    if (!sLogOn) return;
    FILE* f = fopen(DIR_SD "log.txt", "a");
    if (!f) return;
    fputs(msg, f);
    fputc('\n', f);
    fclose(f);
}
static char sLine[256];
static int sLineLen;
void wiiu_log(const char* s) {
    /* el juego manda pedazos; la consola de WHB escribe por renglon */
    for (; *s; s++) {
        if (*s == '\n' || sLineLen >= (int)sizeof(sLine) - 1) {
            sLine[sLineLen] = 0;
            WHBLogPrint(sLine);
            con_draw(); /* sin GX2: se dibuja cada renglon para ver hasta donde llega el juego */
            sLineLen = 0;
            if (*s == '\n') continue;
        }
        sLine[sLineLen++] = *s;
    }
}

/* ---------------- tiempo ---------------- */
uint64_t wiiu_time_us(void) { return OSTicksToMicroseconds(OSGetSystemTime() - sStart); }
void wiiu_sleep_us(uint32_t us) { OSSleepTicks(OSMicrosecondsToTicks(us)); }

/* ---------------- memoria y rangos del ejecutable ---------------- */
void* wiiu_alloc(uint32_t size) { return memalign(16, size); }
void wiiu_text_range(uint32_t* start, uint32_t* end) {
    *start = (uint32_t)ps_wiiu_text_begin;
    *end = (uint32_t)ps_wiiu_text_end;
}
void wiiu_data_range(uint32_t* start, uint32_t* end) {
    *start = (uint32_t)gPsWiiuDataBegin;
    *end = (uint32_t)gPsWiiuDataEnd;
}

/* ---------------- ROM ---------------- */
static int load_file(const char* path, uint8_t** data, uint32_t* size) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* p = memalign(64, (size_t)n);
    if (!p) { fclose(f); return 0; }
    size_t got = fread(p, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) { free(p); return 0; }
    *data = p;
    *size = (uint32_t)n;
    return 1;
}
static void rom_fix_order(void) {
    if (sRomSize < 4) return;
    uint32_t w = ((uint32_t)sRom[0] << 24) | ((uint32_t)sRom[1] << 16) | ((uint32_t)sRom[2] << 8) | sRom[3];
    if (w == 0x37804012u) { /* .v64: pares de bytes invertidos */
        for (uint32_t i = 0; i + 1 < sRomSize; i += 2) { uint8_t t = sRom[i]; sRom[i] = sRom[i + 1]; sRom[i + 1] = t; }
        WHBLogPrint("ROM .v64: convertida");
    } else if (w == 0x40123780u) { /* .n64: palabras invertidas */
        for (uint32_t i = 0; i + 3 < sRomSize; i += 4) {
            uint8_t a = sRom[i], b = sRom[i + 1];
            sRom[i] = sRom[i + 3]; sRom[i + 1] = sRom[i + 2]; sRom[i + 2] = b; sRom[i + 3] = a;
        }
        WHBLogPrint("ROM .n64: convertida");
    }
}
static int rom_load(void) {
    static const char* const kPaths[] = {
        "fs:/vol/content/baserom.z64", DIR_SD "baserom.z64", DIR_SD "baserom.n64", DIR_SD "baserom.v64",
    };
    for (unsigned i = 0; i < sizeof kPaths / sizeof kPaths[0]; i++) {
        if (load_file(kPaths[i], &sRom, &sRomSize)) {
            WHBLogPrintf("ROM: %s (%u bytes)", kPaths[i], (unsigned)sRomSize);
            rom_fix_order();
            return 1;
        }
    }
    return 0;
}
const uint8_t* wiiu_rom(uint32_t* size) { *size = sRomSize; return sRom; }

/* ---------------- partida ---------------- */
void wiiu_save_load(void* buf, uint32_t size) {
    FILE* f = fopen(DIR_SD "save.fla", "rb");
    if (!f) return;
    fread(buf, 1, size, f);
    fclose(f);
}
void wiiu_save_store(const void* buf, uint32_t size) {
    FILE* f = fopen(DIR_SD "save.fla", "wb");
    if (!f) { WHBLogPrint("[save] no pude escribir save.fla"); return; }
    fwrite(buf, 1, size, f);
    fclose(f);
    /* cuando se guardo (la pantalla Link lo muestra al comparar con la otra consola) */
    FILE* t = fopen(DIR_SD "partida_fecha.txt", "wb");
    if (t) { fprintf(t, "%lu\n", (unsigned long)time(NULL)); fclose(t); }
    WHBLogPrint("[save] partida guardada");
}

/* ---------------- banderas: <nombre>.txt en la SD; numero, 1 si vacio, ~0 si no existe ---------------- */
uint32_t wiiu_flag(const char* name) {
    char path[160];
    snprintf(path, sizeof path, DIR_SD "%s.txt", name);
    FILE* f = fopen(path, "rb");
    if (!f) return 0xFFFFFFFFu;
    char b[32] = { 0 };
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    if (n == 0) return 1;
    return (uint32_t)strtoul(b, NULL, 0);
}

/* ---------------- batalla por Link (port/ps_linkbat.c), prueba con archivo ----------------
 * batalla_grabar.txt: la batalla se graba en batalla.rec; batalla_seguir.txt: se repite batalla.rec en la pantalla
 * de titulo (lo mismo que hara un 3DS invitado, para comprobar que sale igual) */
static int sLbMode = -1; /* del archivo de prueba: 0 no, 1 grabar, 2 seguir */
static FILE* sLbOut;
static uint8_t* sLbIn;
static uint32_t sLbInSize, sLbInPos;
/* con un 3DS invitado (gb_link.inc): la batalla se le manda por la red */
int ps_link_lb_guests(void);
void ps_link_lb_write(const void* p, uint32_t n);
int ps_link_lb_turn(uint32_t n);
void ps_link_lb_wait(void);
int ps_lb_host_mode(void) {
    if (sLbMode < 0) sLbMode = wiiu_flag("batalla_grabar") != 0xFFFFFFFFu ? 1 : wiiu_flag("batalla_seguir") != 0xFFFFFFFFu ? 2 : 0;
    if (sLbMode) return sLbMode;
    return ps_link_lb_guests() > 0 ? 1 : 0;
}
void ps_lb_host_write(const void* p, uint32_t n) {
    if (sLbMode != 1) { ps_link_lb_write(p, n); return; }
    if (!sLbOut) sLbOut = fopen(DIR_SD "batalla.rec", n == 12 && ((const uint8_t*)p)[0] == 'S' ? "wb" : "ab");
    if (!sLbOut) return;
    fwrite(p, 1, n, sLbOut);
    if (n == 12 && ((const uint8_t*)p)[0] == 'T') { fclose(sLbOut); sLbOut = fopen(DIR_SD "batalla.rec", "ab"); }
    if (n == 12 && ((const uint8_t*)p)[0] == 'E') { fclose(sLbOut); sLbOut = NULL; WHBLogPrint("[linkbat] batalla.rec guardado"); }
}
uint32_t ps_lb_host_read(void* p, uint32_t n) {
    if (sLbMode != 2) return 0;
    if (!sLbIn) {
        static int tried;
        if (tried) return 0;
        tried = 1;
        FILE* f = fopen(DIR_SD "batalla.rec", "rb");
        if (!f) return 0;
        fseek(f, 0, SEEK_END); sLbInSize = (uint32_t)ftell(f); fseek(f, 0, SEEK_SET);
        sLbIn = malloc(sLbInSize ? sLbInSize : 1);
        if (fread(sLbIn, 1, sLbInSize, f) != sLbInSize) sLbInSize = 0;
        fclose(f);
        WHBLogPrintf("[linkbat] batalla.rec: %u bytes", (unsigned)sLbInSize);
    }
    if (n > sLbInSize - sLbInPos) n = sLbInSize - sLbInPos;
    memcpy(p, sLbIn + sLbInPos, n);
    sLbInPos += n;
    return n;
}
int ps_lb_host_turn(uint32_t n) { return sLbMode ? 1 : ps_link_lb_turn(n); }
void ps_lb_host_wait(void) {
    if (sLbMode) { OSSleepTicks(OSMillisecondsToTicks(4)); return; }
    ps_link_lb_wait();
}

/* ---------------- controles ---------------- */
extern int gPsCpuFb; /* el GB Tower esta corriendo (port/ps_gbtower.c) */
/* N64: A B Z START, cruceta, L R, botones C; GamePad: A B, ZL o Y = Z, + = START, L R, stick derecho = C */
enum {
    N64_A = 0x8000, N64_B = 0x4000, N64_Z = 0x2000, N64_START = 0x1000, N64_UP = 0x0800, N64_DOWN = 0x0400,
    N64_LEFT = 0x0200, N64_RIGHT = 0x0100, N64_L = 0x0020, N64_R = 0x0010, N64_CU = 0x0008, N64_CD = 0x0004,
    N64_CL = 0x0002, N64_CR = 0x0001,
};
static VPADStatus sVpad;
static int sVpadOk, sVpadFresh;
/* GamePad para la pantalla de abajo (gamepad/gb_wiiu.cpp): botones con los bits del 3DS y el tacto en 320x240 */
volatile uint32_t gPsDrcHeld, gPsDrcDown;
volatile uint16_t gPsDrcTx, gPsDrcTy;
static uint32_t drc_keys(uint32_t v) {
    uint32_t k = 0;
    if (v & VPAD_BUTTON_A) k |= 1u << 0;
    if (v & VPAD_BUTTON_B) k |= 1u << 1;
    if (v & VPAD_BUTTON_MINUS) k |= 1u << 2;
    if (v & VPAD_BUTTON_PLUS) k |= 1u << 3;
    if (v & VPAD_BUTTON_RIGHT) k |= 1u << 4;
    if (v & VPAD_BUTTON_LEFT) k |= 1u << 5;
    if (v & VPAD_BUTTON_UP) k |= 1u << 6;
    if (v & VPAD_BUTTON_DOWN) k |= 1u << 7;
    if (v & VPAD_BUTTON_R) k |= 1u << 8;
    if (v & VPAD_BUTTON_L) k |= 1u << 9;
    if (v & VPAD_BUTTON_X) k |= 1u << 10;
    if (v & VPAD_BUTTON_Y) k |= 1u << 11;
    if (v & VPAD_BUTTON_ZL) k |= 1u << 14;
    if (v & VPAD_BUTTON_ZR) k |= 1u << 15;
    return k;
}
static void vpad_poll(void) {
    VPADReadError err;
    sVpadFresh = 0;
    if (VPADRead(VPAD_CHAN_0, &sVpad, 1, &err) == 1 && err == VPAD_READ_SUCCESS) {
        sVpadOk = 1;
        sVpadFresh = 1;
        static int sWasTouch;
        uint32_t held = drc_keys(sVpad.hold), down = drc_keys(sVpad.trigger);
        if (sVpad.tpNormal.touched && sVpad.tpNormal.validity == VPAD_VALID) {
            VPADTouchData cal;
            VPADGetTPCalibratedPoint(VPAD_CHAN_0, &cal, &sVpad.tpNormal);
            int x = cal.x * 320 / 1280, y = cal.y * 240 / 720; /* el GamePad muestra los 320x240 estirados */
            if (x < 0) x = 0; if (x > 319) x = 319; if (y < 0) y = 0; if (y > 239) y = 239;
            gPsDrcTx = (uint16_t)x; gPsDrcTy = (uint16_t)y;
            { static int n; if (!sWasTouch && n < 8) { n++; WHBLogPrintf("[gamepad] toque %d,%d -> %d,%d", (int)cal.x, (int)cal.y, x, y); } }
            held |= 1u << 20;
            if (!sWasTouch) down |= 1u << 20;
            sWasTouch = 1;
        } else sWasTouch = 0;
        gPsDrcHeld = held; gPsDrcDown = down;
    }
}
void ps_drc_scan(void) { vpad_poll(); }
void ps_gb_frame(void);
uint16_t ps_gb_buttons(void);
/* ---------------- jugadores ----------------
 * Hasta 4: el GamePad y los Pro Controller o Wiimote con Classic Controller (KPAD). Cada control toma el primer
 * numero de jugador libre cuando aparece (el GamePad se lee primero: al arrancar es el jugador 1) y lo suelta cuando
 * deja de responder 1 s. Un jugador con un control sin pantalla ve sus menus de batalla en la tele (gPsBatMenuShow);
 * el del GamePad los tiene en el GamePad. */
enum { DEV_NONE = -1, DEV_GAMEPAD = 0, DEV_GUEST = 10 }; /* 1..4: KPAD canal 0..3; 10: 3DS invitado (gb_link.inc) */
static uint16_t sGuestB[4];
static int8_t sGuestX[4], sGuestY[4];
static uint16_t sGuestQ[4][16]; /* cambios de botones del invitado por aplicar (wiiu_guest_input) */
static uint8_t sGuestQn[4], sGuestReads[4];
static int sSlotDev[4] = { DEV_NONE, DEV_NONE, DEV_NONE, DEV_NONE };
static int sDevAge[5]; /* cuadros sin respuesta */
static KPADStatus sKpad[4];
static int sKpadInit;
static int slot_of(int dev) { for (int i = 0; i < 4; i++) if (sSlotDev[i] == dev) return i; return -1; }
static void dev_seen(int dev) {
    sDevAge[dev] = 0;
    if (slot_of(dev) >= 0) return;
    for (int i = 0; i < 4; i++) if (sSlotDev[i] == DEV_NONE) {
        sSlotDev[i] = dev;
        WHBLogPrintf("[jugadores] %s es el jugador %d", dev == DEV_GAMEPAD ? "GamePad" : "control", i + 1);
        return;
    }
}
static void dev_age(int dev) {
    if (++sDevAge[dev] < 60) return;
    const int s = slot_of(dev);
    if (s >= 0) { sSlotDev[s] = DEV_NONE; WHBLogPrintf("[jugadores] jugador %d se desconecto", s + 1); }
}
extern uint32_t gPsBatMenuShow;
static void players_poll(void) {
    if (!sKpadInit) { KPADInit(); WPADEnableURCC(TRUE); sKpadInit = 1; }
    static int sNoPad = -1; /* (pruebas en el emulador) sin_gamepad.txt: como si no hubiera GamePad */
    if (sNoPad < 0) sNoPad = wiiu_flag("sin_gamepad") != 0xFFFFFFFFu;
    if (sVpadFresh && !sNoPad) dev_seen(DEV_GAMEPAD); else dev_age(DEV_GAMEPAD);
    for (int c = 0; c < 4; c++) {
        KPADError e = KPAD_ERROR_OK;
        KPADStatus st;
        const int n = KPADReadEx((KPADChan)c, &st, 1, &e);
        if (n > 0 && e == KPAD_ERROR_OK && (st.extensionType == WPAD_EXT_PRO_CONTROLLER || st.extensionType == WPAD_EXT_CLASSIC ||
                                            st.extensionType == WPAD_EXT_MPLUS_CLASSIC)) { sKpad[c] = st; dev_seen(1 + c); }
        else if (e != KPAD_ERROR_OK || n == 0) dev_age(1 + c);
    }
    /* menus en la tele: lado 0 = jugadores 1 y 3, lado 1 = jugadores 2 y 4; se muestran si alguno de ese lado usa un
       control sin pantalla, o si no hay nadie (contra la CPU: como el N64) */
    uint32_t m = 0;
    for (int side = 0; side < 2; side++) {
        const int a = sSlotDev[side], b = sSlotDev[side + 2];
        const int none = a == DEV_NONE && b == DEV_NONE;
        const int na = a >= 1 && a <= 4, nb = b >= 1 && b <= 4; /* control sin pantalla (Pro Controller, Classic) */
        if (none || na || nb) m |= 1u << side;
    }
    { extern bool gPsOneScreen; if (gPsOneScreen) m = 3; } /* una pantalla: los menus en la tele para todos */
    gPsBatMenuShow = m;
}
static uint16_t kpad_buttons(const KPADStatus* st, int8_t* x, int8_t* y) {
    /* Pro Controller y Classic Controller tienen los mismos bits */
    const uint32_t h = st->extensionType == WPAD_EXT_PRO_CONTROLLER ? st->pro.hold : st->classic.hold;
    const KPADVec2D ls = st->extensionType == WPAD_EXT_PRO_CONTROLLER ? st->pro.leftStick : st->classic.leftStick;
    const KPADVec2D rs = st->extensionType == WPAD_EXT_PRO_CONTROLLER ? st->pro.rightStick : st->classic.rightStick;
    uint16_t b = 0;
    if (h & WPAD_PRO_BUTTON_A) b |= N64_A;
    if (h & WPAD_PRO_BUTTON_B) b |= N64_B;
    if (h & (WPAD_PRO_TRIGGER_ZL | WPAD_PRO_BUTTON_Y)) b |= N64_Z;
    if (h & WPAD_PRO_BUTTON_PLUS) b |= N64_START;
    if ((h & WPAD_PRO_BUTTON_MINUS) && gPsCpuFb) b |= N64_CU; /* GB Tower: - abre su menu (en el N64, C arriba) */
    if (h & WPAD_PRO_BUTTON_UP) b |= N64_UP;
    if (h & WPAD_PRO_BUTTON_DOWN) b |= N64_DOWN;
    if (h & WPAD_PRO_BUTTON_LEFT) b |= N64_LEFT;
    if (h & WPAD_PRO_BUTTON_RIGHT) b |= N64_RIGHT;
    if (h & WPAD_PRO_TRIGGER_L) b |= N64_L;
    if (h & (WPAD_PRO_TRIGGER_R | WPAD_PRO_TRIGGER_ZR)) b |= N64_R;
    if (h & WPAD_PRO_BUTTON_X) b |= N64_CU; /* como el GamePad: X tambien es C arriba */
    if (rs.y > 0.5f) b |= N64_CU;
    if (rs.y < -0.5f) b |= N64_CD;
    if (rs.x < -0.5f) b |= N64_CL;
    if (rs.x > 0.5f) b |= N64_CR;
    *x = (int8_t)(ls.x * 80.0f);
    *y = (int8_t)(ls.y * 80.0f);
    return b;
}
/* 3DS invitado (gb_link.inc): toma el primer jugador libre; sus botones llegan por la red */
int wiiu_guest_join(void) {
    for (int i = 0; i < 4; i++) if (sSlotDev[i] == DEV_NONE) {
        sSlotDev[i] = DEV_GUEST; sGuestB[i] = 0; sGuestX[i] = sGuestY[i] = 0; sGuestQn[i] = 0; sGuestReads[i] = 3;
        WHBLogPrintf("[jugadores] 3DS invitado es el jugador %d", i + 1);
        return i;
    }
    return -1;
}
/* Los botones del invitado llegan como cambios. Si dos llegan juntos (la red los junto), el juego igual ve cada uno:
   se guardan en fila y cada estado dura al menos 3 lecturas del control antes de pasar al siguiente (lo mismo que dura
   un toque del GamePad). Sin fila pendiente, el cambio entra en la lectura que sigue. */
void wiiu_guest_input(int slot, uint16_t b, int8_t x, int8_t y) {
    if (slot < 0 || slot >= 4 || sSlotDev[slot] != DEV_GUEST) return;
    sGuestX[slot] = x; sGuestY[slot] = y;
    if (sGuestQn[slot] < 16) sGuestQ[slot][sGuestQn[slot]++] = b;
    else sGuestQ[slot][15] = b;
}
static uint16_t guest_buttons(int ch) {
    if (sGuestQn[ch] && sGuestReads[ch] >= 3) {
        sGuestB[ch] = sGuestQ[ch][0];
        sGuestQn[ch]--;
        memmove(&sGuestQ[ch][0], &sGuestQ[ch][1], sizeof sGuestQ[ch][0] * sGuestQn[ch]);
        sGuestReads[ch] = 0;
    }
    if (sGuestReads[ch] < 255) sGuestReads[ch]++;
    return sGuestB[ch];
}
void wiiu_guest_leave(int slot) { if (slot >= 0 && slot < 4 && sSlotDev[slot] == DEV_GUEST) { sSlotDev[slot] = DEV_NONE; WHBLogPrintf("[jugadores] el 3DS invitado (jugador %d) se fue", slot + 1); } }
int ps_pad_present(int ch) { return ch >= 0 && ch < 4 && sSlotDev[ch] != DEV_NONE; }
/* Un aviso en la tele (gb_link.inc: un invitado se fue a media batalla) se contesta con el control de cualquier jugador
   de la Wii U. Mientras esta puesto, esos botones no le llegan al juego; al quitarse, tampoco hasta que se sueltan
   (el A que contesto el aviso no elige un ataque). */
static volatile int sPadCapture;
static uint16_t sCapB[4];
static uint8_t sCapHold[4];
void wiiu_pad_capture(int on) { sPadCapture = on; }
uint16_t wiiu_pad_captured(void) { return (uint16_t)(sCapB[0] | sCapB[1] | sCapB[2] | sCapB[3]); }
static void wiiu_pad_dev(uint32_t ch, uint16_t* buttons, int8_t* x, int8_t* y, int* present);
void wiiu_pad(uint32_t ch, uint16_t* buttons, int8_t* x, int8_t* y, int* present) {
    wiiu_pad_dev(ch, buttons, x, y, present);
    if (ch >= 4) return;
    const int dev = sSlotDev[ch];
    if (dev == DEV_NONE || dev == DEV_GUEST) { sCapB[ch] = 0; sCapHold[ch] = 0; return; }
    if (sPadCapture) { sCapB[ch] = *buttons; sCapHold[ch] = 1; *buttons = 0; *x = 0; *y = 0; return; }
    sCapB[ch] = 0;
    if (sCapHold[ch]) { if (*buttons) { *buttons = 0; *x = 0; *y = 0; } else sCapHold[ch] = 0; }
}
static void wiiu_pad_dev(uint32_t ch, uint16_t* buttons, int8_t* x, int8_t* y, int* present) {
    *buttons = 0; *x = 0; *y = 0; *present = 0;
    if (ch >= 4) return;
    const int dev = sSlotDev[ch];
    if (dev == DEV_NONE) { *present = ch == 0; return; } /* el control 1 siempre existe (como en el N64) */
    *present = 1;
    if (dev == DEV_GUEST) { *buttons = guest_buttons((int)ch); *x = sGuestX[ch]; *y = sGuestY[ch]; return; }
    if (dev != DEV_GAMEPAD) { *buttons = kpad_buttons(&sKpad[dev - 1], x, y); return; }
    if (!sVpadOk) return;
    const uint32_t h = sVpad.hold;
    uint16_t b = 0;
    if (h & VPAD_BUTTON_A) b |= N64_A;
    if (h & VPAD_BUTTON_B) b |= N64_B;
    if (h & (VPAD_BUTTON_ZL | VPAD_BUTTON_Y)) b |= N64_Z;
    if (h & VPAD_BUTTON_PLUS) b |= N64_START;
    if ((h & VPAD_BUTTON_MINUS) && gPsCpuFb) b |= N64_CU; /* GB Tower: - abre su menu (en el N64, C arriba) */
    if (h & VPAD_BUTTON_UP) b |= N64_UP;
    if (h & VPAD_BUTTON_DOWN) b |= N64_DOWN;
    if (h & VPAD_BUTTON_LEFT) b |= N64_LEFT;
    if (h & VPAD_BUTTON_RIGHT) b |= N64_RIGHT;
    if (h & VPAD_BUTTON_L) b |= N64_L;
    if (h & (VPAD_BUTTON_R | VPAD_BUTTON_ZR)) b |= N64_R;
    if (sVpad.rightStick.y > 0.5f) b |= N64_CU;
    if (sVpad.rightStick.y < -0.5f) b |= N64_CD;
    if (sVpad.rightStick.x < -0.5f) b |= N64_CL;
    if (sVpad.rightStick.x > 0.5f) b |= N64_CR;
    if (sGfx) b |= ps_gb_buttons(); /* lo tocado en el GamePad: batalla y eleccion de Pokemon */
    *buttons = b;
    *x = (int8_t)(sVpad.leftStick.x * 80.0f);
    *y = (int8_t)(sVpad.leftStick.y * 80.0f);
}

/* ---------------- cuadros y ciclo ---------------- */
static uint32_t sFrames, sLastDraw;
int wiiu_gfx_foreground(void);
void wiiu_gfx_clear_next(void);
/* con GX2 manda el backend (sus callbacks de ProcUI sueltan y recuperan la memoria de video) */
static int wiiu_foreground(void) { return sGfx ? wiiu_gfx_foreground() : ProcUIInForeground(); }
int wiiu_pump(void) {
    static uint64_t lastBeat;
    const uint64_t now = wiiu_time_us();
    if (now - lastBeat >= 2000000u) { /* latido: confirma que el juego sigue vivo aunque no lleguen cuadros */
        lastBeat = now;
        WHBLogPrintf("[wiiu] vivo: %u cuadros, %u s", (unsigned)sFrames, (unsigned)(now / 1000000u));
        con_draw();
    }
    vpad_poll();
    players_poll();
    if (sGfx) ps_gb_frame(); /* GamePad: tablero de batalla, eleccion, pantalla libre; partidas de Game Boy */
    if (!WHBProcIsRunning()) wiiu_quit();
    /* HOME: el sistema toma la pantalla. Mientras no la regrese no se puede dibujar (GX2 y la consola ya no son
       nuestros) y el juego se queda en pausa aqui; si eligen cerrar el programa, se sale. */
    if (!wiiu_foreground()) {
        WHBLogPrint("[wiiu] en segundo plano (HOME): pausa");
        while (!wiiu_foreground()) {
            OSSleepTicks(OSMillisecondsToTicks(16));
            if (!WHBProcIsRunning()) wiiu_quit();
        }
        WHBLogPrint("[wiiu] de vuelta");
        if (sGfx) wiiu_gfx_clear_next();
    }
    return 1;
}
void wiiu_gfx_init(void);
void wiiu_gfx_frame(void* dl);
void wiiu_frame(uint32_t frames, const void* task) {
    sFrames = frames;
    if (sGfx && task) wiiu_gfx_frame((void*)(uintptr_t)*(const uint32_t*)((const uint8_t*)task + 48)); /* OSTask.t.data_ptr */
    if (frames - sLastDraw >= 60) {
        sLastDraw = frames;
        WHBLogPrintf("[wiiu] %u cuadros, %u s", (unsigned)frames, (unsigned)(wiiu_time_us() / 1000000u));
        if (frames % 600 < 60) { void wiiu_audio_log(void); wiiu_audio_log(); }
    }
    con_draw();
}
static void shutdown_all(void) {
    if (sCon) WHBLogConsoleFree();
    WHBProcShutdown();
}
void wiiu_gfx_shutdown(void);
void ps_gb_exit(void);
void wiiu_quit(void) {
    WHBLogPrint("[wiiu] saliendo");
    if (sGfx) ps_gb_exit(); /* partidas de Game Boy sin guardar */
    if (sGfx) wiiu_gfx_shutdown(); /* incluye WHBProcShutdown */
    else shutdown_all();
    WHBLogPrint("[wiiu] exit(0)");
    sLogOn = 0;
    exit(0);
}
void wiiu_exit(void) { wiiu_quit(); }

/* ---------------- excepciones ----------------
 * ISI: el juego llamo a codigo MIPS dentro de un asset del pool (no ejecutable) -> se interpreta (ps_mips_stub.c).
 * DSI: lectura o escritura en la RAM baja del N64 (NULL, 0x800000XX): en el N64 no truena; se lee 0 y se ignora. */
static BOOL on_isi(OSContext* c) {
    if (ps_is_pool_code(c->srr0)) {
        c->gpr[11] = c->srr0;
        c->srr0 = (uint32_t)ps_ppc_mips_shim; /* regresa con blr al llamador (lr intacto) */
        return TRUE;
    }
    return FALSE;
}
static BOOL on_dsi(OSContext* c) {
    const uint32_t fa = c->dar;
    if (!(fa < 0x10000u || (fa >= 0x80000000u && fa < 0x80800000u))) return FALSE;
    const uint32_t ins = *(const uint32_t*)c->srr0;
    const uint32_t op = ins >> 26, rd = (ins >> 21) & 31, ra = (ins >> 16) & 31;
    int load = 0, fload = 0, store = 0, update = 0;
    switch (op) {
        case 32: case 34: case 40: case 42: load = 1; break;             /* lwz lbz lhz lha */
        case 33: case 35: case 41: case 43: load = 1; update = 1; break; /* con actualizacion */
        case 36: case 38: case 44: store = 1; break;                     /* stw stb sth */
        case 37: case 39: case 45: store = 1; update = 1; break;
        case 48: case 50: fload = 1; break;                              /* lfs lfd */
        case 49: case 51: fload = 1; update = 1; break;
        case 52: case 54: store = 1; break;                              /* stfs stfd */
        case 53: case 55: store = 1; update = 1; break;
        case 31: {                                                       /* formas indexadas */
            const uint32_t xo = (ins >> 1) & 0x3FF;
            switch (xo) {
                case 23: case 87: case 279: case 343: load = 1; break;    /* lwzx lbzx lhzx lhax */
                case 55: case 119: case 311: case 375: load = 1; update = 1; break;
                case 151: case 215: case 407: store = 1; break;           /* stwx stbx sthx */
                case 183: case 247: case 439: store = 1; update = 1; break;
                case 535: case 599: fload = 1; break;                     /* lfsx lfdx */
                case 663: case 727: store = 1; break;                     /* stfsx stfdx */
                default: return FALSE;
            }
            break;
        }
        default: return FALSE;
    }
    static int warned;
    if (warned < 8) { warned++; const uint32_t* sp = (const uint32_t*)c->gpr[1];
        uint32_t r1 = 0, r2 = 0; /* quien llamo: dos marcos hacia atras en la pila */
        if ((uint32_t)sp >= 0x10000000u && (uint32_t)sp < 0x50000000u) {
            const uint32_t* f1 = (const uint32_t*)sp[0];
            if ((uint32_t)f1 >= 0x10000000u && (uint32_t)f1 < 0x50000000u) { r1 = f1[1]; const uint32_t* f2 = (const uint32_t*)f1[0];
                if ((uint32_t)f2 >= 0x10000000u && (uint32_t)f2 < 0x50000000u) r2 = f2[1]; }
        }
        WHBLogPrintf("[lowram] %s en %08X (pc %08X lr %08X, %08X, %08X)", store ? "escritura" : "lectura", fa, c->srr0, c->lr, r1, r2); }
    if (load) c->gpr[rd] = 0;
    if (fload) c->fpr[rd] = 0.0;
    if (update && ra) c->gpr[ra] = fa;
    c->srr0 += 4;
    return TRUE;
}
static BOOL on_program(OSContext* c) {
    WHBLogPrintf("[crash] programa: pc %08X lr %08X", c->srr0, c->lr);
    return FALSE;
}

void ps_gb_boot(void);
void wiiu_audio_init(void);
extern bool gPsAspect43_3DS;
void wiiu_gfx_set_43(int on);
int main(int argc, char** argv) {
    (void)argc; (void)argv;
    WHBProcInit();
    /* SD:/wiiu/apps/pokestadium/sin_graficos.txt: como la fase 1, solo la consola */
    const int gfx = wiiu_flag("sin_graficos") == 0xFFFFFFFFu;
    if (!gfx) { WHBLogConsoleInit(); sCon = 1; }
    WHBLogCafeInit(); /* tambien a OSReport: lo ve el registro de Cemu */
    { FILE* f = fopen(DIR_SD "log.txt", "w"); if (f) { fclose(f); sLogOn = 1; WHBAddLogHandler(file_log); } }
    sStart = OSGetSystemTime();
    WHBLogPrint("Pokemon Stadium - Wii U");
    con_draw();
    if (!rom_load()) {
        if (!sCon) { WHBLogConsoleInit(); sCon = 1; }
        WHBLogPrint("No encontre la ROM. Ponla en SD:/wiiu/apps/pokestadium/baserom.z64");
        while (WHBProcIsRunning()) { WHBLogConsoleDraw(); OSSleepTicks(OSMillisecondsToTicks(100)); }
        shutdown_all();
        return 0;
    }
    OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_THREAD, OS_EXCEPTION_TYPE_ISI, on_isi);
    OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_THREAD, OS_EXCEPTION_TYPE_DSI, on_dsi);
    OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_THREAD, OS_EXCEPTION_TYPE_PROGRAM, on_program);
    WHBLogPrintf("[wiiu] codigo %08X-%08X datos %08X-%08X", (unsigned)ps_wiiu_text_begin, (unsigned)ps_wiiu_text_end,
                 (unsigned)gPsWiiuDataBegin, (unsigned)gPsWiiuDataEnd);
    con_draw();
    if (gfx) { /* GX2 sin haber pasado por OSScreen */
        sGfx = 1;
        wiiu_screen_43 = wiiu_flag("pantalla_43") != 0xFFFFFFFFu; /* SD:/wiiu/apps/pokestadium/pantalla_43.txt */
        wiiu_gfx_init();
        /* GamePad: pantalla de cartuchos (Transfer Pak) y formato de imagen, como la de abajo del 3DS */
        ps_gb_boot();
        wiiu_audio_init(); /* sonido por AX (audio_wiiu.c) */
        if (gPsAspect43_3DS != (wiiu_screen_43 != 0)) wiiu_gfx_set_43(gPsAspect43_3DS);
    }
    ps_wiiu_game_main();
    WHBLogPrint("[wiiu] el juego termino");
    shutdown_all();
    return 0;
}
