/* Batalla compartida por Link (fase 4): la misma batalla corre en la Wii U y en un 3DS invitado.
 *
 * La Wii U manda (modo GRABAR): al empezar la batalla copia D_800AE540 (equipos y reglas) y luego, conforme pasan,
 *   - cada numero al azar de la logica de la batalla (los tres generadores de fragment62, que se mezclan con
 *     osGetCount y por eso no salen iguales en dos consolas),
 *   - cada boton que entra al menu de batalla de cada lado, con el cuadro del menu en que entro,
 *   - una suma del estado de los dos lados cada vez que el lado 1 llega a su menu (un turno).
 * El 3DS sigue (modo SEGUIR): arranca la batalla con esa copia, toma los numeros al azar en el mismo orden, mete los
 * botones en el mismo cuadro de cada menu (sus propios controles no cuentan) y compara la suma de cada turno. Si un
 * dato no ha llegado, espera (ps_lb_host_wait). Mientras el 3DS va atras, la Wii U espera al empezar cada turno.
 *
 * Esto solo pone las reglas; mover los bytes (archivo de prueba, red) lo hace la plataforma:
 *   ps_lb_host_mode()  0 nada, 1 grabar, 2 seguir
 *   ps_lb_host_write() bytes que salen (grabar)
 *   ps_lb_host_read()  bytes que llegaron (seguir), sin esperar: cuantos dio
 *   ps_lb_host_wait()  un rato sin datos (que la plataforma atienda la red y la pantalla)
 *   ps_lb_host_turn()  la Wii U: puede empezar el turno n? (el invitado ya llego al anterior) */
#include "global.h"
#include "os/ps_os.h"

int ps_lb_host_mode(void) __attribute__((weak));
void ps_lb_host_write(const void* p, u32 n) __attribute__((weak));
u32 ps_lb_host_read(void* p, u32 n) __attribute__((weak));
void ps_lb_host_wait(void) __attribute__((weak));
int ps_lb_host_turn(u32 n) __attribute__((weak));
void ps_lb_host_follow_turn(u32 n, int ok) __attribute__((weak));

enum { LB_OFF, LB_REC, LB_FOLLOW };
/* un dato: etiqueta, lado, a, b, c (12 bytes, big endian como el juego) */
typedef struct { u8 tag, side; u16 a; u32 b, c; } LbEv;

s32 gPsLbMode;           /* el modo de la batalla que corre (0 fuera de batalla) */
s32 gPsLbDiverged;       /* el 3DS se separo de la Wii U (suma distinta o falto un dato) */
static u32 sLbTurn;
static u32 sLbMenuSeq[2], sLbMenuFrame[2];
static s32 sLbInMenu[2];

/* el 3DS ya no esta unido (se corto): lo que falte no va a llegar */
static s32 lb_gone(void) { return gPsLbMode == LB_FOLLOW && (!ps_lb_host_mode || ps_lb_host_mode() != LB_FOLLOW); }
static void lb_put(u8 tag, u8 side, u16 a, u32 b, u32 c) {
    LbEv e;
    e.tag = tag; e.side = side; e.a = a; e.b = b; e.c = c;
    if (ps_lb_host_write) ps_lb_host_write(&e, sizeof e);
}

/* ---- lado que sigue: lo que llega se separa en colas ---- */
#define LB_QN 4096
static struct { u8 side; u32 v; } sQRng[LB_QN];
static u32 sQRngHead, sQRngTail;
static struct { u32 seq, frame, btn; } sQIn[2][256];
static u32 sQInHead[2], sQInTail[2];
static struct { u32 turn, hash; } sQTurn[64];
static u32 sQTurnHead, sQTurnTail;
static u32 sProgSeq[2], sProgFrame[2]; /* hasta donde va la Wii U en el menu de cada lado */
static u8 sRx[sizeof(LbEv)];
static u32 sRxN;
static s32 sEnded;
static u8 sSetupBuf[0x1200];  /* la copia de D_800AE540 que llega al empezar */
static u8* sSetup;
static u32 sSetupSize, sSetupGot, sSetupBase, sSetupCont;

static void lb_pull(void) {
    if (!ps_lb_host_read) return;
    for (;;) {
        if (sSetup && sSetupGot < sSetupSize) { /* los bytes de la copia, despues de su 'S' */
            const u32 got = ps_lb_host_read(sSetup + sSetupGot, sSetupSize - sSetupGot);
            if (!got) return;
            sSetupGot += got;
            continue;
        }
        {
            const u32 got = ps_lb_host_read(sRx + sRxN, sizeof sRx - sRxN);
            if (!got) return;
            sRxN += got;
        }
        if (sRxN < sizeof sRx) continue;
        sRxN = 0;
        {
            LbEv e;
            memcpy(&e, sRx, sizeof e);
            switch (e.tag) {
                case 'S':
                    sSetupSize = e.b <= sizeof sSetupBuf ? e.b : sizeof sSetupBuf;
                    sSetupBase = e.c; sSetupCont = 0; sSetupGot = 0;
                    sSetup = sSetupBuf;
                    sQRngHead = sQRngTail = 0; sQInHead[0] = sQInTail[0] = sQInHead[1] = sQInTail[1] = 0;
                    sQTurnHead = sQTurnTail = 0; sEnded = 0;
                    sProgSeq[0] = sProgSeq[1] = sProgFrame[0] = sProgFrame[1] = 0;
                    break;
                case 'C': sSetupCont = e.c; break;
                case 'R':
                    if (sQRngTail - sQRngHead < LB_QN) { sQRng[sQRngTail % LB_QN].side = e.side; sQRng[sQRngTail % LB_QN].v = e.b; sQRngTail++; }
                    break;
                case 'I':
                    if (e.side < 2 && sQInTail[e.side] - sQInHead[e.side] < 256) {
                        const u32 k = sQInTail[e.side]++ % 256;
                        sQIn[e.side][k].seq = e.a; sQIn[e.side][k].frame = e.b; sQIn[e.side][k].btn = e.c;
                        sProgSeq[e.side] = e.a; sProgFrame[e.side] = e.b;
                    }
                    break;
                case 'T':
                    if (sQTurnTail - sQTurnHead < 64) { sQTurn[sQTurnTail % 64].turn = e.a; sQTurn[sQTurnTail % 64].hash = e.b; sQTurnTail++; }
                    break;
                case 'E': sEnded = 1; break;
                case 'F':
                    if (e.side < 2) { sProgSeq[e.side] = e.a; sProgFrame[e.side] = e.b; }
                    break;
            }
        }
    }
}

/* ---- el 3DS que sigue: va atras de la Wii U? (cada cuadro, port/os/os_events.c) ----
 * Atras = la Wii U ya empezo un turno al que este 3DS no llega, o ya va mas adelante en el menu de un lado (o ya salio
 * de el). Mientras vaya atras, el juego corre sin esperar al reloj y el host no dibuja (se pone al corriente). */
s32 gPsLbBehind;
u32 gPsLbFfFrames; /* cuadros corridos asi en esta batalla */
void ps_lb_frame(void) {
    s32 b = 0, k, slow = 0;
    if (gPsLbMode == LB_FOLLOW && !gPsLbDiverged && !sEnded) {
        lb_pull();
        if (sQTurnHead != sQTurnTail) b = 1;
        for (k = 0; k < 2; k++) {
            if (sProgSeq[k] > sLbMenuSeq[k]) b = 1;
            else if (sProgSeq[k] == sLbMenuSeq[k] && sLbInMenu[k]) {
                /* en el menu: este 3DS va unos cuadros detras de donde va el anfitrion. Muy atras (o el anfitrion ya
                 * salio del menu): 1.5x. Casi encima (un 3DS mas rapido que su anfitrion): un poco mas lento, para no
                 * llegar al tope y quedarse esperando el siguiente aviso (se veia a tirones). */
                const u32 lead = sProgFrame[k] == 0xFFFFFFFFu ? 0xFFFFu : (sProgFrame[k] > sLbMenuFrame[k] ? sProgFrame[k] - sLbMenuFrame[k] : 0);
                if (lead > 12) b = 1;
                else if (lead < 4) slow = 1;
            }
        }
    }
    if (!b && slow) b = -1;
    gPsLbBehind = b;
    if (b > 0) gPsLbFfFrames++;
}

/* ---- la copia de los equipos y reglas ---- */
extern u8 D_800AE540[];
extern u8 gControllers[];
#define LB_SETUP_SIZE 0x11F8

/* la Wii U, justo antes de cargar la batalla */
void ps_lb_begin(void) {
    gPsLbMode = ps_lb_host_mode ? ps_lb_host_mode() : LB_OFF;
    gPsLbDiverged = 0;
    sLbTurn = 0;
    sLbMenuSeq[0] = sLbMenuSeq[1] = sLbMenuFrame[0] = sLbMenuFrame[1] = 0;
    sLbInMenu[0] = sLbInMenu[1] = 0;
    if (gPsLbMode == LB_REC) {
        lb_put('S', 0, 0, LB_SETUP_SIZE, (u32)(uintptr_t)D_800AE540);
        if (ps_lb_host_write) ps_lb_host_write(D_800AE540, LB_SETUP_SIZE);
        lb_put('C', 0, 0, 0, (u32)(uintptr_t)gControllers);
        ps_printf("[linkbat] grabando la batalla\n");
    }
}
void ps_lb_end(void) {
    if (gPsLbMode == LB_REC) lb_put('E', 0, 0, 0, 0);
    if (gPsLbMode) ps_printf("[linkbat] fin de la batalla (turnos %u%s)\n", (unsigned)sLbTurn, gPsLbDiverged ? ", SE SEPARO" : "");
    if (gPsLbMode == LB_FOLLOW) ps_printf("[linkbat] cuadros corridos a 1.5x para alcanzar al anfitrion: %u\n", (unsigned)gPsLbFfFrames);
    gPsLbBehind = 0; gPsLbFfFrames = 0;
    gPsLbMode = LB_OFF;
}

/* un apuntador de la copia: dentro de D_800AE540 o a un control se mueve a donde estan aqui; otro, se deja */
static u32 lb_reloc(u32 p) {
    if (!p) return 0;
    if (p >= sSetupBase && p < sSetupBase + LB_SETUP_SIZE) return (u32)(uintptr_t)D_800AE540 + (p - sSetupBase);
    if (sSetupCont && p >= sSetupCont && p < sSetupCont + 4 * 0x24) return (u32)(uintptr_t)gControllers + (p - sSetupCont);
    ps_printf("[linkbat] apuntador de fuera en la copia: %08x\n", (unsigned)p);
    return p;
}
static void lb_reloc_at(u32 off) {
    u32 v;
    memcpy(&v, D_800AE540 + off, 4);
    v = lb_reloc(v);
    memcpy(D_800AE540 + off, &v, 4);
}

/* el 3DS: espera la copia de la siguiente batalla; 1 si llego (ya puesta en D_800AE540), 0 si no hay */
/* entre dos 3DS el invitado elige su equipo en su consola (fragment61_2D78B0.c): el anfitrion lo pide con sus reglas */
u32 ps_sel_host(u32 op, u32 a, void* p, u32 n) __attribute__((weak));
s32 gPsSelGuestSlot = -1, gPsSelGuestCtrl;
u8 gPsSelSetup[0x11F8];
s32 ps_lb_follow_ready(s32 block) {
    s32 i, j;
    for (;;) {
        if (!ps_lb_host_mode || ps_lb_host_mode() != LB_FOLLOW) return 0; /* (el 3DS se salio de la Wii U) */
        if (ps_sel_host) { /* 2: el anfitrion pide que se elija aqui el equipo de este jugador */
            const u32 r = ps_sel_host(3, 0, gPsSelSetup, sizeof gPsSelSetup);
            if (r) { gPsSelGuestSlot = (s32)(r & 0xFF) - 1; gPsSelGuestCtrl = (s32)((r >> 8) & 0xFF); return 2; }
        }
        lb_pull();
        if (sSetup && sSetupGot == sSetupSize && sSetupSize == LB_SETUP_SIZE && sSetupCont) break;
        if (!block || !ps_lb_host_wait) return 0;
        ps_lb_host_wait();
    }
    memcpy(D_800AE540, sSetup, LB_SETUP_SIZE);
    sSetup = NULL;
    for (i = 0; i < 4; i++) {
        lb_reloc_at(0x004 + i * 0x21C + 0x004); /* controller */
        lb_reloc_at(0x004 + i * 0x21C + 0x214); /* unk_214 */
    }
    for (j = 0; j < 2; j++) {
        for (i = 0; i < 0x28; i += 4) {
            if (i == 0x04 || i == 0x08 || i == 0x0C || i == 0x10 || i == 0x14 || i == 0x18 || i == 0x24) lb_reloc_at(0x1194 + j * 0x28 + i);
        }
    }
    gPsLbMode = LB_FOLLOW;
    gPsLbDiverged = 0;
    sLbTurn = 0;
    sLbMenuSeq[0] = sLbMenuSeq[1] = sLbMenuFrame[0] = sLbMenuFrame[1] = 0;
    sLbInMenu[0] = sLbInMenu[1] = 0;
    ps_printf("[linkbat] siguiendo una batalla de la Wii U\n");
    return 1;
}
s32 ps_lb_follow_ended(void) { lb_pull(); return sEnded; }

/* ---- numeros al azar de la logica (which: 0 y 1 los de fragment62_359F90.c, 2 el de fragment62_361050.c) ---- */
u32 ps_lb_rng(s32 which, u32 v) {
    if (gPsLbMode == LB_REC) {
        lb_put('R', (u8)which, 0, v, 0);
    } else if (gPsLbMode == LB_FOLLOW && !gPsLbDiverged) {
        for (;;) {
            lb_pull();
            if (sQRngHead != sQRngTail) break;
            if (sEnded || lb_gone() || !ps_lb_host_wait) { gPsLbDiverged = 1; ps_printf("[linkbat] falto un numero al azar\n"); return v; }
            ps_lb_host_wait();
        }
        {
            const u32 k = sQRngHead++ % LB_QN;
            if (sQRng[k].side != (u8)which) { gPsLbDiverged = 1; ps_printf("[linkbat] numero al azar de otro generador (%d en vez de %d)\n", (int)sQRng[k].side, (int)which); }
            return sQRng[k].v;
        }
    }
    return v;
}

/* ---- menu de batalla de cada lado: inMenu, el lado esta en su menu (fragment62_2F74E0.c, func_8430EF4C) ----
 * La Wii U avisa hasta que cuadro de cada menu va ('F', cada 2 cuadros y al salir); el 3DS no pasa de ahi. Asi el
 * 3DS anda al mismo tiempo (no espera a que se escoja para luego correr todos los cuadros del menu). Devuelve 1 en
 * el cuadro en que el lado llega a su menu. */
s32 ps_lb_menu(s32 side, s32 inMenu, u16* pressed, u16* down) {
    s32 entered;
    if (!gPsLbMode || side < 0 || side > 1) return 0;
    entered = inMenu && !sLbInMenu[side];
    if (entered) { sLbMenuSeq[side]++; sLbMenuFrame[side] = 0; }
    if (!inMenu) {
        if (gPsLbMode == LB_REC && sLbInMenu[side]) lb_put('F', (u8)side, (u16)sLbMenuSeq[side], 0xFFFFFFFFu, 0);
        sLbInMenu[side] = 0;
        if (gPsLbMode == LB_FOLLOW) { *pressed = 0; } /* fuera del menu los botones de este 3DS no cuentan */
        return 0;
    }
    sLbInMenu[side] = 1;
    if (gPsLbMode == LB_REC) {
        static u16 sLastDown[2];
        if (entered) sLastDown[side] = 0;
        if (*pressed || *down != sLastDown[side]) lb_put('I', (u8)side, (u16)sLbMenuSeq[side], sLbMenuFrame[side], ((u32)*pressed << 16) | *down);
        else if (!(sLbMenuFrame[side] & 1)) lb_put('F', (u8)side, (u16)sLbMenuSeq[side], sLbMenuFrame[side], 0);
        sLastDown[side] = *down;
    } else if (!gPsLbDiverged) {
        static u16 sDown[2];
        if (entered) sDown[side] = 0;
        *pressed = 0;
        *down = sDown[side];
        for (;;) {
            lb_pull();
            if (sQInHead[side] != sQInTail[side]) {
                const u32 k = sQInHead[side] % 256;
                const u32 seq = sQIn[side][k].seq, fr = sQIn[side][k].frame;
                if (seq < sLbMenuSeq[side] || (seq == sLbMenuSeq[side] && fr < sLbMenuFrame[side])) {
                    sQInHead[side]++; /* uno que ya paso: el menu se separo */
                    gPsLbDiverged = 1;
                    ps_printf("[linkbat] lado %d: boton atrasado (menu %u cuadro %u, aqui %u %u)\n", (int)side, (unsigned)seq, (unsigned)fr, (unsigned)sLbMenuSeq[side], (unsigned)sLbMenuFrame[side]);
                    break;
                }
                if (seq == sLbMenuSeq[side] && fr == sLbMenuFrame[side]) {
                    *pressed = (u16)(sQIn[side][k].btn >> 16);
                    *down = sDown[side] = (u16)sQIn[side][k].btn;
                    sQInHead[side]++;
                }
                break; /* el siguiente boton es mas adelante: la Wii U ya paso este cuadro */
            }
            if (sProgSeq[side] > sLbMenuSeq[side] || (sProgSeq[side] == sLbMenuSeq[side] && sProgFrame[side] >= sLbMenuFrame[side])) break;
            if (sEnded || lb_gone() || !ps_lb_host_wait) break;
            ps_lb_host_wait();
        }
    }
    sLbMenuFrame[side]++;
    return entered;
}

/* las ordenes de los dos lados ya estan: los dos salen de su menu (el siguiente turno los vuelve a abrir) */
void ps_lb_cmd_done(void) {
    s32 k;
    u16 p = 0, d = 0;
    if (gPsLbMode) ps_printf("[linkbat] ordenes listas\n");
    for (k = 0; gPsLbMode && k < 2; k++) {
        if (sLbInMenu[k]) ps_lb_menu(k, 0, &p, &d);
    }
}

/* ---- una vuelta: el lado 1 llega a su menu; hash de los dos lados ---- */
u32 ps_lb_hash(const void* p, u32 n, u32 h) {
    const u8* b = (const u8*)p;
    while (n--) h = (h ^ *b++) * 16777619u;
    return h;
}
void ps_lb_turn(u32 hash) {
    if (!gPsLbMode) return;
    sLbTurn++;
    if (gPsLbMode == LB_REC) {
        lb_put('T', 0, (u16)sLbTurn, hash, 0);
        ps_printf("[linkbat] turno %u: %08x\n", (unsigned)sLbTurn, (unsigned)hash);
        /* la Wii U espera a que el invitado vaya en el turno anterior */
        if (ps_lb_host_turn && ps_lb_host_wait) {
            while (!ps_lb_host_turn(sLbTurn)) ps_lb_host_wait();
        }
    } else {
        s32 ok = 0;
        for (;;) {
            lb_pull();
            if (sQTurnHead != sQTurnTail) break;
            if (sEnded || lb_gone() || !ps_lb_host_wait) break;
            ps_lb_host_wait();
        }
        if (sQTurnHead != sQTurnTail) {
            const u32 k = sQTurnHead++ % 64;
            ok = sQTurn[k].turn == sLbTurn && sQTurn[k].hash == hash;
            if (!ok) ps_printf("[linkbat] turno %u: suma %08x, la Wii U %08x (turno %u)\n", (unsigned)sLbTurn, (unsigned)hash, (unsigned)sQTurn[k].hash, (unsigned)sQTurn[k].turn);
        }
        if (!ok) gPsLbDiverged = 1;
        else ps_printf("[linkbat] turno %u igual (%08x)\n", (unsigned)sLbTurn, (unsigned)hash);
        if (ps_lb_host_follow_turn) ps_lb_host_follow_turn(sLbTurn, ok);
    }
}
