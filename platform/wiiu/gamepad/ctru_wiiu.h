// Lo que la pantalla de abajo del 3DS (platform/3ds/host/gb_*.inc) usa de libctru, hecho con la Wii U:
// - la pantalla de abajo es una imagen de 320x240 en memoria (mismo formato del 3DS: BGR, girada) que gb_wiiu.cpp
//   manda al GamePad;
// - los botones y el tacto salen del GamePad (host_wiiu.c los deja en gPsDrc*);
// - los datos del juego se leen directo (en el 3DS el bloque del juego es big-endian aparte: aqui ya es nativo).
#pragma once
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <coreinit/time.h>
#include <coreinit/thread.h>
#include <malloc.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
typedef s32 Result;
#define R_SUCCEEDED(r) ((r) >= 0)
#define R_FAILED(r) ((r) < 0)

// reloj del 3DS (268111856 Hz) con el de la Wii U
static inline u64 svcGetSystemTick(void) {
    const u64 t = (u64)OSGetSystemTime();
    const u64 hz = (u64)OSTimerClockSpeed;
    return (t / hz) * 268111856ull + (t % hz) * 268111856ull / hz;
}
static inline void gspWaitForVBlank(void) { OSSleepTicks(OSMillisecondsToTicks(16)); }
static inline bool gfxIs3D(void) { return false; }
static inline void* linearAlloc(size_t n) { return memalign(0x80, n); }
static inline void linearFree(void* p) { free(p); }
// candados del 3DS: aqui todo corre en el hilo del juego
typedef struct { int x; } RecursiveLock;
static inline void RecursiveLock_Init(RecursiveLock*) {}
static inline void RecursiveLock_Lock(RecursiveLock*) {}
static inline void RecursiveLock_Unlock(RecursiveLock*) {}
static RecursiveLock sFileLock __attribute__((unused));
#define STAGE(st) ((void)0)
enum { ST_SAVE = 0 };
// Consola Virtual (no hay en la Wii U)
typedef enum { MEDIATYPE_NAND = 0, MEDIATYPE_SD = 1 } FS_MediaType;
typedef enum { ARCHIVE_USER_SAVEDATA = 0x567890B4 } FS_ArchiveID;
typedef enum { PATH_EMPTY = 1, PATH_BINARY = 2, PATH_ASCII = 3 } FS_PathType;
typedef struct { FS_PathType type; u32 size; const void* data; } FS_Path;
static inline FS_Path fsMakePath(FS_PathType t, const void* d) { FS_Path p = { t, 0, d }; return p; }
// teclado del 3DS (nombre del perfil): el teclado del sistema de la Wii U (gamepad/swkbd_wiiu.cpp)
typedef enum { SWKBD_TYPE_NORMAL = 0, SWKBD_TYPE_QWERTY, SWKBD_TYPE_NUMPAD, SWKBD_TYPE_WESTERN } SwkbdType;
typedef enum { SWKBD_BUTTON_LEFT = 0, SWKBD_BUTTON_MIDDLE, SWKBD_BUTTON_RIGHT, SWKBD_BUTTON_CONFIRM = SWKBD_BUTTON_RIGHT, SWKBD_BUTTON_NONE } SwkbdButton;
typedef enum { SWKBD_ANYTHING = 0, SWKBD_NOTEMPTY, SWKBD_NOTEMPTY_NOTBLANK, SWKBD_NOTBLANK, SWKBD_FIXEDLEN } SwkbdValidInput;
typedef struct { int maxLen; char initial[64]; char hint[64]; } SwkbdState;
extern "C" int ps_swkbd_input(const char* initial, const char* hint, int maxLen, char* out, size_t n);
static inline void swkbdInit(SwkbdState* s, SwkbdType, int, int maxLen) { memset(s, 0, sizeof *s); s->maxLen = maxLen; }
static inline void swkbdSetInitialText(SwkbdState* s, const char* t) { snprintf(s->initial, sizeof s->initial, "%s", t ? t : ""); }
static inline void swkbdSetHintText(SwkbdState* s, const char* t) { snprintf(s->hint, sizeof s->hint, "%s", t ? t : ""); }
static inline void swkbdSetButton(SwkbdState*, SwkbdButton, const char*, bool) {}
static inline void swkbdSetValidation(SwkbdState*, SwkbdValidInput, u32, int) {}
static inline SwkbdButton swkbdInputText(SwkbdState* s, char* out, size_t n) {
    return ps_swkbd_input(s->initial, s->hint, s->maxLen, out, n) ? SWKBD_BUTTON_CONFIRM : SWKBD_BUTTON_LEFT;
}
// ROM y banderas del host
extern "C" u32 ps_us_rom_read(u32 rom, void* dst, u32 size);
static inline u32 host_rom_read(u32 off, void* dst, u32 size) { return ps_us_rom_read(off, dst, size); }
#define ROM_JP_BIT 0x40000000u
static inline u32 be32(const void* p) { u32 v; memcpy(&v, p, 4); return v; }
extern "C" uint32_t wiiu_flag(const char* name);
static inline u32 host_flag(const char* name) { return wiiu_flag(name) == 0xFFFFFFFFu ? 0 : wiiu_flag(name) ? wiiu_flag(name) : 1; }
static constexpr bool kDiag = false;
#include <malloc.h>
#include <coreinit/thread.h>

// botones con los bits de libctru
enum {
    KEY_A = 1u << 0, KEY_B = 1u << 1, KEY_SELECT = 1u << 2, KEY_START = 1u << 3, KEY_DRIGHT = 1u << 4, KEY_DLEFT = 1u << 5,
    KEY_DUP = 1u << 6, KEY_DDOWN = 1u << 7, KEY_R = 1u << 8, KEY_L = 1u << 9, KEY_X = 1u << 10, KEY_Y = 1u << 11,
    KEY_ZL = 1u << 14, KEY_ZR = 1u << 15, KEY_TOUCH = 1u << 20,
    KEY_CSTICK_RIGHT = 1u << 24, KEY_CSTICK_LEFT = 1u << 25, KEY_CSTICK_UP = 1u << 26, KEY_CSTICK_DOWN = 1u << 27,
    KEY_CPAD_RIGHT = 1u << 28, KEY_CPAD_LEFT = 1u << 29, KEY_CPAD_UP = 1u << 30, KEY_CPAD_DOWN = 1u << 31,
    KEY_UP = KEY_DUP, KEY_DOWN = KEY_DDOWN, KEY_LEFT = KEY_DLEFT, KEY_RIGHT = KEY_DRIGHT,
};
typedef struct { u16 px, py; } touchPosition;
extern "C" { extern volatile u32 gPsDrcHeld, gPsDrcDown; extern volatile u16 gPsDrcTx, gPsDrcTy; }
extern "C" void ps_drc_scan(void);
static inline void hidScanInput(void) { ps_drc_scan(); }
static inline u32 hidKeysHeld(void) { return gPsDrcHeld; }
static inline u32 hidKeysDown(void) { return gPsDrcDown; }
static inline void hidTouchRead(touchPosition* t) { t->px = gPsDrcTx; t->py = gPsDrcTy; }
static inline bool aptMainLoop(void) { return true; }

// pantallas
typedef enum { GFX_TOP = 0, GFX_BOTTOM = 1 } gfxScreen_t;
typedef enum { GFX_LEFT = 0, GFX_RIGHT = 1 } gfx3dSide_t;
typedef enum { GSP_RGBA8_OES = 0, GSP_BGR8_OES = 1, GSP_RGB565_OES = 2, GSP_RGB5_A1_OES = 3, GSP_RGBA4_OES = 4 } GSPGPU_FramebufferFormat;
extern "C" u8* ps_drc_fb(gfxScreen_t s);
extern "C" void ps_drc_present(gfxScreen_t s);
static inline u8* gfxGetFramebuffer(gfxScreen_t s, gfx3dSide_t, u16* w, u16* h) { if (w) *w = 240; if (h) *h = s == GFX_TOP ? 400 : 320; return ps_drc_fb(s); }
static inline GSPGPU_FramebufferFormat gfxGetScreenFormat(gfxScreen_t) { return GSP_BGR8_OES; }
static inline void gfxFlushBuffers(void) {}
static inline void gfxScreenSwapBuffers(gfxScreen_t s, bool) { ps_drc_present(s); }
static inline void gfxSwapBuffers(void) { ps_drc_present(GFX_BOTTOM); }
static inline Result GSPGPU_FlushDataCache(const void*, u32) { return 0; }

// archivos de la Consola Virtual: no hay
typedef u64 FS_Archive;
static inline Result archiveMount(...) { return -1; }
static inline Result archiveUnmount(const char*) { return -1; }
static inline Result archiveCommitSaveData(const char*) { return -1; }

// rutas: sdmc:/3ds/pokestadium -> la carpeta del juego en la SD; romfs: -> el contenido del .wuhb
extern "C" const char* ps_wiiu_path(const char* p, char* buf, size_t n);
static inline FILE* ps_w_fopen(const char* p, const char* m) { char b[300]; return fopen(ps_wiiu_path(p, b, sizeof b), m); }
static inline DIR* ps_w_opendir(const char* p) { char b[300]; return opendir(ps_wiiu_path(p, b, sizeof b)); }
static inline int ps_w_mkdir(const char* p, mode_t m) { char b[300]; return mkdir(ps_wiiu_path(p, b, sizeof b), m); }
static inline int ps_w_stat(const char* p, struct stat* s) { char b[300]; return stat(ps_wiiu_path(p, b, sizeof b), s); }
static inline int ps_w_remove(const char* p) { char b[300]; return remove(ps_wiiu_path(p, b, sizeof b)); }
static inline int ps_w_rename(const char* a, const char* c) { char b[300], d[300]; return rename(ps_wiiu_path(a, b, sizeof b), ps_wiiu_path(c, d, sizeof d)); }
#define fopen ps_w_fopen
#define opendir ps_w_opendir
#define mkdir ps_w_mkdir
#define remove ps_w_remove
#define rename ps_w_rename
#define stat(p, s) ps_w_stat(p, s)
// en el 3DS el bloque del juego es big-endian aparte (se voltea); en la Wii U ya es nativo
#define __builtin_bswap32(x) ((u32)(x))
// textos de la pantalla de abajo para la Wii U
#define GB_TXT_PLAYING "Playing on the TV"
#define GB_KEY_START "+"
#define GB_KEY_SELECT "-"
#define LINK_TYPE 1
#define LINK_SAVE_PATH "sdmc:/3ds/pokestadium/save.fla"
#define GB_SLOTS 4
