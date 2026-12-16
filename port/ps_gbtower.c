/* GB Tower en la Wii U: piezas del port que necesita el emulador de Game Boy original del juego.
 * - Ayudas del codigo traducido del ensamblador (tools/port/s2c.py).
 * - Presentar un framebuffer que el CPU dibujo (el emulador escribe pixeles directo y llama osViSwapBuffer). */
#ifdef PS_WIIU
#include <ultra64.h>
#include <string.h>
#include "os/ps_os.h"

extern void ps_printf(const char* fmt, ...);

void ps_s2c_fallo(const char* donde, u32 pc) {
    static int sVeces;
    if (sVeces++ < 40) ps_printf("[gbtower] el codigo traducido (%s) salto a %08x: no existe\n", donde, pc);
}

/* Registros del RCP que lee el emulador: SP_STATUS (espera la senal 3 del RSP: aqui ya esta puesta). */
u32 ps_s2c_hw_read(u32 a) {
    if (a == 0xA4040010u) return 0x400;
    return 0;
}

void ps_s2c_hw_write(u32 a, u32 v) {
    (void)a; (void)v;
}

/* Una direccion invalida en el codigo traducido: se anota (las primeras veces) y se usa un area de descarte */
u32 ps_s2c_bad(u32 a, u32 pc) {
    static u8 sDescarte[0x10000] __attribute__((aligned(64)));
    static int sVeces;
    if (sVeces < 40) {
        sVeces++;
        ps_printf("[gbtower] direccion invalida %08x en la instruccion %08x del N64\n", a, pc);
    }
    return (u32)&sDescarte[0x8000] + (a & 0x3FFF);
}

/* Lo que en el N64 harian las interrupciones mientras el emulador corre en un ciclo: atender los eventos y ceder el CPU
 * a un hilo de mas prioridad que quedo listo (osGetCount hace lo mismo) */
void ps_s2c_poll(u32 pc, u32 s6) {
    (void)pc; (void)s6;
    ps_events_poll();
    ps_preempt_check();
}

/* Mientras corre el emulador, osViSwapBuffer presenta el framebuffer de 320x240 RGBA16 que dibujo el CPU. */
int gPsCpuFb = 0;

void ps_gfx_tex_forget(const void* p) __attribute__((weak));

#define TW 64
#define TH 16
/* Como el VI del N64 en el GB Tower (escala horizontal 0.888): se muestran las primeras 284 columnas del framebuffer
 * (el marco va de 16 a 272, centrado en ellas) a todo lo ancho de la imagen de 320 */
#define FB_X0 0
#define MX 16 /* columna del marco en el framebuffer (los textos del menu que pinta el CPU van centrados ahi) */
#define FB_W 284
#define NX 5
#define NY (240 / TH)
static u16 sTiles[2][NX * NY][TW * TH] __attribute__((aligned(64)));
static Gfx sDl[2][64 + NX * NY * 12];
static int sCual;

static void* sFb; /* el ultimo framebuffer que el emulador mando a la pantalla */

/* El contenido del framebuffer (320x240 RGBA16) como mosaicos de 64x16 en una lista de dibujo */
static Gfx* fb_dl(Gfx* g, u16* src) {
    int x, y, k = 0, r;
    gDPPipeSync(g++);
    gDPSetColorImage(g++, G_IM_FMT_RGBA, G_IM_SIZ_16b, 320, src);
    gDPSetScissor(g++, G_SC_NON_INTERLACE, 0, 0, 320, 240);
    gDPSetCycleType(g++, G_CYC_1CYCLE);
    gDPSetRenderMode(g++, G_RM_OPA_SURF, G_RM_OPA_SURF2);
    gDPSetCombineMode(g++, G_CC_DECALRGBA, G_CC_DECALRGBA);
    gDPSetTexturePersp(g++, G_TP_NONE);
    gDPSetTextureFilter(g++, G_TF_POINT);
    gSPTexture(g++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    for (y = 0; y < NY; y++) {
        for (x = 0; x < NX; x++, k++) {
            u16* tt = sTiles[sCual][k];
            const int sx = FB_X0 + x * TW, n = sx + TW <= 320 ? TW : 320 - sx;
            for (r = 0; r < TH; r++) {
                memcpy(&tt[r * TW], &src[(y * TH + r) * 320 + sx], n * 2);
                if (n < TW) memset(&tt[r * TW + n], 0, (TW - n) * 2);
            }
            if (ps_gfx_tex_forget) ps_gfx_tex_forget(tt);
            gDPLoadTextureBlock(g++, tt, G_IM_FMT_RGBA, G_IM_SIZ_16b, TW, TH, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                                G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            gSPTextureRectangle(g++, x * TW * 320 * 4 / FB_W, (y * TH) << 2, (x + 1) * TW * 320 * 4 / FB_W, (y * TH + TH) << 2,
                                G_TX_RENDERTILE, 0, 0, FB_W * 1024 / 320, 1 << 10);
        }
    }
    gDPPipeSync(g++);
    return g;
}

/* osViSwapBuffer durante el GB Tower: se presenta el framebuffer (el CPU pinta el marco y los textos; la pantalla del
 * Game Boy la pinta ps_gbtower_rsp_task, lo que en el N64 hacia el RSP) */
static int sBrinca; // este cuadro del Game Boy no se pinta ni se presenta (el emulador va atrasado)
/* De la ultima tarea de pantalla del emulador: el marco (imagen de 256x224 de 8 bits con su paleta RGBA16 al inicio),
 * la tira de 320x16 de abajo ("C: Menu" o los textos del menu) y el brillo del marco y de la pantalla (0x40 = normal) */
static const u8* sMarco;
static const u16* sTira;
static u8 sLuzMarco = 0x40;
static s8 sLuzGb = 0x40;
static u16 atenua(u16 c, int f) {
    const u32 r = ((c >> 11) & 31) * f >> 6, g = ((c >> 6) & 31) * f >> 6, b = ((c >> 1) & 31) * f >> 6;
    return (u16)((r << 11) | (g << 6) | (b << 1) | (c & 1));
}
/* El marco en (MX,8), como el RSP en el N64 (sin tocar el hueco de la pantalla del Game Boy, (48,40) del marco): se pinta
 * al presentar, encima de lo que escribio el CPU: el letrero que corre en el menu no se sale del hueco */
static void pinta_marco(u16* fb) {
    int x, y;
    if ((u32)sMarco - 0x01000000u >= 0x7F000000u) return;
    const u16* pal = (const u16*)sMarco;
    const u8* pix = sMarco + 0x200;
    const int f = sLuzMarco > 0x40 ? 0x40 : sLuzMarco;
    for (y = 0; y < 224; y++) {
        u16* row = fb + (8 + y) * 320 + MX;
        const u8* src = pix + y * 256;
        for (x = 0; x < 256; x++) {
            if (y >= 40 && y < 184 && x == 48) x = 208;
            row[x] = f >= 0x40 ? pal[src[x]] : atenua(pal[src[x]], f);
        }
    }
}
/* Al presentar: negro fuera del marco (ahi el CPU deja textos que se salen, como el letrero que corre en el menu) y la
 * tira de 320x16 en (MX,208), solo sus pixeles con color */
static void bordes_y_tira(u16* fb) {
    int x, y;
    if ((u32)sMarco - 0x01000000u < 0x7F000000u)
        for (y = 0; y < 240; y++) {
            u16* row = fb + y * 320;
            if (y < 8 || y >= 232) { memset(row, 0, 320 * 2); continue; }
            memset(row, 0, MX * 2);
            memset(row + MX + 256, 0, (320 - MX - 256) * 2);
        }
    if ((u32)sTira - 0x01000000u < 0x7F000000u)
        for (y = 0; y < 16; y++) {
            u16* row = fb + (208 + y) * 320 + MX;
            const u16* src = sTira + y * 320;
            for (x = 0; x < 256; x++) if (src[x]) row[x] = src[x];
        }
}
extern void wiiu_gfx_gbtower_43(int on);
static int s43;
/* al salir del GB Tower (E1C0.c): vuelve el formato de pantalla del juego */
void ps_gbtower_end(void) { sMarco = NULL; sTira = NULL; sLuzMarco = sLuzGb = 0x40; if (s43) { s43 = 0; wiiu_gfx_gbtower_43(0); } }
void ps_cpu_fb_present(void* fb) {
    if (sBrinca) return;
    if (!s43) { s43 = 1; wiiu_gfx_gbtower_43(1); }
    if ((u32)fb - 0x01000000u < 0x7F000000u) { pinta_marco((u16*)fb); bordes_y_tira((u16*)fb); }
    static int sN;
    Gfx* g;
    OSTask task;
    if (sN < 3) { sN++; ps_printf("[gbtower] imagen del emulador: %p\n", fb); }
    if ((u32)fb - 0x01000000u >= 0x7F000000u) { // una direccion del N64 o nula: no se puede leer
        static int sMal;
        if (sMal++ < 5) ps_printf("[gbtower] framebuffer invalido %p\n", fb);
        return;
    }
    sFb = fb;
    sCual ^= 1;
    g = fb_dl(sDl[sCual], (u16*)fb);
    gDPFullSync(g++);
    gSPEndDisplayList(g++);
    memset(&task, 0, sizeof(task));
    task.t.type = M_GFXTASK;
    task.t.data_ptr = (u64*)sDl[sCual];
    task.t.data_size = (u32)((u8*)g - (u8*)sDl[sCual]);
    gPsHost->gfx_task(&task);
}

int ps_gbtower_gfx_task(OSTask* t) { (void)t; return 0; }

/* ---- La pantalla del Game Boy (lo que en el N64 hacia una tarea del RSP con microcodigo propio) ----
 * La tarea trae en output_buff el framebuffer y en data_ptr, por cada una de las 144 lineas, los registros de pantalla
 * de esa linea (dos palabras: LCDC, LY, SCY+LY, WX | ?, ?, SCX, BGP). La memoria del Game Boy se busca con la tabla
 * de paginas del emulador (estructura en D_8122B2C0: registros en +0x100, paginas de 4 KB en +0x55AC). */
extern u8* D_8122B2C0;
#define GB_X0 (MX + 48)
#define GB_Y0 48
static const u16 kGbShade[4] = { (31 << 11) | (31 << 6) | (31 << 1) | 1, (21 << 11) | (21 << 6) | (21 << 1) | 1,
                                 (10 << 11) | (10 << 6) | (10 << 1) | 1, 1 };
static inline u16 gb_cgb_color(const u8* p, int i) { // color del Game Boy Color (RGB555, byte bajo primero) a RGBA5551
    const u32 c = p[i * 2] | (p[i * 2 + 1] << 8);
    return (u16)(((c & 31) << 11) | (((c >> 5) & 31) << 6) | (((c >> 10) & 31) << 1) | 1);
}
static void ps_gbtower_pinta(OSTask* t, u8* emu, u16* fb, u32* cmd);
void ps_gbtower_rsp_task(OSTask* t) {
    u8* emu = D_8122B2C0;
    u16* fb = (u16*)t->t.output_buff;
    u32* cmd = (u32*)t->t.data_ptr;
    if (emu == NULL || (u32)fb - 0x01000000u >= 0x7F000000u || (u32)cmd - 0x01000000u >= 0x7F000000u) return;
    /* Ritmo del Game Boy (59.73 cuadros/s). En el N64 osViSwapBuffer no espera; aqui presentar la imagen espera al
     * barrido de la tele, asi que si el emulador va atrasado se brincan cuadros (sin pintar ni presentar, hasta 3
     * seguidos) y si va adelantado se espera. */
    {
        enum { P = 16742 }; // microsegundos por cuadro del Game Boy
        static u64 sBase; static u32 sK; static int sSeguidos;
        const u64 now = gPsHost->time_us();
        if (!sBase || now > sBase + (u64)(sK + 8) * P) { sBase = now; sK = 0; } // muy atrasado (o el primero): de nuevo
        const u64 ideal = sBase + (u64)sK * P;
        sK++;
        if (now + 1000 < ideal) gPsHost->sleep_us((u32)(ideal - now));
        sBrinca = now > ideal + P && sSeguidos < 3;
        sSeguidos = sBrinca ? sSeguidos + 1 : 0;
        if (sBrinca) return;
    }
    ps_gbtower_pinta(t, emu, fb, cmd);
}
static void ps_gbtower_pinta(OSTask* t, u8* emu, u16* fb, u32* cmd) {
    static int sN;
    int y, x;
    /* VRAM: banco 0 en +0x788, banco 1 en +0x2788 (atributos del mapa y tiles extra en Color). OAM en +0. Paletas de
     * color: fondo en +0x208, sprites en +0x248 (64 bytes cada una). +0x5485 = 0 cuando el juego corre en modo Color. */
    const u8* vram = emu + 0x788;
    /* La OAM como estaba al terminar las lineas visibles (el emulador la copia a la tarea junto con la ultima linea): la
     * de ahora ya puede traer los sprites del cuadro siguiente. Si esa linea no se anoto en este cuadro, la de ahora. */
    const u8* oam = ((cmd[143 * 2 + 1] >> 16) & 0xFF) == 0xEE ? emu : (const u8*)cmd + 0x480;
    const int cgb = emu[0x5485] == 0;
    u16 bgPal[32], obPal[32];
    if (sN < 3) { sN++; ps_printf("[gbtower] pantalla del Game Boy -> %p (modo %s)\n", fb, cgb ? "Color" : "clasico"); }
    if (cgb)
        for (x = 0; x < 32; x++) bgPal[x] = gb_cgb_color(emu + 0x208, x), obPal[x] = gb_cgb_color(emu + 0x248, x);
    /* Lo que tambien pintaba el RSP: el marco y la tira de abajo (se pintan al presentar) */
    sMarco = (const u8*)t->t.yield_data_ptr;
    sTira = (const u16*)t->t.ucode_data;
    sLuzMarco = (u8)(t->t.yield_data_size >> 24);
    sLuzGb = (s8)(t->t.yield_data_size >> 16);
    const u8 obp0 = emu[0x148], obp1 = emu[0x149];
    for (y = 0; y < 144; y++) {
        u32 w0 = cmd[y * 2], w1 = cmd[y * 2 + 1];
        /* El emulador solo anota los registros de las lineas que alcanza a emular a tiempo; si va atrasado deja las de un
         * cuadro viejo. Las lineas que no anoto en este cuadro (marcadas abajo) se pintan con los registros actuales. */
        if (((w1 >> 16) & 0xFF) == 0xEE)
            w0 = ((u32)emu[0x140] << 24) | ((u32)(u8)(emu[0x142] + y) << 16) | ((u32)(u8)(y - emu[0x14A]) << 8) | emu[0x14B],
            w1 = (1u << 24) | ((u32)emu[0x143] << 8) | emu[0x147];
        cmd[y * 2 + 1] = (w1 & 0xFF00FFFFu) | 0x00EE0000u; // marca: linea ya pintada
        /* w0 = LCDC, SCY+LY (linea del fondo), linea de la ventana, WX (A7 = sin ventana); w1 = paletas, SCX, BGP */
        const u8 lcdc = (u8)(w0 >> 24), bgY = (u8)(w0 >> 16), winY = (u8)(w0 >> 8), wx = (u8)w0;
        const u8 scx = (u8)(w1 >> 8), bgp = (u8)w1;
        u8 idx[160], pri[160]; // color del fondo antes de la paleta y su prioridad (para los sprites)
        u16* out = fb + (GB_Y0 + y) * 320 + GB_X0;
        if (!(lcdc & 0x80)) {
            for (x = 0; x < 160; x++) out[x] = cgb ? 0xFFFF : kGbShade[0];
            continue;
        }
        const int winOn = (lcdc & 0x20) && wx <= 166 && winY < 144;
        const int xw = winOn ? (wx < 7 ? 0 : wx - 7) : 160;
        for (int capa = 0; capa < 2; capa++) { // 0 = fondo hasta xw, 1 = ventana desde xw
            const int x0 = capa ? xw : 0, x1 = capa ? 160 : xw;
            if (x0 >= x1) continue;
            if (!capa && !cgb && !(lcdc & 0x01)) { // fondo apagado (modo clasico): color 0
                for (x = x0; x < x1; x++) out[x] = kGbShade[bgp & 3], idx[x] = 0, pri[x] = 0;
                continue;
            }
            const u32 map = (capa ? ((lcdc & 0x40) ? 0x1C00 : 0x1800) : ((lcdc & 0x08) ? 0x1C00 : 0x1800));
            const u32 py = capa ? winY : bgY;
            u32 px = capa ? 0 : scx;
            u8 lo = 0, hi = 0, at = 0;
            for (x = x0; x < x1; x++, px = (px + 1) & 255) {
                if (x == x0 || (px & 7) == 0) {
                    const u32 m = map + (py >> 3) * 32 + (px >> 3);
                    const u8 tile = vram[m];
                    at = cgb ? vram[0x2000 + m] : 0;
                    u32 ta = (lcdc & 0x10) ? tile * 16u : (u32)(0x1000 + (s8)tile * 16);
                    if (at & 0x08) ta += 0x2000;
                    const u32 row = (at & 0x40) ? 7 - (py & 7) : (py & 7);
                    lo = vram[ta + row * 2], hi = vram[ta + row * 2 + 1];
                }
                const int bit = (at & 0x20) ? (px & 7) : 7 - (px & 7);
                const u8 c = (u8)((((hi >> bit) & 1) << 1) | ((lo >> bit) & 1));
                idx[x] = c;
                pri[x] = at & 0x80;
                out[x] = cgb ? bgPal[(at & 7) * 4 + c] : kGbShade[(bgp >> (c * 2)) & 3];
            }
        }
        if (lcdc & 0x02) { // sprites: hasta 10 por linea; el de mas prioridad se pinta al final
            const int h = (lcdc & 0x04) ? 16 : 8;
            int lista[10], n = 0;
            for (int s = 0; s < 40 && n < 10; s++) {
                const int sy = oam[s * 4] - 16;
                if (y >= sy && y < sy + h) lista[n++] = s;
            }
            if (!cgb) // modo clasico: tiene prioridad el de menor X (y luego el primero en la OAM)
                for (int i = 1; i < n; i++)
                    for (int j = i; j > 0 && oam[lista[j] * 4 + 1] < oam[lista[j - 1] * 4 + 1]; j--) {
                        const int tmp = lista[j]; lista[j] = lista[j - 1]; lista[j - 1] = tmp;
                    }
            for (int k = n - 1; k >= 0; k--) {
                const u8* o = oam + lista[k] * 4;
                const int sx = o[1] - 8;
                u8 tile = o[2];
                const u8 at = o[3];
                int row = y - (o[0] - 16);
                if (at & 0x40) row = h - 1 - row;
                if (h == 16) tile &= 0xFE;
                u32 ta = tile * 16u + row * 2;
                if (cgb && (at & 0x08)) ta += 0x2000;
                const u8 lo = vram[ta], hi = vram[ta + 1];
                for (int i = 0; i < 8; i++) {
                    const int px = sx + i;
                    if (px < 0 || px >= 160) continue;
                    const int bit = (at & 0x20) ? i : 7 - i;
                    const u8 c = (u8)((((hi >> bit) & 1) << 1) | ((lo >> bit) & 1));
                    if (c == 0) continue;
                    if (cgb) {
                        if ((lcdc & 0x01) && idx[px] != 0 && (pri[px] || (at & 0x80))) continue;
                        out[px] = obPal[(at & 7) * 4 + c];
                    } else {
                        if ((at & 0x80) && idx[px] != 0) continue;
                        out[px] = kGbShade[(((at & 0x10) ? obp1 : obp0) >> (c * 2)) & 3];
                    }
                }
            }
        }
    }
    if (sLuzGb < 0x40) { // la pantalla del Game Boy se oscurece (menu del GB Tower)
        const int f = sLuzGb < 0 ? 0 : sLuzGb;
        for (y = 0; y < 144; y++) {
            u16* out = fb + (GB_Y0 + y) * 320 + GB_X0;
            for (x = 0; x < 160; x++) out[x] = atenua(out[x], f);
        }
    }
}
#endif

