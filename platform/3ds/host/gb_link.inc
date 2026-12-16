// ---------------- Vincular consolas: pasar la partida del Stadium entre 3DS y Wii U (o entre dos 3DS) ----------------
// En la pantalla de los Transfer Pak (gb_boot_menu) el boton "Link". Con esa pantalla abierta, cada consola:
//  - se anuncia en la red local (UDP, puerto LK_PORT) y oye a las demas: sale la lista de consolas cercanas;
//  - muestra un codigo de 4 numeros; otra consola que lo escribe queda vinculada con esta (link.cfg, las dos);
//  - atiende pedidos (TCP) de las vinculadas: datos de su partida, recibir una partida, mandar la suya.
// Tocar una consola vinculada abre la comparacion de las dos partidas (fecha y si son iguales) con "Send" y "Bring";
// antes de copiar se avisa cual partida se sobrescribe. Es una copia: la de origen se queda igual. La sobrescrita
// queda como respaldo (<partida>.bak). Se hace aqui, antes de que el juego cargue la partida.
// Incluido al final de gb_saves.inc (mismo codigo en el 3DS y en el GamePad de la Wii U).
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <malloc.h> // memalign (lectura de la ROM por FSPXI)

#ifndef LINK_TYPE
#define LINK_TYPE 0 // 0: 3DS, 1: Wii U
#endif
#ifndef LINK_SAVE_PATH
#define LINK_SAVE_PATH "sdmc:/3ds/pokestadium/pokestadium.fla"
#endif
#define LINK_TIME_PATH GB_BASE "/partida_fecha.txt" // cuando se guardo la partida (lo escribe el host al guardar)
#define LINK_CFG GB_BASE "/link.cfg"
#define LK_PORT 47321
#define LK_SAVE_SIZE 0x20000u
#define LK_MAX_PAIRS 8
#define LK_MAX_FOUND 6

static const char* const kLkTypeName[2] = { "3DS", "Wii U" };
struct LkPeer { u32 id_hi, id_lo; u32 type; char name[16]; };
struct LkFound { LkPeer p; u32 ip; u16 port; u64 seen; bool ingame; }; // ingame: es una Wii U con el juego andando (acepta invitados) // port: del que se anuncio (normalmente LK_PORT)
static LkPeer sLkMe;
static LkPeer sLkPairs[LK_MAX_PAIRS];
static int sLkNPairs;
static LkFound sLkFound[LK_MAX_FOUND];
static int sLkNFound;
static int sLkUdp = -1, sLkTcp = -1;
static u32 sLkCode;
static char sLkNote[64]; // aviso en la pantalla (vinculada, partida recibida...)
static u64 sLkNoteUntil;
static bool sLkNetOk;
static int sLkUseFd = -1;
static bool sLkJoinInGame; // lk_guest_session desde la pantalla de Conexion: el juego ya corre // lk_guest_session: entrar por este descriptor (red local) en vez de conectar por Wi-Fi
static bool sLkInGame; // esta consola ya esta jugando (Wii U anfitriona): se anuncia asi y solo acepta invitados

static void lk_note(const char* t) { snprintf(sLkNote, sizeof sLkNote, "%s", t); sLkNoteUntil = svcGetSystemTick() + 268111856ull * 4; logf("[link] %s\n", t); }
static void lk_put32(u8* p, u32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static u32 lk_get32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static void lk_put_peer(u8* p, const LkPeer& e) { lk_put32(p, e.id_hi); lk_put32(p + 4, e.id_lo); lk_put32(p + 8, e.type); memcpy(p + 12, e.name, 16); }
static void lk_get_peer(const u8* p, LkPeer& e) { e.id_hi = lk_get32(p); e.id_lo = lk_get32(p + 4); e.type = lk_get32(p + 8) & 1; memcpy(e.name, p + 12, 16); e.name[15] = 0; }
#define LK_PEER_BYTES 28
static bool lk_same(const LkPeer& a, const LkPeer& b) { return a.id_hi == b.id_hi && a.id_lo == b.id_lo; }
static int lk_pair_index(const LkPeer& p) { for (int i = 0; i < sLkNPairs; i++) if (lk_same(sLkPairs[i], p)) return i; return -1; }

static void lk_cfg_save(void) {
    FILE* f = fopen(LINK_CFG, "wb");
    if (!f) return;
    fprintf(f, "me %08lx%08lx\n", (unsigned long)sLkMe.id_hi, (unsigned long)sLkMe.id_lo);
    for (int i = 0; i < sLkNPairs; i++)
        fprintf(f, "par %08lx%08lx %lu %s\n", (unsigned long)sLkPairs[i].id_hi, (unsigned long)sLkPairs[i].id_lo, (unsigned long)sLkPairs[i].type, sLkPairs[i].name);
    fclose(f);
}
static void lk_cfg_load(void) {
    sLkNPairs = 0;
    sLkMe = LkPeer{};
    if (FILE* f = fopen(LINK_CFG, "rb")) {
        char line[96];
        while (fgets(line, sizeof line, f)) {
            unsigned long hi, lo, ty; char nm[32] = "";
            if (sscanf(line, "me %8lx%8lx", &hi, &lo) == 2) { sLkMe.id_hi = (u32)hi; sLkMe.id_lo = (u32)lo; }
            else if (sLkNPairs < LK_MAX_PAIRS && sscanf(line, "par %8lx%8lx %lu %31[^\n]", &hi, &lo, &ty, nm) >= 3) {
                LkPeer& p = sLkPairs[sLkNPairs++];
                p.id_hi = (u32)hi; p.id_lo = (u32)lo; p.type = (u32)ty & 1;
                snprintf(p.name, sizeof p.name, "%s", nm);
            }
        }
        fclose(f);
    }
    if (!sLkMe.id_hi && !sLkMe.id_lo) { // primera vez: un numero propio para esta consola
        const u64 t = svcGetSystemTick() ^ ((u64)time(nullptr) << 20);
        sLkMe.id_hi = (u32)(t >> 32) ^ 0x5053u; sLkMe.id_lo = (u32)t ^ (u32)(uintptr_t)&sLkMe;
        lk_cfg_save();
    }
    sLkMe.type = LINK_TYPE;
    snprintf(sLkMe.name, sizeof sLkMe.name, "%s #%04lX", kLkTypeName[LINK_TYPE], (unsigned long)(sLkMe.id_lo & 0xFFFF));
}

// ---- la partida de esta consola ----
struct LkSave { bool exists; u32 sum; u32 when; }; // when: segundos desde 1970 (0: no se sabe)
static u32 lk_sum(const u8* d, u32 n) { u32 h = 2166136261u; for (u32 i = 0; i < n; i++) h = (h ^ d[i]) * 16777619u; return h; }
static u8 sLkBuf[LK_SAVE_SIZE];
static bool lk_read_save(u8* buf) {
    FILE* f = fopen(LINK_SAVE_PATH, "rb");
    if (!f) return false;
    memset(buf, 0xFF, LK_SAVE_SIZE);
    const size_t n = fread(buf, 1, LK_SAVE_SIZE, f);
    fclose(f);
    return n > 0;
}
static u32 lk_read_when(void) {
    unsigned long v = 0;
    if (FILE* f = fopen(LINK_TIME_PATH, "rb")) { if (fscanf(f, "%lu", &v) != 1) v = 0; fclose(f); }
    return (u32)v;
}
static LkSave lk_my_save(void) {
    LkSave s = {};
    s.exists = lk_read_save(sLkBuf);
    if (s.exists) { s.sum = lk_sum(sLkBuf, LK_SAVE_SIZE); s.when = lk_read_when(); }
    return s;
}
// Escribe la partida recibida sin arriesgar la que ya estaba: primero a <partida>.tmp, se vuelve a leer y se compara
// con la suma que mando la otra consola; solo si salio igual la anterior pasa a .bak y la nueva toma su lugar. Si algo
// falla se borra el .tmp y la partida de esta consola no se toca.
static bool lk_write_save(const u8* buf, u32 when, u32 sum) {
    if (lk_sum(buf, LK_SAVE_SIZE) != sum) { logf("[link] la partida llego con otra suma: no se guarda\n"); return false; }
    remove(LINK_SAVE_PATH ".tmp");
    FILE* f = fopen(LINK_SAVE_PATH ".tmp", "wb");
    if (!f) return false;
    bool ok = fwrite(buf, 1, LK_SAVE_SIZE, f) == LK_SAVE_SIZE;
    fclose(f);
    if (ok) { // lo que quedo en la SD
        static u8 chk[LK_SAVE_SIZE];
        FILE* g = fopen(LINK_SAVE_PATH ".tmp", "rb");
        ok = g && fread(chk, 1, LK_SAVE_SIZE, g) == LK_SAVE_SIZE && lk_sum(chk, LK_SAVE_SIZE) == sum;
        if (g) fclose(g);
    }
    if (!ok) { remove(LINK_SAVE_PATH ".tmp"); logf("[link] no se pudo escribir la partida: la anterior se queda\n"); return false; }
    if (FILE* old = fopen(LINK_SAVE_PATH, "rb")) {
        fclose(old);
        remove(LINK_SAVE_PATH ".bak");
        if (rename(LINK_SAVE_PATH, LINK_SAVE_PATH ".bak") != 0) { remove(LINK_SAVE_PATH ".tmp"); return false; }
    }
    if (rename(LINK_SAVE_PATH ".tmp", LINK_SAVE_PATH) != 0) { // regresa la anterior
        rename(LINK_SAVE_PATH ".bak", LINK_SAVE_PATH);
        remove(LINK_SAVE_PATH ".tmp");
        return false;
    }
    if (FILE* t = fopen(LINK_TIME_PATH, "wb")) { fprintf(t, "%lu\n", (unsigned long)when); fclose(t); }
    remove(LINK_SAVE_PATH ".bak"); // llego bien: el respaldo ya no hace falta
    return true;
}
// la partida se paso bien a la otra consola: aqui se quita (se mueve, no se duplica). Solo si es la misma que se mando.
static bool lk_drop_save(u32 sum) {
    static u8 buf[LK_SAVE_SIZE];
    if (!lk_read_save(buf) || lk_sum(buf, LK_SAVE_SIZE) != sum) { logf("[link] la partida de aqui cambio: no se quita\n"); return false; }
    remove(LINK_SAVE_PATH ".bak");
    if (rename(LINK_SAVE_PATH, LINK_SAVE_PATH ".bak") != 0) return false;
    remove(LINK_SAVE_PATH ".bak");
    remove(LINK_TIME_PATH);
    logf("[link] partida quitada de aqui (ya esta en la otra consola)\n");
    return true;
}

// ---- red ----
static void lk_nonblock(int s) { const int fl = fcntl(s, F_GETFL, 0); fcntl(s, F_SETFL, fl | O_NONBLOCK); }
// cada mensaje sale al momento (son pocos y chicos: un cambio de botones no espera a juntarse con el siguiente)
#define LKU_FD 0x4000 // descriptores de la red local de las consolas (ver lku_*)
static void lk_nodelay(int s) { if (s >= LKU_FD) return; int one = 1; const int r = setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); if (r) logf("[link] TCP_NODELAY no se pudo poner (%d)\n", errno); }
#ifdef __3DS__
// La red del 3DS (soc) solo esta prendida mientras se usa Link: se apaga al salir de la pantalla Link (o al terminar
// de jugar como invitado). Si el programa se cierra con ella prendida, el HOME Menu se queda trabado.
static bool sLkSocOwn; // la red la prendio Link
static void* sLkSocBuf;
static bool lk_soc_init(void) {
    if (sLkSocOwn) return true;
    void* b = memalign(0x1000, 0x80000);
    if (!b) return false;
    if (R_FAILED(socInit((u32*)b, 0x80000))) { free(b); return true; } // ya estaba prendida (registro por 3dslink): no es de Link
    sLkSocBuf = b; sLkSocOwn = true;
    logf("[link] red prendida\n");
    return true;
}
static void lk_soc_exit(void) {
    if (!sLkSocOwn) return;
    socExit();
    free(sLkSocBuf); sLkSocBuf = nullptr; sLkSocOwn = false;
    logf("[link] red apagada\n");
}
#else
static bool lk_soc_init(void) { return true; }
static void lk_soc_exit(void) {}
#endif
static void lk_net_close(void) {
    if (sLkUdp >= 0) { close(sLkUdp); sLkUdp = -1; }
    if (sLkTcp >= 0) { close(sLkTcp); sLkTcp = -1; }
}
static bool lk_net_open(void) {
    lk_soc_init();
    sLkUdp = socket(AF_INET, SOCK_DGRAM, 0);
    sLkTcp = socket(AF_INET, SOCK_STREAM, 0);
    if (sLkUdp < 0 || sLkTcp < 0) { lk_net_close(); return false; }
    int one = 1;
    setsockopt(sLkUdp, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    setsockopt(sLkUdp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    setsockopt(sLkTcp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(LK_PORT);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sLkUdp, (struct sockaddr*)&a, sizeof a) < 0 || bind(sLkTcp, (struct sockaddr*)&a, sizeof a) < 0 || listen(sLkTcp, 2) < 0) {
        logf("[link] no pude abrir el puerto %d (errno %d)\n", LK_PORT, errno);
        lk_net_close();
        return false;
    }
    lk_nonblock(sLkUdp);
    lk_nonblock(sLkTcp);
    return true;
}
// ---- Link local entre 3DS: la red de las consolas (UDS), sin router ----
// Un 3DS que juega crea su red (como un juego de Nintendo en modo local); el otro la ve en "Local play" y entra. Sobre
// esa red va un flujo confiable (numerado, con confirmacion y reenvio), y el resto del Link lo usa igual que un socket:
// un descriptor desde LKU_FD. Los mensajes del Link (PSLQ, PSLI, PSLM...) son los mismos que por Wi-Fi.
#include "../../ps_uds_ids.h"
// lo que depende de la consola: mandar, recibir y que nodos siguen en la red
#ifdef __3DS__
static udsBindContext sLkuBind;
#define LKU_FRAME UDS_DATAFRAME_MAXSIZE
static void lkp_send(u16 node, const u8* b, u32 n) {
    const Result r = udsSendTo(node, PS_UDS_DATACH, UDS_SENDFLAG_Default, b, n);
    static u32 sN; if (sN < 12 || R_FAILED(r)) { if (sN < 40) logf("[local] envio %lu al nodo %u (%lu bytes, tipo %u): %08lx\n", (unsigned long)sN, (unsigned)node, (unsigned long)n, (unsigned)b[2], (unsigned long)r); sN++; }
}
static bool lkp_pull(u8* b, u32 max, u32* n, u16* src) {
    size_t k = 0;
    // Se pide el paquete directo, sin mirar antes el aviso de "llego algo" (udsWaitDataAvailable): ese aviso se apaga al
    // consultarlo, asi que con varios paquetes ya recibidos solo dejaba leer uno y el resto se quedaba esperando al
    // siguiente que llegara (todo se iba atrasando y los envios grandes de la Wii U no avanzaban).
    const Result r = udsPullPacket(&sLkuBind, b, max, &k, src);
    if (R_FAILED(r) || !k) return false;
    static u32 sN; if (sN < 12) { sN++; logf("[local] recibido del nodo %u: %lu bytes, tipo %u (%08lx)\n", (unsigned)*src, (unsigned long)k, (unsigned)(k > 2 ? b[2] : 0), (unsigned long)r); }
    *n = (u32)k; return true;
}
static u32 lkp_nodes(void) { udsConnectionStatus st; return R_SUCCEEDED(udsGetConnectionStatus(&st)) ? st.node_bitmask : 0; }
#else
extern "C" { void wiiu_uds_send(uint16_t node, const void* p, uint32_t n); uint32_t wiiu_uds_recv(void* p, uint32_t max, uint16_t* node);
             uint32_t wiiu_uds_nodes(void); int wiiu_uds_start(const void* app, uint32_t n); void wiiu_uds_stop(void); }
#define LKU_FRAME 0x5C6
#define UDS_HOST_NETWORKNODEID 1
static void lkp_send(u16 node, const u8* b, u32 n) { wiiu_uds_send(node, b, n); }
static bool lkp_pull(u8* b, u32 max, u32* n, u16* src) { *n = wiiu_uds_recv(b, max, src); return *n > 0; }
static u32 lkp_nodes(void) { return wiiu_uds_nodes(); }
#endif
#define LKU_MAXC 4
#define LKU_PAY 1400
#define LKU_WIN 8 // 8 paquetes = 11.3 KB: cabe en el bufer de recepcion de la red local (11.8 KB en el 3DS)
#define LKU_RTO_MS 150 // sin confirmar en este tiempo se reenvia (el 3DS atiende la red una vez por cuadro: 50 ms o mas)
#define LKU_RX (32 * 1024)
enum { LKU_DATA = 1, LKU_ACK = 2, LKU_BYE = 3, LKU_HELLO = 4 };
struct LkuPkt { u32 seq; u16 len; u64 sent; u8 d[LKU_PAY]; };
struct LkuConn { bool on, closed, fresh; u16 node; u32 sSeq, sBase, rNext, rHead, rTail; u64 lastRx; u32 resends, sid; LkuPkt q[LKU_WIN]; u8 rx[LKU_RX]; };
static LkuConn sLku[LKU_MAXC];
static bool sLkuOn, sLkuHost;
static void lku_raw(u16 node, u8 type, u32 seq, u32 ack, const u8* d, u16 n) {
    static u8 b[12 + LKU_PAY];
    b[0] = 'P'; b[1] = 'U'; b[2] = type; b[3] = 0; lk_put32(b + 4, seq); lk_put32(b + 8, ack);
    if (n) memcpy(b + 12, d, n);
    lkp_send(node, b, 12u + n);
}
static LkuConn* lku_conn(int fd) { const int i = fd - LKU_FD; return i >= 0 && i < LKU_MAXC && sLku[i].on ? &sLku[i] : nullptr; }
static void lku_reset(LkuConn& c, u16 node) { const bool fresh = sLkuHost; memset(&c, 0, offsetof(LkuConn, q)); c.on = true; c.node = node; c.fresh = fresh; c.lastRx = svcGetSystemTick(); }
static void lku_poll(void) {
    if (!sLkuOn) return;
    static u8 in[LKU_FRAME];
    const u64 now = svcGetSystemTick();
    for (int guard = 0; guard < 64; guard++) {
        u32 n = 0; u16 src = 0;
        if (!lkp_pull(in, sizeof in, &n, &src)) break;
        if (n < 12 || in[0] != 'P' || in[1] != 'U') continue;
        const u8 type = in[2]; const u32 seq = lk_get32(in + 4), ack = lk_get32(in + 8);
        LkuConn* c = nullptr;
        for (auto& x : sLku) if (x.on && x.node == src) c = &x;
        if (type == LKU_HELLO) { // una conexion nueva de ese nodo (el anfitrion la atiende como un socket recien aceptado)
            // (seq = numero de esa sesion: un saludo repetido de la misma sesion solo se vuelve a contestar)
            if (c && c->sid == seq && !c->closed) { lku_raw(src, LKU_ACK, 0, c->rNext, nullptr, 0); continue; }
            if (!c) for (auto& x : sLku) if (!x.on) { c = &x; break; }
            if (c) { lku_reset(*c, src); c->sid = seq; logf("[local] nodo %u se conecto (sesion %08lx)\n", (unsigned)src, (unsigned long)seq); }
            lku_raw(src, LKU_ACK, 0, 0, nullptr, 0);
            continue;
        }
        if (!c) { if (sLkuHost && type == LKU_DATA) lku_raw(src, LKU_BYE, 0, 0, nullptr, 0); continue; } // datos de quien ya no tiene conexion aqui: se le avisa
        c->lastRx = now;
        while ((s32)(ack - c->sBase) > 0 && c->sBase != c->sSeq) c->sBase++; // lo confirmado
        if (type == LKU_BYE) { c->closed = true; continue; }
        if (type != LKU_DATA) continue;
        const u32 len = (u32)n - 12;
        if (seq == c->rNext && LKU_RX - (c->rTail - c->rHead) >= len) {
            for (u32 i = 0; i < len; i++) c->rx[(c->rTail + i) % LKU_RX] = in[12 + i];
            c->rTail += len; c->rNext++;
        }
        lku_raw(src, LKU_ACK, 0, c->rNext, nullptr, 0);
    }
    for (auto& c : sLku) { // lo que no se confirmo a tiempo se vuelve a mandar (desde el mas viejo)
        if (!c.on || c.closed || c.sBase == c.sSeq) continue;
        if (now - c.q[c.sBase % LKU_WIN].sent < 268111856ull * LKU_RTO_MS / 1000) continue;
        for (u32 k = c.sBase; k != c.sSeq; k++) { LkuPkt& p = c.q[k % LKU_WIN]; lku_raw(c.node, LKU_DATA, p.seq, c.rNext, p.d, p.len); p.sent = now; c.resends++; }
    }
    if (sLkuHost) { // los que se fueron de la red
        const u32 m = lkp_nodes();
        if (m) for (auto& c : sLku) if (c.on && c.node < 16 && !(m & (1u << (c.node - 1)))) c.closed = true;
    }
}
static int lku_send(int fd, const void* p, int n) {
    lku_poll();
    LkuConn* c = lku_conn(fd);
    if (!c || c->closed) { errno = EPIPE; return -1; }
    int done = 0;
    while (done < n && c->sSeq - c->sBase < LKU_WIN) {
        LkuPkt& k = c->q[c->sSeq % LKU_WIN];
        k.seq = c->sSeq; k.len = (u16)(n - done < LKU_PAY ? n - done : LKU_PAY); k.sent = svcGetSystemTick();
        memcpy(k.d, (const u8*)p + done, k.len);
        lku_raw(c->node, LKU_DATA, k.seq, c->rNext, k.d, k.len);
        c->sSeq++; done += k.len;
    }
    if (!done) { errno = EAGAIN; return -1; }
    return done;
}
static int lku_recv(int fd, void* p, int n) {
    lku_poll();
    LkuConn* c = lku_conn(fd);
    if (!c) return 0;
    const u32 have = c->rTail - c->rHead;
    if (!have) { if (c->closed) return 0; errno = EAGAIN; return -1; }
    const u32 k = have < (u32)n ? have : (u32)n;
    for (u32 i = 0; i < k; i++) ((u8*)p)[i] = c->rx[(c->rHead + i) % LKU_RX];
    c->rHead += k;
    return (int)k;
}
static void lku_end(void) {
    if (!sLkuOn) return;
#ifdef __3DS__
    if (sLkuHost) udsDestroyNetwork(); else udsDisconnectNetwork();
    udsUnbind(&sLkuBind);
    udsExit();
#else
    wiiu_uds_stop();
#endif
    sLkuOn = false; sLkuHost = false;
    memset(sLku, 0, sizeof sLku);
    logf("[local] red local cerrada\n");
#ifdef __3DS__
    log_sync();
#endif
}
static void lku_close(int fd) {
    LkuConn* c = lku_conn(fd);
    if (c) {
        if (c->resends) logf("[local] nodo %u: %lu paquetes reenviados\n", (unsigned)c->node, (unsigned long)c->resends);
        for (int i = 0; i < 3; i++) lku_raw(c->node, LKU_BYE, 0, c->rNext, nullptr, 0);
        c->on = false;
    }
    if (!sLkuHost) lku_end(); // el invitado: se sale de la red
}
// el anfitrion: crea la red y se anuncia ("PSLK" + quien es, jugando)
static bool lku_host_start(void) {
    if (sLkuOn) return true;
#ifndef __3DS__
    { u8 app[4 + LK_PEER_BYTES]; memcpy(app, "PSLK", 4); lk_put_peer(app + 4, sLkMe);
      if (!wiiu_uds_start(app, sizeof app)) return false; }
    sLkuOn = true; sLkuHost = true;
    logf("[local] red local de la Wii U: %s\n", sLkMe.name);
    return true;
#else
    Result r = udsInit(0x3000, nullptr);
    if (R_FAILED(r)) { logf("[local] udsInit: %08lx\n", (unsigned long)r); return false; }
    udsNetworkStruct net;
    udsGenerateDefaultNetworkStruct(&net, PS_UDS_WLANCOMM, PS_UDS_ID8, LKU_MAXC);
    r = udsCreateNetwork(&net, PS_UDS_PASS, sizeof PS_UDS_PASS, &sLkuBind, PS_UDS_DATACH, UDS_DEFAULT_RECVBUFSIZE);
    if (R_FAILED(r)) { logf("[local] udsCreateNetwork: %08lx\n", (unsigned long)r); udsExit(); return false; }
    u8 app[4 + LK_PEER_BYTES]; memcpy(app, "PSLK", 4); lk_put_peer(app + 4, sLkMe);
    udsSetApplicationData(app, sizeof app);
    sLkuOn = true; sLkuHost = true;
    { udsConnectionStatus cs = {}; udsGetConnectionStatus(&cs); u8 ch = 0; udsGetChannel(&ch);
      logf("[local] red local creada: %s (id %08lx id8 %u, estado %lu, canal %u)\n", sLkMe.name, (unsigned long)PS_UDS_WLANCOMM, (unsigned)PS_UDS_ID8, (unsigned long)cs.status, (unsigned)ch); }
    return true;
#endif
}
#ifdef __3DS__
// el invitado: entra a la red de ese anfitrion; el descriptor (LKU_FD) o -1
static int lku_join(const udsNetworkStruct& net) {
    Result r = 0;
    for (int t = 0; t < 5; t++) { r = udsConnectNetwork(&net, PS_UDS_PASS, sizeof PS_UDS_PASS, &sLkuBind, UDS_BROADCAST_NETWORKNODEID, UDSCONTYPE_Client, PS_UDS_DATACH, UDS_DEFAULT_RECVBUFSIZE); if (R_SUCCEEDED(r)) break; svcSleepThread(200000000LL); }
    if (R_FAILED(r)) { logf("[local] udsConnectNetwork: %08lx\n", (unsigned long)r); return -1; }
    sLkuOn = true; sLkuHost = false;
    { udsConnectionStatus cs = {}; udsGetConnectionStatus(&cs); logf("[local] conectado a la red: estado %lu, soy el nodo %u, nodos %04x\n", (unsigned long)cs.status, (unsigned)cs.cur_NetworkNodeID, (unsigned)cs.node_bitmask); }
    lku_reset(sLku[0], UDS_HOST_NETWORKNODEID);
    const u32 sid = (u32)svcGetSystemTick() | 1u; // esta sesion (el anfitrion distingue un saludo repetido de una entrada nueva)
    for (int t = 0; t < 30; t++) { // saludo: el anfitrion abre la conexion
        lku_raw(UDS_HOST_NETWORKNODEID, LKU_HELLO, sid, 0, nullptr, 0);
        const u64 t0 = svcGetSystemTick();
        while (svcGetSystemTick() - t0 < 268111856ull / 10) {
            size_t n = 0; u16 src = 0; static u8 in[UDS_DATAFRAME_MAXSIZE];
            if (R_SUCCEEDED(udsPullPacket(&sLkuBind, in, sizeof in, &n, &src)) && n) {
                static u32 sR; if (sR++ < 8) logf("[local] saludo: llego del nodo %u %lu bytes '%c%c' tipo %u\n", (unsigned)src, (unsigned long)n, in[0], in[1], (unsigned)in[2]);
                if (n >= 12 && in[0] == 'P' && in[2] == LKU_ACK) { logf("[local] dentro de la red del anfitrion\n"); return LKU_FD; }
            }
            svcSleepThread(2000000);
        }
    }
    logf("[local] el anfitrion no contesto el saludo\n");
    sLku[0].on = false;
    return -1;
}
#endif
static int lk_send(int s, const void* p, int n) { return s >= LKU_FD ? lku_send(s, p, n) : (int)send(s, p, n, 0); }
static int lk_recv(int s, void* p, int n) { return s >= LKU_FD ? lku_recv(s, p, n) : (int)recv(s, p, n, 0); }
static void lk_close(int s) { if (s >= LKU_FD) lku_close(s); else close(s); }
// anuncio: "PSLH" + quien soy (a todos); respuesta "PSLR" + quien soy (al que pregunto)
static void lk_send_hello(u32 ip, bool reply, u16 port = LK_PORT) {
    u8 m[4 + LK_PEER_BYTES];
    memcpy(m, reply ? "PSLR" : "PSLH", 4);
    lk_put_peer(m + 4, sLkMe);
    if (sLkInGame) lk_put32(m + 12, sLkMe.type | 0x100);
    struct sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(ip);
    sendto(sLkUdp, m, sizeof m, 0, (struct sockaddr*)&a, sizeof a);
}
static void lk_udp_poll(void) {
    static u64 sNextHello;
    const u64 now = svcGetSystemTick();
    if (now >= sNextHello) {
        sNextHello = now + 268111856ull;
        lk_send_hello(0xFFFFFFFFu, false);
        const long me = gethostid(); // y a la red /24 de esta consola (algunos routers no pasan 255.255.255.255)
        if (me != 0 && me != -1) lk_send_hello((ntohl((u32)me) & 0xFFFFFF00u) | 0xFFu, false);
        static int sLo = -1; if (sLo < 0) sLo = host_flag("link_prueba") == 1; // (pruebas en el emulador) tambien a esta misma PC
        if (sLo) lk_send_hello(0x7F000001u, false, LK_PORT + 1);
    }
    for (int k = 0; k < 8; k++) {
        u8 m[64];
        struct sockaddr_in from = {};
        socklen_t fl = sizeof from;
        const int n = recvfrom(sLkUdp, m, sizeof m, 0, (struct sockaddr*)&from, &fl);
        if (n < 4 + LK_PEER_BYTES) break;
        const bool hello = !memcmp(m, "PSLH", 4), rep = !memcmp(m, "PSLR", 4);
        if (!hello && !rep) continue;
        LkPeer p;
        lk_get_peer(m + 4, p);
        if (lk_same(p, sLkMe)) continue;
        const u32 ip = ntohl(from.sin_addr.s_addr);
        const u16 port = ntohs(from.sin_port);
        if (hello) lk_send_hello(ip, true, port);
        int i = 0;
        while (i < sLkNFound && !lk_same(sLkFound[i].p, p)) i++;
        if (i == sLkNFound) { if (sLkNFound >= LK_MAX_FOUND) continue; sLkNFound++; }
        sLkFound[i].p = p; sLkFound[i].ip = ip; sLkFound[i].port = port; sLkFound[i].seen = now;
        sLkFound[i].ingame = (lk_get32(m + 12) & 0x100) != 0;
        const int pi = lk_pair_index(p); // el nombre de una vinculada se mantiene al dia
        if (pi >= 0 && strcmp(sLkPairs[pi].name, p.name)) { sLkPairs[pi] = p; lk_cfg_save(); }
    }
    for (int i = 0; i < sLkNFound;) { // se fue (4 s sin oirla)
        if (now - sLkFound[i].seen > 268111856ull * 4) { sLkFound[i] = sLkFound[--sLkNFound]; continue; }
        i++;
    }
}

// TCP: pedido = "PSLQ" + comando + quien pide + datos; respuesta = estado + datos
enum { LK_PAIR = 1, LK_INFO = 2, LK_PUT = 3, LK_GET = 4, LK_UNPAIR = 5, LK_JOIN = 6, LK_CLIST = 7, LK_CPUT = 8, LK_DROP = 9, LK_CSEL = 10, LK_CSELGET = 11, LK_CGET = 12, LK_CMOVE = 13, LK_CDROP = 14, LK_DONE = 15, LK_CROM = 16 };
// la otra consola termino de mover/copiar partidas: aqui se vuelve a pedir lo que tiene (solo entonces, para no
// pedirle nada mientras esta ocupada y no atiende)
static bool sLkChanged, sLkChangedSig; // Sig: lk_wait regresa una vez para que quien espera se entere
enum { LK_SEL_N = 4 }; // Transfer Paks en los mensajes de eleccion (el 3DS usa 2)
enum { LK_OK = 0, LK_BADCODE = 1, LK_NOTLINKED = 2, LK_IOERR = 3, LK_NOSAVE = 4, LK_BUSY = 5, LK_FULL = 6, LK_INGAME = 7 };
static bool lk_host_join(int c, const LkPeer& who); // Wii U jugando: un 3DS entra como jugador (se queda con la conexion)
// barra de avance al pasar partidas (en las dos consolas): que se esta haciendo y cuanto va
static struct { bool on, shown; char l1[64], l2[64]; float base, span; } sLkBar;
static void lk_bar_draw(float frac) {
    if (!gb_screen_begin()) return;
    sLkBar.shown = true;
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    gb_bg("Link");
    gb_panel(16, 64, 288, 112, 0x101A66, 0x6088F0, 2, 240);
    gb_label(160, 76, sLkBar.l1, 0xFFD830, kUiFontSm, true);
    gb_label(160, 100, sLkBar.l2, 0xFFFFFF, kUiFontSm, true);
    gb_panel(36, 126, 248, 18, 0x080C30, 0xC8D8FF, 1, 255);
    if (frac > 0) gb_panel(38, 128, (int)(244 * frac + 0.5f) < 2 ? 2 : (int)(244 * frac + 0.5f), 14, 0x40D070, 0x40D070, 0, 255);
    char t[16]; snprintf(t, sizeof t, "%d%%", (int)(frac * 100 + 0.5f));
    gb_label(160, 152, t, 0xC8D8FF, kUiFontSm, true);
    gb_screen_end();
}
// paso de la barra: l1 (si no es nulo) y l2, desde base hasta base + span del total
static void lk_bar(const char* l1, const char* l2, float base, float span) {
    sLkBar.on = true;
    if (l1) snprintf(sLkBar.l1, sizeof sLkBar.l1, "%s", l1);
    snprintf(sLkBar.l2, sizeof sLkBar.l2, "%s", l2);
    sLkBar.base = base; sLkBar.span = span;
    lk_bar_draw(base);
}
static void lk_bar_off(void) { sLkBar.on = false; }
static bool lk_io(int s, u8* p, u32 n, bool send_) { // con espera de hasta 10 s
    const u64 limit = svcGetSystemTick() + 268111856ull * 10;
    u32 done = 0, drawn = 0;
    const bool bar = sLkBar.on && n >= 0x4000; // los datos grandes (partidas) mueven la barra
    while (done < n) {
        const int r = send_ ? lk_send(s, p + done, n - done) : lk_recv(s, p + done, n - done);
        if (r > 0) {
            done += (u32)r;
            if (bar && (done - drawn >= 0x2000 || done == n)) { drawn = done; lk_bar_draw(sLkBar.base + sLkBar.span * (float)done / (float)n); }
            continue;
        }
        if (r == 0) return false;
        if (errno != EAGAIN && errno != EWOULDBLOCK) return false;
        if (svcGetSystemTick() > limit) return false;
        gspWaitForVBlank();
    }
    return true;
}
// lado que atiende (la pantalla de la otra consola esta abierta)
// ---- cartuchos de Game Boy: se copian los que le falten a la otra consola (por nombre) ----
// Las partidas de la Consola Virtual (3DS) se mandan como "Pokemon <version> (VC).sav"; del otro lado quedan como archivo.
static void lk_cart_name(const GbEntry& e, char* out) {
    if (e.vcLow) snprintf(out, 64, "Pokemon %s (VC).sav", e.version >= 0 ? kGbVerNameEn[e.version] : "Unknown");
    else snprintf(out, 64, "%s", e.name);
}
static int lk_cart_scan(GbEntry* list) {
    int n = gb_scan_vc(list, 0);
    n = gb_scan_dir(GB_DIR, list, n);
    return gb_scan_dir(GB_BASE, list, n);
}
static int lk_cart_names(char (*names)[64]) {
    static GbEntry list[GB_MAX_LIST];
    const int n = lk_cart_scan(list);
    for (int i = 0; i < n; i++) { memset(names[i], 0, 64); lk_cart_name(list[i], names[i]); }
    return n;
}
// el archivo completo de un cartucho (la Consola Virtual se lee montandola en el Transfer Pak 1, que aqui esta libre)
static bool lk_cart_read(const GbEntry& e, u8* data, u32* size) {
    *size = 0;
    if (e.vcLow) {
        if (sGb[0].present || !gb_load(0, e)) return false;
        *size = sGb[0].fileSize; memcpy(data, sGb[0].file, *size);
        if (sGb[0].vcMounted) { archiveUnmount(kGbVcDev[0]); sGb[0].vcMounted = false; }
        free(sGb[0].file); free(sGb[0].orig); GB_FREE_ROM(sGb[0]); sGb[0] = GbSlot{};
    } else if (FILE* fp = fopen(e.path, "rb")) {
        *size = (u32)fread(data, 1, GB_MAX_FILE, fp);
        fclose(fp);
    }
    return *size >= GB_RAM_SIZE;
}
// ---- mover partidas de cartucho: alla se escribe y se revisa, y solo entonces aqui se quita (nunca quedan dos) ----
// Consola Virtual del 3DS: la partida vive en los datos guardados del juego. Al llegar se escribe ahi; al irse se vacia
// (el juego empieza sin partida). Antes de escribir, lo que habia queda en saves/<nombre>.bak: si algo falla se
// regresa; si salio bien se borra.
static u32 lk_vc_find(const char* name) { // el juego de la Consola Virtual con ese nombre de cartucho (0: no hay)
    for (const GbVcTitle& t : kGbVc) {
        char nm[64]; snprintf(nm, sizeof nm, "Pokemon %s (VC).sav", kGbVerNameEn[t.ver]);
        if (strcasecmp(nm, name) || R_FAILED(gb_vc_mount(t.low, GB_VC_SCAN))) continue;
        struct stat st;
        const bool ok = stat(GB_VC_SCAN ":/sav.dat", &st) == 0 && st.st_size >= (off_t)GB_RAM_SIZE && st.st_size <= (off_t)GB_MAX_FILE;
        archiveUnmount(GB_VC_SCAN);
        if (ok) return t.low;
    }
    return 0;
}
static bool lk_vc_put(u32 low, const char* name, const u8* data, u32 size) {
    static u8 old[GB_MAX_FILE], chk[GB_MAX_FILE];
    if (R_FAILED(gb_vc_mount(low, GB_VC_SCAN))) return false;
    const char* file = GB_VC_SCAN ":/sav.dat";
    u32 oldN = 0;
    if (FILE* f = fopen(file, "rb")) { oldN = (u32)fread(old, 1, GB_MAX_FILE, f); fclose(f); }
    char bak[200]; snprintf(bak, sizeof bak, GB_DIR "/%s.bak", name);
    mkdir(GB_DIR, 0777);
    // (un juego de la Consola Virtual que nunca se ha guardado no tiene sav.dat: se crea con la partida que llego)
    const bool fresh = oldN == 0;
    bool ok = fresh || (oldN == size && gb_write_file(bak, old, oldN));
    if (!ok) { archiveUnmount(GB_VC_SCAN); logf("[link] %s: la Consola Virtual mide %lu, llegaron %lu (o sin respaldo): no se toca\n", name, (unsigned long)oldN, (unsigned long)size); return false; }
    auto put = [&](const u8* d) {
        FILE* f = fopen(file, fresh ? "wb" : "r+b");
        bool w = f && fwrite(d, 1, size, f) == size;
        if (f && fclose(f) != 0) w = false;
        if (w && R_FAILED(archiveCommitSaveData(GB_VC_SCAN))) w = false;
        FILE* r = w ? fopen(file, "rb") : nullptr;
        w = r && fread(chk, 1, size, r) == size && !memcmp(chk, d, size);
        if (r) fclose(r);
        return w;
    };
    ok = put(data);
    if (!ok && fresh) { remove(file); archiveCommitSaveData(GB_VC_SCAN); logf("[link] %s: no se pudo crear la partida en la Consola Virtual\n", name); }
    else if (!ok) { const bool back = put(old); logf("[link] %s: no se pudo escribir en la Consola Virtual (%s)\n", name, back ? "quedo la anterior" : "la anterior esta en el .bak"); if (back) remove(bak); }
    else remove(bak);
    archiveUnmount(GB_VC_SCAN);
    return ok;
}
static bool lk_cart_find(const char* name, GbEntry* out) { // el cartucho de aqui con ese nombre
    static GbEntry list[GB_MAX_LIST];
    const int n = lk_cart_scan(list);
    for (int i = 0; i < n; i++) {
        char nm[64]; memset(nm, 0, sizeof nm); lk_cart_name(list[i], nm);
        if (!strcasecmp(nm, name)) { *out = list[i]; return true; }
    }
    return false;
}
static bool lk_name_ok(const char* name) {
    const char* dot = strrchr(name, '.');
    return name[0] && !strchr(name, '/') && !strchr(name, '\\') && !strstr(name, "..") && dot && gb_is_save_ext(dot);
}
// llega una partida de cartucho: reemplaza la de aqui con el mismo nombre (se avisa antes al usuario)
static bool lk_put_cart(const char* name, const u8* data, u32 size, u32 sum) {
    if (!lk_name_ok(name) || lk_sum(data, size) != sum) return false;
    if (const u32 low = lk_vc_find(name)) {
        const bool ok = lk_vc_put(low, name, data, size);
        if (ok) logf("[link] partida recibida en la Consola Virtual: %s\n", name);
        return ok;
    }
    char path[200], tmp[210], bak[210];
    GbEntry e;
    if (lk_cart_find(name, &e) && !e.vcLow) snprintf(path, sizeof path, "%s", e.path);
    else snprintf(path, sizeof path, GB_DIR "/%s", name);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    snprintf(bak, sizeof bak, "%s.mov", path); // no .bak: ese nombre lo usa la copia de la partida original
    mkdir(GB_DIR, 0777);
    remove(tmp);
    bool ok = gb_write_file(tmp, data, size);
    if (ok) {
        static u8 chk[GB_MAX_FILE];
        FILE* g = fopen(tmp, "rb");
        ok = g && fread(chk, 1, size, g) == size && lk_sum(chk, size) == sum;
        if (g) fclose(g);
    }
    if (!ok) { remove(tmp); logf("[link] no se pudo escribir %s: la de aqui se queda\n", name); return false; }
    bool had = false;
    if (FILE* f = fopen(path, "rb")) { fclose(f); had = true; remove(bak); if (rename(path, bak) != 0) { remove(tmp); return false; } }
    if (rename(tmp, path) != 0) { if (had) rename(bak, path); remove(tmp); return false; }
    if (had) remove(bak);
    logf("[link] partida recibida: %s (%lu bytes)\n", name, (unsigned long)size);
    return true;
}
// la partida de cartucho ya quedo en la otra consola: aqui se quita (solo si es la misma que se mando)
static bool lk_drop_cart(const char* name, u32 sum) {
    static u8 data[GB_MAX_FILE];
    GbEntry e;
    u32 size = 0;
    if (!lk_cart_find(name, &e) || !lk_cart_read(e, data, &size) || lk_sum(data, size) != sum) { logf("[link] %s cambio o no esta: no se quita\n", name); return false; }
    bool ok;
    if (e.vcLow) { memset(data, 0, size); ok = lk_vc_put(e.vcLow, name, data, size); } // el juego de la Consola Virtual queda sin partida
    else {
        char bak[210]; snprintf(bak, sizeof bak, "%s.mov", e.path);
        remove(bak);
        ok = rename(e.path, bak) == 0;
        if (ok) remove(bak);
    }
    if (ok) logf("[link] %s quitada de aqui (ya esta en la otra consola)\n", name);
    return ok;
}
static bool lk_write_cart(const char* name, const u8* data, u32 size, u32 sum) {
    const char* dot = strrchr(name, '.');
    if (!name[0] || strchr(name, '/') || strchr(name, '\\') || strstr(name, "..") || !dot || !gb_is_save_ext(dot)) return false;
    if (lk_sum(data, size) != sum) return false;
    char path[200], tmp[210];
    snprintf(path, sizeof path, GB_DIR "/%s", name);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    mkdir(GB_DIR, 0777);
    if (FILE* f = fopen(path, "rb")) { fclose(f); return true; } // ya estaba: no se toca
    FILE* f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, size, f) == size;
    fclose(f);
    if (ok) {
        static u8 chk[GB_MAX_FILE];
        FILE* g = fopen(tmp, "rb");
        ok = g && fread(chk, 1, size, g) == size && lk_sum(chk, size) == sum;
        if (g) fclose(g);
    }
    if (!ok || rename(tmp, path) != 0) { remove(tmp); logf("[link] no se pudo escribir el cartucho %s\n", name); return false; }
    logf("[link] cartucho recibido: %s (%lu bytes)\n", name, (unsigned long)size);
    return true;
}

static bool lk_serve(int c) {
    if (c < LKU_FD) lk_nonblock(c);
    u8 h[8 + LK_PEER_BYTES];
    if (!lk_io(c, h, sizeof h, false) || memcmp(h, "PSLQ", 4)) return false;
    const u32 cmd = lk_get32(h + 4);
    LkPeer who;
    lk_get_peer(h + 8, who);
    u8 r[8 + LK_PEER_BYTES + 12] = {};
    char t[64];
    if (cmd == LK_JOIN) {
        if (sLkInGame) return lk_host_join(c, who);
        lk_put32(r, LK_BUSY); lk_io(c, r, 4, true); // en la pantalla de inicio: primero hay que empezar el juego
        return false;
    }
    if (sLkInGame) { // jugando: la partida no se puede cambiar ni vincular desde aqui
        lk_put32(r, cmd == LK_INFO ? LK_INGAME : LK_BUSY); lk_io(c, r, 4, true);
        return false;
    }
    if (cmd == LK_PAIR) {
        u8 code[4];
        if (!lk_io(c, code, 4, false)) return false;
        if (lk_get32(code) != sLkCode) { lk_put32(r, LK_BADCODE); lk_io(c, r, 4, true); lk_note("Wrong code typed on the other console"); return false; }
        if (lk_pair_index(who) < 0 && sLkNPairs < LK_MAX_PAIRS) { sLkPairs[sLkNPairs++] = who; lk_cfg_save(); }
        lk_put32(r, LK_OK);
        lk_put_peer(r + 4, sLkMe);
        lk_io(c, r, 4 + LK_PEER_BYTES, true);
        snprintf(t, sizeof t, "Linked with %s", who.name); lk_note(t);
        return false;
    }
    if (lk_pair_index(who) < 0) { lk_put32(r, LK_NOTLINKED); lk_io(c, r, 4, true); return false; }
    if (cmd == LK_UNPAIR) { // la otra consola se desvinculo: aqui tambien
        const int pi = lk_pair_index(who);
        sLkPairs[pi] = sLkPairs[--sLkNPairs];
        lk_cfg_save();
        lk_put32(r, LK_OK); lk_io(c, r, 4, true);
        snprintf(t, sizeof t, "%s unlinked", who.name); lk_note(t);
        return false;
    }
    if (cmd == LK_INFO) {
        const LkSave s = lk_my_save();
        lk_put32(r, LK_OK); lk_put32(r + 4, s.exists); lk_put32(r + 8, s.sum); lk_put32(r + 12, s.when);
        lk_io(c, r, 16, true);
    } else if (cmd == LK_PUT) {
        u8 w[8];
        snprintf(t, sizeof t, "%.16s is moving saves here", who.name);
        lk_bar(t, "Receiving Pokemon Stadium...", 0, 0.8f);
        if (!lk_io(c, w, 8, false) || !lk_io(c, sLkBuf, LK_SAVE_SIZE, false)) { lk_bar_off(); return false; }
        lk_bar(nullptr, "Checking and saving Pokemon Stadium...", 0.9f, 0);
        const bool ok = lk_write_save(sLkBuf, lk_get32(w), lk_get32(w + 4));
        lk_bar_off();
        lk_put32(r, ok ? LK_OK : LK_IOERR);
        lk_io(c, r, 4, true);
        snprintf(t, sizeof t, ok ? "Save received from %s" : "Could not write the save from %s", who.name); lk_note(t);
    } else if (cmd == LK_DROP) {
        u8 w[4];
        if (!lk_io(c, w, 4, false)) return false;
        const bool ok = lk_drop_save(lk_get32(w));
        lk_put32(r, ok ? LK_OK : LK_IOERR); lk_io(c, r, 4, true);
        if (ok) { snprintf(t, sizeof t, "Save moved to %s", who.name); lk_note(t); }
    } else if (cmd == LK_CLIST) { // los cartuchos que ya hay aqui (por nombre)
        static char names[GB_MAX_LIST][64];
        const int n = lk_cart_names(names);
        lk_put32(r, LK_OK); lk_put32(r + 4, (u32)n);
        if (lk_io(c, r, 8, true)) lk_io(c, (u8*)names, (u32)n * 64, true);
    } else if (cmd == LK_CPUT) { // un cartucho que no estaba: se escribe y se revisa
        u8 w[72];
        static u8 data[GB_MAX_FILE];
        if (!lk_io(c, w, sizeof w, false)) return false;
        char name[65]; memcpy(name, w, 64); name[64] = 0;
        const u32 size = lk_get32(w + 64), sum = lk_get32(w + 68);
        snprintf(t, sizeof t, "%.16s is copying cartridges here", who.name);
        char l2[64]; snprintf(l2, sizeof l2, "Receiving %.40s...", name);
        lk_bar(t, l2, 0, 1);
        if (size < GB_RAM_SIZE || size > GB_MAX_FILE || !lk_io(c, data, size, false)) { lk_bar_off(); return false; }
        const bool ok = lk_write_cart(name, data, size, sum);
        lk_bar_off();
        lk_put32(r, ok ? LK_OK : LK_IOERR); lk_io(c, r, 4, true);
        if (ok) { snprintf(t, sizeof t, "Cartridge received: %.24s", name); lk_note(t); }
    } else if (cmd == LK_CSEL) { // partidas que llegaron y alla estaban elegidas: aqui quedan elegidas (mismo Transfer Pak)
        u8 w[LK_SEL_N * 64];
        if (!lk_io(c, w, sizeof w, false)) return false;
        for (int s = 0; s < GB_SLOTS && s < LK_SEL_N; s++) if (w[s * 64]) { memcpy(sLkSelect[s], w + s * 64, 63); sLkSelect[s][63] = 0; sLkPickGone[s] = false; }
        lk_put32(r, LK_OK); lk_io(c, r, 4, true);
    } else if (cmd == LK_CSELGET) { // estas partidas se fueron de aqui: las que estaban elegidas se quitan y se le dice donde
        u8 w[4];
        static char moved[GB_MAX_LIST][64];
        if (!lk_io(c, w, 4, false)) return false;
        const u32 n = lk_get32(w);
        if (n > GB_MAX_LIST || !lk_io(c, (u8*)moved, n * 64, false)) return false;
        static u8 out[4 + LK_SEL_N * 64];
        memset(out, 0, sizeof out);
        lk_put32(out, LK_OK);
        bool gone[GB_SLOTS] = {};
        for (int s = 0; s < GB_SLOTS && s < LK_SEL_N; s++)
            for (u32 i = 0; i < n && sLkPickName[s][0]; i++) if (!strncasecmp(moved[i], sLkPickName[s], 64)) { memcpy(out + 4 + s * 64, sLkPickName[s], 64); gone[s] = true; }
        if (lk_io(c, out, sizeof out, true)) for (int s = 0; s < GB_SLOTS; s++) if (gone[s]) sLkPickGone[s] = true;
    } else if (cmd == LK_CMOVE) { // una partida de cartucho que se mueve aqui
        u8 w[72];
        static u8 data[GB_MAX_FILE];
        if (!lk_io(c, w, sizeof w, false)) return false;
        char name[65]; memcpy(name, w, 64); name[64] = 0;
        const u32 size = lk_get32(w + 64), sum = lk_get32(w + 68);
        snprintf(t, sizeof t, "%.16s is moving saves here", who.name);
        char l2[64]; snprintf(l2, sizeof l2, "Receiving %.40s...", name);
        lk_bar(t, l2, 0, 0.8f);
        if (size < GB_RAM_SIZE || size > GB_MAX_FILE || !lk_io(c, data, size, false)) { lk_bar_off(); return false; }
        snprintf(l2, sizeof l2, "Checking and saving %.34s...", name);
        lk_bar(nullptr, l2, 0.9f, 0);
        const bool ok = lk_put_cart(name, data, size, sum);
        lk_bar_off();
        lk_put32(r, ok ? LK_OK : LK_IOERR); lk_io(c, r, 4, true);
        snprintf(t, sizeof t, ok ? "Save received: %.30s" : "Could not write %.26s", name); lk_note(t);
    } else if (cmd == LK_CDROP) { // ya quedo en la otra consola: aqui se quita
        u8 w[68];
        if (!lk_io(c, w, sizeof w, false)) return false;
        char name[65]; memcpy(name, w, 64); name[64] = 0;
        const bool ok = lk_drop_cart(name, lk_get32(w + 64));
        lk_put32(r, ok ? LK_OK : LK_IOERR); lk_io(c, r, 4, true);
        for (int s = 0; s < GB_SLOTS && ok; s++) if (sLkPickName[s][0] && !strcasecmp(sLkPickName[s], name)) sLkPickGone[s] = true;
        if (ok) { snprintf(t, sizeof t, "Moved to %.12s: %.24s", who.name, name); lk_note(t); }
    } else if (cmd == LK_CROM) { // la ROM de un cartucho de la Consola Virtual (para el GB Tower de la Wii U)
        u8 w[72];
        if (!lk_io(c, w, sizeof w, false)) return false;
        char name[65]; memcpy(name, w, 64); name[64] = 0;
        const u32 size = lk_get32(w + 64), sum = lk_get32(w + 68);
#ifdef __3DS__
        (void)size; (void)sum;
        lk_put32(r, LK_OK); lk_io(c, r, 4, true); // el 3DS no tiene GB Tower: no la ocupa
#else
        if (!lk_name_ok(name)) { lk_put32(r, LK_IOERR); lk_io(c, r, 4, true); return false; }
        char path[200], tmp[210];
        snprintf(path, sizeof path, GB_DIR "/%.*s.gbc", (int)(strrchr(name, '.') - name), name);
        struct stat st;
        const bool have = stat(path, &st) == 0 && st.st_size >= 0x8000;
        if (!size) { lk_put32(r, have ? LK_OK : LK_NOSAVE); lk_io(c, r, 4, true); return false; } // la pregunta: ya esta?
        if (size < 0x8000 || size > 0x800000) { lk_put32(r, LK_IOERR); lk_io(c, r, 4, true); return false; }
        u8* data = (u8*)malloc(size);
        if (!data) { lk_put32(r, LK_IOERR); lk_io(c, r, 4, true); return false; }
        snprintf(t, sizeof t, "%.16s is copying cartridges here", who.name);
        char l2[64]; snprintf(l2, sizeof l2, "Receiving the ROM of %.32s...", name);
        lk_bar(t, l2, 0, 1);
        bool ok = lk_io(c, data, size, false) && lk_sum(data, size) == sum;
        if (ok) {
            snprintf(tmp, sizeof tmp, "%s.tmp", path);
            mkdir(GB_DIR, 0777);
            ok = gb_write_file(tmp, data, size);
            if (ok) { remove(path); ok = rename(tmp, path) == 0; }
            if (!ok) remove(tmp);
        }
        free(data);
        lk_bar_off();
        lk_put32(r, ok ? LK_OK : LK_IOERR); lk_io(c, r, 4, true);
        logf("[link] ROM de %s: %s (%lu bytes)\n", name, ok ? "recibida" : "NO se pudo escribir", (unsigned long)size);
        if (ok) { snprintf(t, sizeof t, "ROM received: %.28s", name); lk_note(t); }
#endif
    } else if (cmd == LK_DONE) {
        lk_put32(r, LK_OK); lk_io(c, r, 4, true);
        sLkChanged = sLkChangedSig = true;
    } else if (cmd == LK_CGET) { // la otra consola no tiene este cartucho: se le manda
        u8 w[64];
        if (!lk_io(c, w, 64, false)) return false;
        char name[65]; memcpy(name, w, 64); name[64] = 0;
        static GbEntry list[GB_MAX_LIST];
        static u8 data[GB_MAX_FILE];
        const int n = lk_cart_scan(list);
        u32 size = 0;
        bool found = false;
        for (int i = 0; i < n && !found; i++) {
            char nm[64]; memset(nm, 0, sizeof nm); lk_cart_name(list[i], nm);
            if (!strcasecmp(nm, name)) found = lk_cart_read(list[i], data, &size);
        }
        if (!found) { lk_put32(r, LK_IOERR); lk_io(c, r, 4, true); return false; }
        lk_put32(r, LK_OK); lk_put32(r + 4, size); lk_put32(r + 8, lk_sum(data, size));
        snprintf(t, sizeof t, "%.16s is taking saves", who.name);
        char l2[64]; snprintf(l2, sizeof l2, "Sending %.44s...", name);
        lk_bar(t, l2, 0, 1);
        if (lk_io(c, r, 12, true) && lk_io(c, data, size, true)) { snprintf(t, sizeof t, "Sent to %.14s: %.24s", who.name, name); lk_note(t); }
        lk_bar_off();
    } else if (cmd == LK_GET) {
        if (!lk_read_save(sLkBuf)) { lk_put32(r, LK_NOSAVE); lk_io(c, r, 4, true); return false; }
        lk_put32(r, LK_OK); lk_put32(r + 4, lk_read_when()); lk_put32(r + 8, lk_sum(sLkBuf, LK_SAVE_SIZE));
        snprintf(t, sizeof t, "%.16s is taking saves", who.name);
        lk_bar(t, "Sending Pokemon Stadium...", 0, 1);
        if (lk_io(c, r, 12, true) && lk_io(c, sLkBuf, LK_SAVE_SIZE, true)) { snprintf(t, sizeof t, "Save sent to %s", who.name); lk_note(t); }
        lk_bar_off();
    }
    return false;
}

static void lk_tcp_poll(void) {
    struct sockaddr_in from = {};
    socklen_t fl = sizeof from;
    const int c = accept(sLkTcp, (struct sockaddr*)&from, &fl);
    if (c < 0) return;
    const u64 t0 = svcGetSystemTick();
    if (!lk_serve(c)) close(c);
    const u32 ms = (u32)((svcGetSystemTick() - t0) * 1000ull / 268111856ull);
    if (ms > 1000) logf("[link] un pedido de la otra consola tardo %lu ms en atenderse\n", (unsigned long)ms);
}
// lado que pide
static int lk_connect(u32 ip, u16 port) {
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(ip);
    if (connect(s, (struct sockaddr*)&a, sizeof a) < 0) { close(s); return -1; }
    return s;
}
static int lk_request(const LkFound& f, u32 cmd, const u8* extra, u32 extraN, u8* resp, u32 respN, const u8* big = nullptr, u8* bigIn = nullptr) {
    const int s = lk_connect(f.ip, f.port);
    if (s < 0) return -1;
    lk_nonblock(s);
    u8 h[8 + LK_PEER_BYTES];
    memcpy(h, "PSLQ", 4); lk_put32(h + 4, cmd); lk_put_peer(h + 8, sLkMe);
    int st = -1;
    if (lk_io(s, h, sizeof h, true) && (!extraN || lk_io(s, (u8*)extra, extraN, true)) && (!big || lk_io(s, (u8*)big, LK_SAVE_SIZE, true))) {
        if (lk_io(s, resp, 4, false)) {
            st = (int)lk_get32(resp);
            if (st == LK_OK && respN > 4 && !lk_io(s, resp + 4, respN - 4, false)) st = -1;
            if (st == LK_OK && bigIn && !lk_io(s, bigIn, LK_SAVE_SIZE, false)) st = -1;
        }
    }
    close(s);
    if (st != LK_OK) logf("[link] pedido %lu a %s: %d\n", (unsigned long)cmd, f.p.name, st);
    return st;
}

// ---- pantallas ----
static void lk_btn(int x, int y, int w, int h, const char* text, u32 fill, u32 border) {
    gb_panel(x, y, w, h, fill, border, 1, 235);
    gb_label(x + w / 2, y + h / 2 - 7, text, 0xFFFFFF, kUiFontSm, true);
}
static void lk_when_text(char* t, size_t n, u32 when) {
    if (!when) { snprintf(t, n, "date unknown"); return; }
    const time_t tt = (time_t)when; struct tm tmv; localtime_r(&tt, &tmv);
    snprintf(t, n, "%04d-%02d-%02d %02d:%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
}
static void lk_save_panel(int x, const char* who, const LkSave& s, bool same) {
    gb_panel(x, 52, 148, 84, 0x101A66, 0x6088F0, 1, 235);
    gb_label(x + 74, 58, who, 0xFFD830, kUiFontSm, true);
    if (!s.exists) { gb_label(x + 74, 86, "No save", 0xC8D8FF, kUiFontSm, true); return; }
    char t[40];
    gb_label(x + 74, 80, "Last saved", 0xC8D8FF, kUiFontSm, true);
    lk_when_text(t, sizeof t, s.when);
    gb_label(x + 74, 96, t, 0xFFFFFF, kUiFontSm, true);
    if (same) gb_label(x + 74, 114, "Same as the other", 0x80E8A0, kUiFontSm, true);
}
// espera un toque o boton; regresa las teclas (con KEY_TOUCH las coordenadas en tp)
static u32 lk_wait(touchPosition* tp, bool serve) {
    for (;;) {
        if (serve) {
            lk_udp_poll(); lk_tcp_poll();
            if (sLkBar.shown) { sLkBar.shown = false; return 0; } // se pinto la barra: volver a dibujar
            if (sLkChangedSig) { sLkChangedSig = false; return 0; } // la otra consola termino: quien llama vuelve a pedir lo que tiene
        }
        hidScanInput();
        const u32 k = hidKeysDown();
        if (k & KEY_TOUCH) hidTouchRead(tp);
        if (k) return k;
        gspWaitForVBlank();
    }
}
// mientras se muestran tambien se atiende a la otra consola (si no, sus pedidos se quedarian sin respuesta)
static bool lk_confirm(const char* l1, const char* l2) {
    for (;;) {
        if (gb_screen_begin()) {
            gb_bg("Link");
            gb_panel(12, 36, 296, 138, 0x601818, 0xFFA096, 2, 240);
            gb_label(160, 44, "Warning", 0xFFD830, kUiFontSm, true);
            gb_label(160, 66, l1, 0xFFFFFF, kUiFontSm, true);
            gb_label(160, 84, l2, 0xFFFFFF, kUiFontSm, true);
            gb_label(160, 110, "A save can get corrupted if the copy", 0xFFC8C0, kUiFontSm, true);
            gb_label(160, 126, "fails: back up your saves first.", 0xFFC8C0, kUiFontSm, true);
            gb_label(160, 148, "(The copy is checked before replacing.)", 0xC8D8FF, kUiFontSm, true);
            gb_button(8, 182, 148, 50, "B", 0x802020, "Cancel", 0x1C2C90, 0x6088F0);
            gb_button(164, 182, 148, 50, "A", 0x0C7028, "Overwrite", 0x189040, 0xA8F4C0);
            gb_screen_end();
        }
        for (;;) {
            touchPosition tp = {};
            const u32 k = lk_wait(&tp, true);
            if (!k) { if (sLkChanged) return false; break; } // la otra consola cambio algo: se cancela (se vuelve a ver que hay)
            if (k & KEY_A) return true;
            if (k & KEY_B) return false;
            if ((k & KEY_TOUCH) && tp.py >= 182) return tp.px >= 160;
        }
    }
}
static void lk_message(const char* l1, const char* l2) {
    for (;;) {
        if (gb_screen_begin()) {
            gb_bg("Link");
            gb_panel(16, 70, 288, 80, 0x101A66, 0x6088F0, 2, 240);
            gb_label(160, 88, l1, 0xFFFFFF, kUiFontSm, true);
            if (l2) gb_label(160, 112, l2, 0xC8D8FF, kUiFontSm, true);
            gb_button(84, 182, 152, 50, "A", 0x0C7028, "OK", 0x189040, 0xA8F4C0);
            gb_screen_end();
        }
        for (;;) {
            touchPosition tp = {};
            const u32 k = lk_wait(&tp, true);
            if (!k) { if (sLkChanged) return; break; }
            if (k & (KEY_A | KEY_B | KEY_TOUCH)) return;
        }
    }
}
// escribir el codigo de la otra consola (teclado de numeros)
static bool lk_enter_code(const char* who, u32* out) {
    char d[5] = "";
    int n = 0;
    for (;;) {
        if (gb_screen_begin()) {
            gb_bg("Link");
            char t[48]; snprintf(t, sizeof t, "Code shown on %s", who);
            gb_label(160, 40, t, 0xC8D8FF, kUiFontSm, true);
            char shown[16]; snprintf(shown, sizeof shown, "%c %c %c %c", n > 0 ? d[0] : '_', n > 1 ? d[1] : '_', n > 2 ? d[2] : '_', n > 3 ? d[3] : '_');
            gb_label(160, 58, shown, 0xFFFFFF, kUiFontSm, true);
            for (int i = 0; i < 12; i++) {
                const int x = 50 + (i % 3) * 76, y = 82 + (i / 3) * 38;
                static const char* const kKeys[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "<", "0", "X" };
                lk_btn(x, y, 70, 34, kKeys[i], i == 9 || i == 11 ? 0x601818 : 0x1C2C90, 0x6088F0);
            }
            gb_screen_end();
        }
        touchPosition tp = {};
        const u32 k = lk_wait(&tp, true);
        if (k & KEY_B) return false;
        if (k & KEY_TOUCH) {
            const int col = (tp.px - 50) / 76, row = (tp.py - 82) / 38;
            if (tp.px < 50 || col > 2 || tp.py < 82 || row > 3) continue;
            const int i = row * 3 + col;
            if (i == 11) return false;
            if (i == 9) { if (n > 0) n--; continue; }
            if (n < 4) d[n++] = i == 10 ? '0' : (char)('1' + i);
            if (n == 4) { *out = (u32)atoi(d); return true; }
        }
    }
}
// con una consola vinculada: comparar y copiar
// mientras se pasa la partida (la pantalla no se mueve hasta que acaba)
static void lk_busy(const char* t) {
    if (!gb_screen_begin()) return;
    gb_bg("Link");
    gb_panel(40, 90, 240, 50, 0x101A66, 0x6088F0, 2, 240);
    gb_label(160, 108, t, 0xFFFFFF, kUiFontSm, true);
    gb_screen_end();
}
// pedir con datos de tamano libre (cartuchos)
static int lk_request_n(const LkFound& f, u32 cmd, const u8* extra, u32 extraN, const u8* data, u32 dataN, u8* resp, u32 respN, int* keep = nullptr) {
    const int s = lk_connect(f.ip, f.port);
    if (s < 0) return -1;
    lk_nonblock(s);
    u8 h[8 + LK_PEER_BYTES];
    memcpy(h, "PSLQ", 4); lk_put32(h + 4, cmd); lk_put_peer(h + 8, sLkMe);
    int st = -1;
    if (lk_io(s, h, sizeof h, true) && (!extraN || lk_io(s, (u8*)extra, extraN, true)) && (!dataN || lk_io(s, (u8*)data, dataN, true)) && lk_io(s, resp, 4, false)) {
        st = (int)lk_get32(resp);
        if (st == LK_OK && respN > 4 && !lk_io(s, resp + 4, respN - 4, false)) st = -1;
    }
    if (keep && st == LK_OK) *keep = s; else close(s);
    if (st != LK_OK) logf("[link] pedido %lu a %s: %d\n", (unsigned long)cmd, f.p.name, st);
    return st;
}
#ifdef __3DS__
// Leer la RomFS de otro titulo instalado. fs:USER la niega (d9004676) aunque la app tenga todos los permisos: el bloqueo
// esta en el propio fs. FSPXI (la via entre fs y Process9) no lo tiene, y Process9 descifra el contenido; Luma3DS deja
// usarla con svcControlService (0xB0) robando una sesion de PxiFS0, como hace Checkpoint. Los juegos de Pokemon de la
// Consola Virtual usan semilla (seed): se pide a fs con GetSeed y va en la ruta. Adaptado de 3dssavesync
// (programgames y colaboradores, licencia MIT): 3ds/source/titles3ds.c, title_rom_header.
static Result __attribute__((naked)) lk_svc_control_service(u32 op, Handle* out, const char* name) {
    __asm__ volatile("svc 0xB0\n\tbx lr");
}
static Result lk_pxi_read(Handle h, FSPXI_File f, u64 offset, void* buffer, u32 size) { // en bloques de 0x1000 alineados
    const u64 start = offset & ~0xFFFULL;
    const u32 length = (u32)((offset + size - start + 0xFFF) & ~0xFFFULL);
    u8* bounce = (u8*)memalign(0x1000, length);
    u32 got = 0;
    Result r = bounce ? FSPXI_ReadFile(h, f, &got, start, bounce, length) : (Result)-2;
    if (R_SUCCEEDED(r) && got >= offset + size - start) memcpy(buffer, bounce + (offset - start), size);
    else if (R_SUCCEEDED(r)) r = -1;
    free(bounce);
    return r;
}
static u32 lk_le32(const u8* p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
// El primer archivo de rom/ en la RomFS (nivel 3, 3dbrew "RomFS"); regresa el buffer (malloc) o null
static u8* lk_rom_from_romfs(Handle h, FSPXI_File f, u32* outSize) {
    u8 b[0x60];
    u64 level3 = 0;
    if (R_FAILED(lk_pxi_read(h, f, 0, b, 0x60))) { logf("[link] RomFS: no se pudo leer el encabezado\n"); return nullptr; }
    if (!memcmp(b, "IVFC", 4)) {
        const u64 block = 1ULL << (lk_le32(b + 0x4C) & 31);
        level3 = (0x60 + lk_le32(b + 0x08) + block - 1) / block * block;
    }
    if (R_FAILED(lk_pxi_read(h, f, level3, b, 0x28))) { logf("[link] RomFS: nivel 3 ilegible\n"); return nullptr; }
    const u32 dirMeta = lk_le32(b + 0x0C), fileMeta = lk_le32(b + 0x1C), fileData = lk_le32(b + 0x24);
    if (R_FAILED(lk_pxi_read(h, f, level3 + dirMeta, b, 0x18))) return nullptr;
    u32 d;
    for (d = lk_le32(b + 0x08); d != 0xFFFFFFFF; d = lk_le32(b + 0x04)) { // carpetas de la raiz
        if (R_FAILED(lk_pxi_read(h, f, level3 + dirMeta + d, b, 0x20))) return nullptr;
        if (lk_le32(b + 0x14) == 6 && !memcmp(b + 0x18, "r\0o\0m\0", 6)) break;
    }
    if (d == 0xFFFFFFFF || (d = lk_le32(b + 0x0C)) == 0xFFFFFFFF) { logf("[link] RomFS: no hay rom/\n"); return nullptr; }
    if (R_FAILED(lk_pxi_read(h, f, level3 + fileMeta + d, b, 0x20))) return nullptr;
    const u64 off = lk_le32(b + 0x08) | (u64)lk_le32(b + 0x0C) << 32;
    const u64 size = lk_le32(b + 0x10) | (u64)lk_le32(b + 0x14) << 32;
    if (size < 0x8000 || size > 0x800000) { logf("[link] RomFS: la ROM mide %llu\n", (unsigned long long)size); return nullptr; }
    u8* rom = (u8*)malloc((size_t)size);
    if (!rom) return nullptr;
    for (u64 at = 0; at < size; at += 0x10000) {
        const u32 n = (u32)(size - at < 0x10000 ? size - at : 0x10000);
        if (R_FAILED(lk_pxi_read(h, f, level3 + fileData + off + at, rom + at, n))) { logf("[link] RomFS: lectura fallida en %llu\n", (unsigned long long)at); free(rom); return nullptr; }
    }
    *outSize = (u32)size;
    return rom;
}
static Result lk_title_seed(u64 id, u32* seed) { // fs:USER GetSeed (0x087B0080); 0xC8804464: el titulo no usa semilla
    u32* cmd = getThreadCommandBuffer();
    cmd[0] = 0x087B0080; cmd[1] = (u32)id; cmd[2] = (u32)(id >> 32);
    Result r = svcSendSyncRequest(*fsGetSessionHandle());
    if (R_FAILED(r)) return r;
    if (R_FAILED(r = (Result)cmd[1])) return r;
    memcpy(seed, cmd + 2, 16);
    return 0;
}
static u8* lk_vc_read_rom(u64 tid, u32* size) {
    *size = 0;
    s64 ver;
    if (R_FAILED(svcGetSystemInfo(&ver, 0x10000, 0))) { logf("[link] sin Luma3DS: no se puede leer la ROM del juego\n"); return nullptr; }
    // ruta del titulo: acceso 0, contenido 0, RomFS, mascara de tipos de contenido 0x3F, semilla (16 bytes)
    u32 archive[4] = { (u32)tid, (u32)(tid >> 32), MEDIATYPE_SD, 0 }, file[9] = { 0, 0, 0, 0x3F, 0, 0, 0, 0, 0 };
    Result r = lk_title_seed(tid, file + 5);
    if (R_FAILED(r) && r != (Result)0xC8804464) { logf("[link] semilla de %016llx: %08lx\n", (unsigned long long)tid, (unsigned long)r); return nullptr; }
    Handle h;
    if (R_FAILED(r = lk_svc_control_service(0, &h, "PxiFS0"))) { logf("[link] PxiFS0: %08lx\n", (unsigned long)r); return nullptr; }
    u8* rom = nullptr;
    FSPXI_Archive a;
    FSPXI_File f;
    if (R_FAILED(r = FSPXI_OpenArchive(h, &a, ARCHIVE_SAVEDATA_AND_CONTENT, (FS_Path){ PATH_BINARY, sizeof archive, archive })))
        logf("[link] titulo %016llx: OpenArchive %08lx\n", (unsigned long long)tid, (unsigned long)r);
    else {
        if (R_FAILED(r = FSPXI_OpenFile(h, &f, a, (FS_Path){ PATH_BINARY, sizeof file, file }, FS_OPEN_READ, 0)))
            logf("[link] titulo %016llx: OpenFile %08lx\n", (unsigned long long)tid, (unsigned long)r);
        else { rom = lk_rom_from_romfs(h, f, size); FSPXI_CloseFile(h, f); }
        FSPXI_CloseArchive(h, a);
    }
    svcCloseHandle(h);
    return rom;
}
#endif
// La ROM de un cartucho de la Consola Virtual: va dentro del titulo instalado (RomFS, carpeta rom/). Se manda a la
// otra consola si no la tiene (la Wii U la usa en el GB Tower, junto a la partida con el mismo nombre).
static bool lk_send_rom(const LkFound& f, const GbEntry& e, const char* name) {
#ifdef __3DS__
    if (!e.vcLow) return false;
    u8 w[72], rr[4]; memset(w, 0, sizeof w); memcpy(w, name, 64);
    if (lk_request_n(f, LK_CROM, w, sizeof w, nullptr, 0, rr, 4) != LK_NOSAVE) return false; // ya la tiene (o no la ocupa)
    const u64 tid = 0x0004000000000000ull | e.vcLow;
    u32 size = 0;
    u8* rom = lk_vc_read_rom(tid, &size);
    logf("[link] ROM de %s: %s (%lu bytes)\n", name, rom ? "leida del juego instalado" : "no se pudo leer", (unsigned long)size);
    if (!size) return false;
    lk_put32(w + 64, size); lk_put32(w + 68, lk_sum(rom, size));
    char l2[64]; snprintf(l2, sizeof l2, "Sending the ROM of %.34s...", name);
    lk_bar(nullptr, l2, 0, 1);
    const int st = lk_request_n(f, LK_CROM, w, sizeof w, rom, size, rr, 4);
    free(rom);
    logf("[link] ROM de %s a %s: %s\n", name, f.p.name, st == LK_OK ? "mandada" : "fallo");
    return st == LK_OK;
#else
    (void)f; (void)e; (void)name;
    return false;
#endif
}
static void lk_copy_carts(const LkFound& f) {
    static char theirs[GB_MAX_LIST][64];
    static GbEntry list[GB_MAX_LIST];
    lk_busy("Copying cartridges...");
    u8 r[8];
    int s = -1;
    int nTheirs = 0;
    if (lk_request_n(f, LK_CLIST, nullptr, 0, nullptr, 0, r, 8, &s) == LK_OK) {
        nTheirs = (int)lk_get32(r + 4);
        if (nTheirs > GB_MAX_LIST || !lk_io(s, (u8*)theirs, (u32)nTheirs * 64, false)) nTheirs = -1;
        close(s);
    } else nTheirs = -1;
    if (nTheirs < 0) { lk_message("No answer from the other console", "Open Link on both consoles"); return; }
    const int n = lk_cart_scan(list);
    int sent = 0, had = 0, failed = 0, roms = 0;
    for (int i = 0; i < n; i++) {
        char name[64]; memset(name, 0, sizeof name);
        lk_cart_name(list[i], name);
        bool there = false;
        for (int j = 0; j < nTheirs && !there; j++) there = !strcasecmp(theirs[j], name);
        if (there) { had++; continue; }
        static u8 data[GB_MAX_FILE];
        u32 size = 0;
        if (!lk_cart_read(list[i], data, &size)) { failed++; continue; }
        u8 w[72]; memcpy(w, name, 64); lk_put32(w + 64, size); lk_put32(w + 68, lk_sum(data, size));
        char l1[64], t[64];
        snprintf(l1, sizeof l1, "Copying to %.20s (%d of %d)", f.p.name, i + 1, n);
        snprintf(t, sizeof t, "Sending %.44s...", name);
        lk_bar(l1, t, (float)i / (float)n, 1.0f / (float)n);
        u8 rr[4];
        if (lk_request_n(f, LK_CPUT, w, sizeof w, data, size, rr, 4) == LK_OK) sent++; else failed++;
    }
#ifdef __3DS__
    // La ROM de cada version de la Consola Virtual instalada aqui (Rojo, Azul, Amarillo, Verde), tenga partida o no:
    // alla queda como "Pokemon <version> (VC).gbc" (si ya la tiene no se manda)
    bool verDone[GB_VER_COUNT] = {};
    for (const GbVcTitle& t : kGbVc) {
        if (t.ver < 0 || t.ver >= GB_VER_COUNT || verDone[t.ver]) continue;
        if (R_FAILED(gb_vc_mount(t.low, GB_VC_SCAN))) continue; // no esta instalado
        archiveUnmount(GB_VC_SCAN);
        verDone[t.ver] = true;
        char nm[64]; memset(nm, 0, sizeof nm); snprintf(nm, sizeof nm, "Pokemon %s (VC).sav", kGbVerNameEn[t.ver]);
        GbEntry e = {}; e.vcLow = t.low; e.version = t.ver;
        roms += lk_send_rom(f, e, nm);
    }
#endif
    lk_bar_off();
    { u8 rr[4]; lk_request_n(f, LK_DONE, nullptr, 0, nullptr, 0, rr, 4); }
    char a[56], b[56];
    snprintf(a, sizeof a, sent ? "%d cartridge%s copied to %s" : "Nothing new to copy to %s", sent, sent == 1 ? "" : "s", f.p.name);
    if (!sent) snprintf(a, sizeof a, "Nothing new to copy to %s", f.p.name);
    if (roms) snprintf(a, sizeof a, "%d cartridge%s and %d ROM%s copied", sent, sent == 1 ? "" : "s", roms, roms == 1 ? "" : "s");
    snprintf(b, sizeof b, failed ? "%d could not be copied" : "%d were already there", failed ? failed : had);
    lk_message(a, b);
}

// ---- elegir que partidas mover ----
struct LkItem { char name[64]; bool stadium, there, sel; };
static bool lk_their_carts(const LkFound& f, char (*names)[64], int* n) {
    u8 r[8];
    int s = -1;
    *n = 0;
    if (lk_request_n(f, LK_CLIST, nullptr, 0, nullptr, 0, r, 8, &s) != LK_OK) return false;
    const int m = (int)lk_get32(r + 4);
    const bool ok = m <= GB_MAX_LIST && lk_io(s, (u8*)names, (u32)m * 64, false);
    close(s);
    if (ok) *n = m;
    return ok;
}
// lista con casillas; regresa false si se cancelo
static bool lk_pick_screen(const char* title, LkItem* it, int n) {
    int cur = 0, top = 0;
    const int rows = 6;
    for (;;) {
        if (cur < top) top = cur;
        if (cur >= top + rows) top = cur - rows + 1;
        int nSel = 0;
        for (int i = 0; i < n; i++) nSel += it[i].sel;
        if (gb_screen_begin()) {
            gb_bg("Link");
            gb_label(160, 30, title, 0xC8D8FF, kUiFontSm, true);
            for (int r = 0; r < rows && top + r < n; r++) {
                const LkItem& e = it[top + r];
                const int y = 46 + r * 24;
                gb_panel(8, y, 304, 22, e.sel ? 0x1C5030 : 0x1C2C90, top + r == cur ? 0xFFD830 : 0x6088F0, 1, 235);
                gb_panel(14, y + 5, 12, 12, e.sel ? 0x40D070 : 0x101A66, 0xFFFFFF, 1, 255);
                char t[64]; snprintf(t, sizeof t, "%.34s", e.stadium ? "Pokemon Stadium" : e.name);
                gb_label(32, y + 4, t, 0xFFFFFF, kUiFontSm, false);
                if (e.there) gb_label(306 - 56, y + 4, "replaces", 0xFFA060, kUiFontSm, false);
            }
            if (n > rows) gb_label(160, 46 + rows * 24, top + rows < n ? "v more v" : "", 0xC8D8FF, kUiFontSm, true);
            gb_button(8, 192, 148, 40, "B", 0x802020, "Cancel", 0x1C2C90, 0x6088F0);
            char t[24]; snprintf(t, sizeof t, "Move (%d)", nSel);
            gb_button(164, 192, 148, 40, "START", 0x0C7028, t, nSel ? 0x189040 : 0x202030, 0xA8F4C0);
            gb_screen_end();
        }
        touchPosition tp = {};
        u32 k = lk_wait(&tp, true);
        if (!k && sLkChanged) return false; // la otra consola movio partidas: la lista ya no sirve
        if (k & KEY_TOUCH) {
            if (tp.py >= 192) k |= tp.px < 160 ? KEY_B : KEY_START;
            else if (tp.py >= 46 && tp.py < 46 + rows * 24 && top + (tp.py - 46) / 24 < n) { cur = top + (tp.py - 46) / 24; k |= KEY_A; }
        }
        if (k & KEY_B) return false;
        if ((k & KEY_START) && nSel) return true;
        if (k & KEY_A) it[cur].sel = !it[cur].sel;
        if ((k & KEY_DUP) && cur > 0) cur--;
        if ((k & KEY_DDOWN) && cur + 1 < n) cur++;
    }
}
// mover a la otra consola (out) o traer de ella; cada partida: alla/aqui se escribe y se revisa, luego se quita de donde estaba
static void lk_move(const LkFound& f, bool out, const LkSave& mine, const LkSave& theirs) {
    static char hereN[GB_MAX_LIST][64], thereN[GB_MAX_LIST][64];
    static LkItem it[GB_MAX_LIST + 1];
    int nHere = lk_cart_names(hereN), nThere = 0;
    if (!lk_their_carts(f, thereN, &nThere)) { lk_message("No answer from the other console", "Open Link on both consoles"); return; }
    int n = 0;
    if (out ? mine.exists : theirs.exists) { it[n] = LkItem{}; it[n].stadium = true; it[n].there = out ? theirs.exists : mine.exists; n++; }
    char (*src)[64] = out ? hereN : thereN;
    char (*dst)[64] = out ? thereN : hereN;
    const int nSrc = out ? nHere : nThere, nDst = out ? nThere : nHere;
    for (int i = 0; i < nSrc; i++) {
        it[n] = LkItem{};
        memcpy(it[n].name, src[i], 63);
        for (int j = 0; j < nDst; j++) if (!strcasecmp(dst[j], src[i])) it[n].there = true;
        n++;
    }
    if (!n) { lk_message(out ? "No saves on this console" : "No saves on the other console", nullptr); return; }
    char title[48];
    snprintf(title, sizeof title, out ? "Saves to move to %.16s:" : "Saves to bring from %.14s:", f.p.name);
    if (!lk_pick_screen(title, it, n)) return;
    int nSel = 0, nRep = 0;
    for (int i = 0; i < n; i++) if (it[i].sel) { nSel++; nRep += it[i].there; }
    char a[56], b[56];
    snprintf(a, sizeof a, out ? "%d save%s move%s to %.16s." : "%d save%s move%s here.", nSel, nSel == 1 ? "" : "s", nSel == 1 ? "s" : "", f.p.name);
    if (nRep) snprintf(b, sizeof b, out ? "%d there will be replaced." : "%d here will be replaced.", nRep);
    else snprintf(b, sizeof b, out ? "They leave this console." : "They leave the other console.");
    if (!lk_confirm(a, b)) return;

    static u8 data[GB_MAX_FILE];
    static char moved[GB_MAX_LIST][64];
    int nMoved = 0, ok = 0, failed = 0, stayed = 0, k = 0;
    const char* other = f.p.name;
    for (int i = 0; i < n; i++) {
        if (!it[i].sel) continue;
        const char* nm = it[i].stadium ? "Pokemon Stadium" : it[i].name;
        const float base = (float)k / (float)nSel, span = 1.0f / (float)nSel;
        k++;
        char l1[64], l2[64];
        snprintf(l1, sizeof l1, "Moving %d of %d: %.36s", k, nSel, nm);
        if (out) snprintf(l2, sizeof l2, "Sending to %.16s...", other); else snprintf(l2, sizeof l2, "Receiving from %.16s...", other);
        lk_bar(l1, l2, base, span * 0.8f);
        // despues de mandarla/recibirla: revisarla y quitarla de donde estaba
        auto step2 = [&]() { snprintf(l2, sizeof l2, out ? "Checked on %.16s. Removing it here..." : "Checked here. Removing it on %.16s...", other); lk_bar(nullptr, l2, base + span * 0.9f, 0); };
        u8 r[16];
        if (it[i].stadium) {
            if (out) {
                lk_read_save(sLkBuf);
                const u32 sum = lk_sum(sLkBuf, LK_SAVE_SIZE);
                u8 w[8]; lk_put32(w, lk_read_when()); lk_put32(w + 4, sum);
                if (lk_request(f, LK_PUT, w, 8, r, 4, sLkBuf) != LK_OK) { failed++; continue; }
                step2();
                if (lk_drop_save(sum)) ok++; else stayed++;
            } else {
                const bool got = lk_request(f, LK_GET, nullptr, 0, r, 12, nullptr, sLkBuf) == LK_OK && lk_write_save(sLkBuf, lk_get32(r + 4), lk_get32(r + 8));
                if (!got) { failed++; continue; }
                step2();
                u8 w[4], rr[4]; lk_put32(w, lk_get32(r + 8));
                if (lk_request(f, LK_DROP, w, 4, rr, 4) == LK_OK) ok++; else stayed++;
            }
            continue;
        }
        u32 size = 0, sum = 0;
        bool sent = false;
        if (out) {
            GbEntry e;
            if (lk_cart_find(it[i].name, &e) && lk_cart_read(e, data, &size)) {
                sum = lk_sum(data, size);
                u8 w[72], rr[4]; memcpy(w, it[i].name, 64); lk_put32(w + 64, size); lk_put32(w + 68, sum);
                sent = lk_request_n(f, LK_CMOVE, w, sizeof w, data, size, rr, 4) == LK_OK;
                if (sent) lk_send_rom(f, e, it[i].name);
            }
            if (!sent) { failed++; continue; }
            step2();
            if (lk_drop_cart(it[i].name, sum)) ok++; else stayed++;
        } else {
            u8 w[72], h[12];
            int sk = -1;
            memcpy(w, it[i].name, 64);
            if (lk_request_n(f, LK_CGET, w, 64, nullptr, 0, h, 12, &sk) == LK_OK) {
                size = lk_get32(h + 4); sum = lk_get32(h + 8);
                sent = size >= GB_RAM_SIZE && size <= GB_MAX_FILE && lk_io(sk, data, size, false);
                close(sk);
            }
            if (!sent || !lk_put_cart(it[i].name, data, size, sum)) { failed++; continue; }
            step2();
            u8 rr[4]; lk_put32(w + 64, sum);
            if (lk_request_n(f, LK_CDROP, w, 68, nullptr, 0, rr, 4) == LK_OK) ok++; else stayed++;
        }
        memcpy(moved[nMoved++], it[i].name, 64);
    }
    lk_bar(nullptr, "Updating the Transfer Paks...", 1, 0);
    lk_bar_off();
    // las que estaban elegidas en un Transfer Pak: se quitan de donde estaban y quedan elegidas donde llegaron
    if (nMoved && out) {
        u8 w[LK_SEL_N * 64], rr[4];
        memset(w, 0, sizeof w);
        for (int s = 0; s < GB_SLOTS; s++)
            for (int i = 0; i < nMoved && sLkPickName[s][0]; i++)
                if (!strcasecmp(moved[i], sLkPickName[s])) { sLkPickGone[s] = true; if (s < LK_SEL_N) memcpy(w + s * 64, sLkPickName[s], 64); }
        lk_request_n(f, LK_CSEL, w, sizeof w, nullptr, 0, rr, 4);
    } else if (nMoved) {
        static u8 w[4 + GB_MAX_LIST * 64];
        static u8 rr[4 + LK_SEL_N * 64];
        lk_put32(w, (u32)nMoved); memcpy(w + 4, moved, (size_t)nMoved * 64);
        if (lk_request_n(f, LK_CSELGET, w, 4 + (u32)nMoved * 64, nullptr, 0, rr, sizeof rr) == LK_OK)
            for (int s = 0; s < GB_SLOTS && s < LK_SEL_N; s++) if (rr[4 + s * 64]) { memcpy(sLkSelect[s], rr + 4 + s * 64, 63); sLkSelect[s][63] = 0; sLkPickGone[s] = false; }
    }
    { u8 rr[4]; lk_request_n(f, LK_DONE, nullptr, 0, nullptr, 0, rr, 4); } // alla: ya puede ver lo que quedo
    snprintf(a, sizeof a, ok + stayed ? "%d moved and checked" : "Nothing was moved", ok + stayed);
    if (failed) snprintf(b, sizeof b, "%d could not be moved (unchanged)", failed);
    else if (stayed) snprintf(b, sizeof b, "%d also still on the %s console", stayed, out ? "this" : "other");
    else snprintf(b, sizeof b, out ? "No longer on this console" : "No longer on the other console");
    lk_message(a, b);
}

static void lk_transfer(const LkFound& f) {
    char me[24], other[24];
    snprintf(me, sizeof me, "This %s", kLkTypeName[LINK_TYPE]);
    snprintf(other, sizeof other, "%s", f.p.name);
    bool need = true;
    sLkChanged = false;
    LkSave mine = {}, theirs = {};
    for (;;) {
        if (need || sLkChanged) { // lo de las dos consolas: al entrar, despues de mover y cuando la otra termina
            sLkChanged = false; need = false;
            mine = lk_my_save();
            u8 r[16];
            const int st = lk_request(f, LK_INFO, nullptr, 0, r, sizeof r);
            if (st != LK_OK) { lk_message(st == LK_NOTLINKED ? "The other console forgot this link" : "No answer from the other console", "Open Link on both consoles"); return; }
            theirs = LkSave{ lk_get32(r + 4) != 0, lk_get32(r + 8), lk_get32(r + 12) };
        }
        const bool same = mine.exists && theirs.exists && mine.sum == theirs.sum;
        if (gb_screen_begin()) {
            gb_bg("Link");
            gb_label(160, 34, "Pokemon Stadium save", 0xC8D8FF, kUiFontSm, true);
            lk_save_panel(8, me, mine, same);
            lk_save_panel(164, other, theirs, same);
#if LINK_TYPE == 1 // en la Wii U solo se ve: las partidas se mueven y copian desde el 3DS
            gb_label(160, 150, "Move or copy saves from the 3DS", 0xC8D8FF, kUiFontSm, true);
            gb_label(160, 168, "(keep this screen open)", 0xC8D8FF, kUiFontSm, true);
            gb_button(84, 192, 152, 40, "B", 0x802020, "Back", 0x1C2C90, 0x6088F0);
#else
            char t[40];
            snprintf(t, sizeof t, "Move to %s", kLkTypeName[f.p.type]);
            gb_button(8, 144, 148, 40, "R", 0x2C60E0, t, 0x1C2C90, 0x6088F0);
            snprintf(t, sizeof t, "Move here");
            gb_button(164, 144, 148, 40, "L", 0x2C60E0, t, 0x1C2C90, 0x6088F0);
            gb_button(8, 192, 148, 40, "B", 0x802020, "Back", 0x1C2C90, 0x6088F0);
            gb_button(164, 192, 148, 40, "X", 0x2C60E0, "Copy cartridges", 0x1C2C90, 0x6088F0);
#endif
            gb_screen_end();
        }
        touchPosition tp = {};
        u32 k = lk_wait(&tp, true);
        if (k & KEY_TOUCH) {
            if (tp.py >= 192) k |= tp.px < 160 ? KEY_B : KEY_X;
            else if (tp.py >= 144 && tp.py < 184) k |= tp.px < 160 ? KEY_R : KEY_L;
        }
#if LINK_TYPE == 1
        if ((k & KEY_TOUCH) && tp.py >= 192 && tp.px >= 84 && tp.px < 236) k |= KEY_B;
        k &= KEY_B; // sin mover ni copiar desde aqui
#endif
        if (k & KEY_B) return;
        if (k & KEY_X) { lk_copy_carts(f); need = true; continue; }
        if (k & (KEY_R | KEY_L)) { lk_move(f, (k & KEY_R) != 0, mine, theirs); need = true; }
    }
}
// las consolas vinculadas: tocar una la desvincula (despues de confirmar). Si esta en la red con Link abierto, se le
// avisa y ella tambien la quita; si no, la olvida solo esta (la otra la sigue mostrando como vinculada hasta que la
// desvinculen alla, pero ya no le puede mandar ni pedir partidas).
static void lk_unlink_screen(void) {
    int cur = 0;
    for (;;) {
        if (cur >= sLkNPairs) cur = sLkNPairs ? sLkNPairs - 1 : 0;
        if (gb_screen_begin()) {
            gb_bg("Link");
            gb_label(160, 36, sLkNPairs ? "Linked consoles - tap one to unlink" : "No linked consoles", 0xC8D8FF, kUiFontSm, true);
            for (int i = 0; i < sLkNPairs && i < 4; i++) lk_btn(8, 56 + i * 34, 304, 30, sLkPairs[i].name, 0x1C2C90, i == cur ? 0xFFD830 : 0x6088F0);
            gb_button(8, 196, 304, 38, "B", 0x802020, "Back", 0x1C2C90, 0x6088F0);
            gb_screen_end();
        }
        touchPosition tp = {};
        u32 k = lk_wait(&tp, true);
        if ((k & KEY_TOUCH) && tp.py >= 196) k |= KEY_B;
        if (k & KEY_B) return;
        if (k & KEY_DUP) { if (cur > 0) cur--; continue; }
        if (k & KEY_DDOWN) { if (cur + 1 < sLkNPairs && cur < 3) cur++; continue; }
        int i;
        if (k & KEY_A) i = cur;
        else if ((k & KEY_TOUCH) && tp.py >= 56) i = (tp.py - 56) / 34;
        else continue;
        if (i >= sLkNPairs || i >= 4) continue;
        const LkPeer p = sLkPairs[i];
        if (gb_screen_begin()) {
            gb_bg("Link");
            gb_panel(16, 60, 288, 96, 0x101A66, 0x6088F0, 2, 240);
            char t[48]; snprintf(t, sizeof t, "Unlink %s?", p.name);
            gb_label(160, 74, t, 0xFFD830, kUiFontSm, true);
            gb_label(160, 100, "To link again you will need", 0xFFFFFF, kUiFontSm, true);
            gb_label(160, 118, "the code of the other console.", 0xFFFFFF, kUiFontSm, true);
            gb_button(8, 182, 148, 50, "B", 0x802020, "Cancel", 0x1C2C90, 0x6088F0);
            gb_button(164, 182, 148, 50, "A", 0x0C7028, "Unlink", 0x601818, 0xFFA096);
            gb_screen_end();
        }
        bool yes = false;
        for (;;) {
            touchPosition tq = {};
            const u32 kk = lk_wait(&tq, true);
            if (kk & KEY_A) { yes = true; break; }
            if (kk & KEY_B) break;
            if ((kk & KEY_TOUCH) && tq.py >= 182) { yes = tq.px >= 160; break; }
        }
        if (!yes) continue;
        for (int j = 0; j < sLkNFound; j++) if (lk_same(sLkFound[j].p, p)) { u8 rr[4]; lk_request(sLkFound[j], LK_UNPAIR, nullptr, 0, rr, 4); }
        const int pi = lk_pair_index(p);
        if (pi >= 0) { sLkPairs[pi] = sLkPairs[--sLkNPairs]; lk_cfg_save(); }
        char t[48]; snprintf(t, sizeof t, "%s unlinked", p.name); lk_note(t);
    }
}
// la pantalla principal de Link
static void lk_guest_session(const LkFound& f);
#ifdef __3DS__
// (prueba) Conexion directa con la Wii U, sin router: la conexion local de Nintendo (UDS). Busca la red que crea la Wii U
// (link_directo.txt alla), se une, y mide con 60 paquetes chicos y 20 grandes cuanto tardan en ir y volver. Todo queda en
// el registro. La red normal se suelta mientras tanto: las dos usan la misma antena.
#include "../../ps_uds_ids.h"
static void lk_direct_probe(void) {
    for (int i = 0; i < 2; i++) if (gb_screen_begin()) { // (los dos buffers: no se vuelve a dibujar hasta el resultado)
        gb_bg("Link");
        gb_panel(16, 70, 288, 80, 0x101A66, 0x6088F0, 2, 240);
        gb_label(160, 88, "Direct link test", 0xFFFFFF, kUiFontSm, true);
        gb_label(160, 112, "Searching for the Wii U...", 0xC8D8FF, kUiFontSm, true);
        gb_screen_end();
    }
    lk_net_close();
    lk_soc_exit();
    char l1[64] = "No Wii U found", l2[64] = "";
    Result r = udsInit(0x3000, nullptr);
    logf("[directo] udsInit: %08lx\n", (unsigned long)r);
    if (R_FAILED(r)) snprintf(l1, sizeof l1, "udsInit failed (%08lx)", (unsigned long)r);
    else {
        static u8 tmp[0x4000];
        udsNetworkScanInfo* nets = nullptr;
        size_t total = 0;
        u32 wlan = PS_UDS_WLANCOMM;
        for (int t = 0; t < 8 && !total; t++) {
            if (nets) { free(nets); nets = nullptr; }
            wlan = PS_UDS_WLANCOMM | (u32)(t & 1); // con y sin la bandera del id
            r = udsScanBeacons(tmp, sizeof tmp, &nets, &total, wlan, 0, nullptr, false);
            logf("[directo] busqueda %d (id %08lx): %08lx, %lu redes\n", t, (unsigned long)wlan, (unsigned long)r, (unsigned long)total);
        }
        for (size_t i = 0; i < total; i++) {
            const udsNetworkStruct& n = nets[i].network;
            u8 app[32] = {}; size_t an = 0;
            udsGetNetworkStructApplicationData(&n, app, sizeof app, &an);
            logf("[directo] red %lu: canal %u, id %08lx, id8 %u, nodos %u de %u, datos %lu bytes %02x%02x%02x%02x %02x%02x%02x%02x\n", (unsigned long)i,
                 (unsigned)nets[i].datareply_entry.channel, (unsigned long)__builtin_bswap32(n.wlancommID), (unsigned)n.id8, (unsigned)n.total_nodes, (unsigned)n.max_nodes,
                 (unsigned long)an, app[0], app[1], app[2], app[3], app[4], app[5], app[6], app[7]);
        }
        if (total) {
            udsBindContext ctx;
            for (int t = 0; t < 10; t++) {
                r = udsConnectNetwork(&nets[0].network, PS_UDS_PASS, sizeof PS_UDS_PASS, &ctx, UDS_BROADCAST_NETWORKNODEID, UDSCONTYPE_Client, PS_UDS_DATACH, UDS_DEFAULT_RECVBUFSIZE);
                logf("[directo] conexion, intento %d: %08lx\n", t, (unsigned long)r);
                if (R_SUCCEEDED(r)) break;
            }
            if (R_FAILED(r)) snprintf(l1, sizeof l1, "Found, but could not connect (%08lx)", (unsigned long)r);
            else {
                udsConnectionStatus st;
                if (R_SUCCEEDED(udsGetConnectionStatus(&st))) logf("[directo] conectado: nodo %u, %u nodos, mascara %04x\n", (unsigned)st.cur_NetworkNodeID, (unsigned)st.total_nodes, (unsigned)st.node_bitmask);
                static u8 pk[UDS_DATAFRAME_MAXSIZE], in[UDS_DATAFRAME_MAXSIZE];
                for (int pass = 0; pass < 2; pass++) { // paquetes chicos (como los botones) y grandes (como el tablero)
                    const u32 size = pass ? 1400 : 32, count = pass ? 20 : 60;
                    u32 ok = 0, lost = 0, sum = 0, mn = 0xFFFFFFFFu, mx = 0, sendErr = 0;
                    for (u32 i = 0; i < count; i++) {
                        memset(pk, 0, size); memcpy(pk, "PING", 4); pk[4] = (u8)pass; pk[5] = (u8)i;
                        const u64 t0 = svcGetSystemTick();
                        r = udsSendTo(UDS_HOST_NETWORKNODEID, PS_UDS_DATACH, UDS_SENDFLAG_Default, pk, size);
                        if (UDS_CHECK_SENDTO_FATALERROR(r)) { if (sendErr++ < 3) logf("[directo] udsSendTo: %08lx\n", (unsigned long)r); }
                        bool back = false;
                        while (!back && svcGetSystemTick() - t0 < 268111856ull / 5) { // hasta 200 ms
                            size_t n = 0; u16 src = 0;
                            if (udsWaitDataAvailable(&ctx, false, false) && R_SUCCEEDED(udsPullPacket(&ctx, in, sizeof in, &n, &src)) && n >= 6 && !memcmp(in, "PING", 4) && in[4] == pass && in[5] == (u8)i) back = true;
                            else svcSleepThread(300000);
                        }
                        if (back) { const u32 us = (u32)((svcGetSystemTick() - t0) * 1000000ull / 268111856ull); ok++; sum += us; if (us < mn) mn = us; if (us > mx) mx = us; }
                        else lost++;
                        svcSleepThread(16000000);
                    }
                    logf("[directo] %lu paquetes de %lu bytes: %lu volvieron, %lu perdidos; ida y vuelta %lu us en promedio (de %lu a %lu), %lu fallas al mandar\n", (unsigned long)count,
                         (unsigned long)size, (unsigned long)ok, (unsigned long)lost, (unsigned long)(ok ? sum / ok : 0), (unsigned long)(ok ? mn : 0), (unsigned long)mx, (unsigned long)sendErr);
                    if (!pass) snprintf(l1, sizeof l1, "Small: %lu/%lu back, %lu ms", (unsigned long)ok, (unsigned long)count, (unsigned long)(ok ? sum / ok / 1000 : 0));
                    else snprintf(l2, sizeof l2, "Big: %lu/%lu back, %lu ms", (unsigned long)ok, (unsigned long)count, (unsigned long)(ok ? sum / ok / 1000 : 0));
                }
                udsDisconnectNetwork();
                udsUnbind(&ctx);
            }
        }
        if (nets) free(nets);
        udsExit();
    }
    logf("[directo] resultado: %s %s\n", l1, l2);
    log_sync();
    for (int t = 0; t < 10; t++) { sLkNetOk = lk_net_open(); if (sLkNetOk) break; lk_net_close(); lk_soc_exit(); svcSleepThread(1000000000ull); } // la red normal de vuelta
    lk_message(l1, l2[0] ? l2 : nullptr);
}
#endif
static void gb_link_screen(void) {
    lk_cfg_load();
    sLkCode = 1000 + (u32)(svcGetSystemTick() % 9000);
    sLkNFound = 0;
    sLkNetOk = lk_net_open();
    if (!sLkNetOk) { lk_soc_exit(); lk_message("No network", "Connect this console to Wi-Fi"); return; }
    logf("[link] abierto: %s, codigo %lu, %d vinculadas\n", sLkMe.name, (unsigned long)sLkCode, sLkNPairs);
    int shownN = -1; u64 shownNote = 0;
    bool dirty = true;
    for (;;) {
        lk_udp_poll();
        lk_tcp_poll();
        if (sLkBar.shown) { sLkBar.shown = false; dirty = true; }
        const u64 now = svcGetSystemTick();
        const bool noteOn = now < sLkNoteUntil;
        if (sLkNFound != shownN || (noteOn ? sLkNoteUntil : 0) != shownNote) dirty = true;
        if (dirty && gb_screen_begin()) {
            dirty = false; shownN = sLkNFound; shownNote = noteOn ? sLkNoteUntil : 0;
            gb_bg("Link");
            char t[64];
            snprintf(t, sizeof t, "%s   code: %04lu", sLkMe.name, (unsigned long)sLkCode);
            gb_panel(8, 34, 304, 26, 0x101A66, 0x6088F0, 1, 235);
            gb_label(160, 40, t, 0xFFD830, kUiFontSm, true);
            if (!sLkNFound) {
                gb_label(160, 86, "Searching for consoles...", 0xFFFFFF, kUiFontSm, true);
                gb_label(160, 108, "Open Link on the other console", 0xC8D8FF, kUiFontSm, true);
                gb_label(160, 124, "(same Wi-Fi network)", 0xC8D8FF, kUiFontSm, true);
            }
            for (int i = 0; i < sLkNFound && i < 3; i++) {
                const bool linked = lk_pair_index(sLkFound[i].p) >= 0;
                if (sLkFound[i].ingame) snprintf(t, sizeof t, "%s  %s", sLkFound[i].p.name, linked ? "playing - tap to join" : "(playing)");
                else snprintf(t, sizeof t, "%s  %s", sLkFound[i].p.name, linked ? "(linked)" : "- tap to link");
                lk_btn(8, 66 + i * 38, 304, 34, t, linked ? 0x189040 : 0x1C2C90, linked ? 0xA8F4C0 : 0x6088F0);
            }
            if (noteOn) gb_label(160, 182, sLkNote, 0x80E8A0, kUiFontSm, true);
#ifdef __3DS__
            else gb_label(160, 182, "Local battles: the ONLINE building in the game", 0x8090C0, kUiFontSm, true);
#endif
            snprintf(t, sizeof t, "Linked (%d)", sLkNPairs);
            gb_button(8, 196, 148, 38, "Y", 0x20A050, t, 0x1C2C90, 0x6088F0);
            gb_button(164, 196, 148, 38, "B", 0x802020, "Back", 0x1C2C90, 0x6088F0);
            gb_screen_end();
        }
        hidScanInput();
        u32 k = hidKeysDown();
        int pick = -1;
        if (k & KEY_TOUCH) {
            touchPosition tp; hidTouchRead(&tp);
            if (tp.py >= 196) k |= tp.px < 160 ? KEY_Y : KEY_B;
            else if (tp.py >= 66 && tp.py < 66 + 3 * 38) pick = (tp.py - 66) / 38;
        }
        if (k & KEY_A) pick = 0;
        if (k & KEY_B) break;
        if (k & KEY_Y) { lk_unlink_screen(); dirty = true; continue; }
#ifdef __3DS__
#endif
        if (pick >= 0 && pick < sLkNFound) {
            const LkFound f = sLkFound[pick];
            if (f.ingame) { // Wii U ya jugando: solo se puede entrar como jugador (vincular y pasar partidas, en su pantalla de inicio)
                if (lk_pair_index(f.p) < 0) lk_message("That Wii U is already playing.", "Link it from its start screen first.");
                else {
                    lk_guest_session(f);
                    if (lk_guest_joined()) break; // unido: arranca el juego (gb_boot_menu)
                }
            } else if (lk_pair_index(f.p) < 0) {
                u32 code;
                if (lk_enter_code(f.p.name, &code)) {
                    u8 c4[4]; lk_put32(c4, code);
                    u8 r[4 + LK_PEER_BYTES];
                    const int st = lk_request(f, LK_PAIR, c4, 4, r, sizeof r);
                    if (st == LK_OK) {
                        LkPeer p; lk_get_peer(r + 4, p);
                        if (lk_pair_index(p) < 0 && sLkNPairs < LK_MAX_PAIRS) { sLkPairs[sLkNPairs++] = p; lk_cfg_save(); }
                        char t[48]; snprintf(t, sizeof t, "Linked with %s", p.name); lk_note(t);
                        lk_transfer(f);
                    } else lk_message(st == LK_BADCODE ? "Wrong code" : "No answer from the other console", nullptr);
                }
            } else lk_transfer(f);
            dirty = true;
        }
        gspWaitForVBlank();
    }
    lk_net_close();
    if (!lk_guest_joined()) lk_soc_exit(); // como invitado sigue prendida hasta que termine
    logf("[link] cerrado\n");
}

// ---------------- Jugadores invitados: un 3DS juega en la Wii U ----------------
// El 3DS entra desde Link (la Wii U ya con el juego andando) y toma el primer numero de jugador libre. Manda sus
// botones (con lo que toque en su tablero de batalla) en cada cuadro; la Wii U le manda lo que necesita su tablero
// (la batalla vista desde su lado) unas 15 veces por segundo. Su cartucho (Transfer Pak 1 del 3DS) va en el Transfer
// Pak de su numero mientras esta conectado (el de la Wii U se guarda y vuelve al irse). La partida del invitado se
// guarda en saves/invitados (no sale en la lista de cartuchos de la Wii U); lo que el jugador 1 le cambie se le
// regresa al 3DS con suma. Si se corta antes de que el 3DS lo confirme queda pendiente y se le manda al volver.
// Mensajes de la conexion: 4 letras + largo (4) + datos.
static bool lk_send_msg(int s, const char* tag, const u8* d, u32 n, const u8* d2 = nullptr, u32 n2 = 0) {
    u8 h[8];
    memcpy(h, tag, 4); lk_put32(h + 4, n + n2);
    return lk_io(s, h, 8, true) && (!n || lk_io(s, (u8*)d, n, true)) && (!n2 || lk_io(s, (u8*)d2, n2, true));
}
// El espejo del tablero: de cada lado solo el pedazo que el tablero lee (del dato del que pelea, de 0x654 a 0x8C8: menu,
// lugar activo, el Pokemon y el aviso; y su equipo). Antes iba el dato completo (5.9 KB, 15 veces por segundo).
#define LK_MON_OFF 0x654
#define LK_MON_BYTES 0x274
#define LK_TEAM_BYTES 0x220
#define LK_SEL_BYTES 128 // la eleccion de Pokemon del control del invitado (gPsSel / gPsSel2 del juego)
#define LK_MIRROR_HEAD (28 + LK_SEL_BYTES)
#define LK_MIRROR_BODY (2 * (LK_MON_BYTES + LK_TEAM_BYTES))
#define LK_MIRROR_BYTES (LK_MIRROR_HEAD + LK_MIRROR_BODY)
// Mensajes que se repiten (el espejo, los botones): salen sin esperar a la red. Si el anterior no ha terminado de salir
// (la otra consola o el Wi-Fi van lentos), el nuevo no se manda: el que sigue trae el estado al dia. Antes se esperaba
// hasta 10 s a que saliera y el juego de la Wii U se quedaba parado (pausas de 3 a 10 s medidas en la consola; al volver,
// la Wii U sacaba al 3DS por "sin respuesta 3 s" aunque era ella la que no estaba leyendo).
#define LK_OUT_MAX (8 + LK_MIRROR_BYTES)
struct LkOut { u8 b[LK_OUT_MAX]; u32 n, pos; };
static int lk_out_flush(int s, LkOut& o) { // 1 no queda nada, 0 queda pendiente, -1 se corto
    while (o.pos < o.n) {
        const int r = lk_send(s, o.b + o.pos, o.n - o.pos);
        if (r > 0) { o.pos += (u32)r; continue; }
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
        return -1;
    }
    o.n = o.pos = 0;
    return 1;
}
static int lk_out_send(int s, LkOut& o, const char* tag, const u8* d, u32 n) { // 1 mandado (o en camino), 0 no se mando, -1 se corto
    const int f = lk_out_flush(s, o);
    if (f <= 0) return f;
    if (8 + n > sizeof o.b) return 0;
    memcpy(o.b, tag, 4); lk_put32(o.b + 4, n);
    if (n) memcpy(o.b + 8, d, n);
    o.n = 8 + n; o.pos = 0;
    return lk_out_flush(s, o) < 0 ? -1 : 1;
}
static bool lk_out_wait(int s, LkOut& o) { // antes de un mensaje con espera: lo pendiente sale primero (hasta 2 s)
    const u64 limit = svcGetSystemTick() + 268111856ull * 2;
    for (;;) {
        const int f = lk_out_flush(s, o);
        if (f) return f > 0;
        if (svcGetSystemTick() > limit) return false;
        gspWaitForVBlank();
    }
}

// ---- lado del anfitrion: la Wii U, o un 3DS que recibe a otro 3DS ----
// Lo que depende de la consola va por estas funciones (lk_host_*). En el 3DS el juego corre aparte (blob): lo suyo se
// lee y escribe en su memoria (big-endian) con las direcciones de blob_info.h; en la Wii U se usa directo.
#ifdef __3DS__
extern "C" int host_guest_join(void);
extern "C" void host_guest_input(int slot, u16 b, s8 x, s8 y);
extern "C" void host_guest_leave(int slot);
extern "C" int host_pad_present(int ch);
extern "C" void host_pad_capture(int on);
extern "C" u16 host_pad_captured(void);
#define wiiu_guest_join host_guest_join
#define wiiu_guest_input host_guest_input
#define wiiu_guest_leave host_guest_leave
#define wiiu_pad_capture host_pad_capture
#define wiiu_pad_captured host_pad_captured
static volatile int gPsTvNotice; // (sin tele: el aviso va en la pantalla de abajo)
static void lk_wr32(u32 a, u32 v) { *(volatile u32*)a = __builtin_bswap32(v); }
static u32 lk_gbpak_changed_get(void) { return BLOB_GBPAK_CHANGED ? intro_be(BLOB_GBPAK_CHANGED) : 0; }
static void lk_gbpak_changed_or(u32 bit) { if (BLOB_GBPAK_CHANGED) lk_wr32(BLOB_GBPAK_CHANGED, intro_be(BLOB_GBPAK_CHANGED) | bit); }
static u32 lk_gbpak_info(int i) { return BLOB_GBPAK_INFO ? intro_be(BLOB_GBPAK_INFO + 4 * (u32)i) : 0; }
// lo mismo que ps_gbpak_busy del juego (232C0.c): alguna pantalla tiene cargada la partida o las cajas de ese cartucho
static bool lk_gbpak_busy(int i) { return BLOB_AC910 && (((*(const volatile u8*)(BLOB_AC910 + 0x58u * (u32)i)) << 8 | *(const volatile u8*)(BLOB_AC910 + 0x58u * (u32)i + 1)) & 0x1B) != 0; }
static u32 lk_reg_tick(void) { return BLOB_REG_TICK ? intro_be(BLOB_REG_TICK) : 0; }
static void lk_prof_set(int slot, const char* nm, s32 pic) {
    if (BLOB_PROF_NAME2) memcpy((void*)(BLOB_PROF_NAME2 + 12u * (u32)slot), nm, 12);
    if (BLOB_PROF_PIC2) lk_wr32(BLOB_PROF_PIC2 + 4u * (u32)slot, (u32)pic);
}
static void lk_sleep_ms(u32 ms) { svcSleepThread((s64)ms * 1000000); }
#define ps_pad_present host_pad_present
#else
extern "C" int wiiu_guest_join(void);
extern "C" void wiiu_guest_input(int slot, u16 b, s8 x, s8 y);
extern "C" void wiiu_guest_leave(int slot);
extern "C" { extern u32 gPsGbpakChanged, gPsGbpakInfo[4]; s32 ps_gbpak_busy(s32 i); }
extern "C" { extern u32 gPsRegTick; extern char gPsProfName2[4][12]; extern s32 gPsProfPortrait2[4]; } // port/ps_jp.c
static u32 lk_gbpak_changed_get(void) { return gPsGbpakChanged; }
static void lk_gbpak_changed_or(u32 bit) { gPsGbpakChanged |= bit; }
static u32 lk_gbpak_info(int i) { return gPsGbpakInfo[i]; }
extern "C" s32 ps_gbpak_busy(s32 i); // 232C0.c
static bool lk_gbpak_busy(int i) { return ps_gbpak_busy(i) != 0; } // (antes se llamaba a si misma: la Wii U se congelaba al entrar un invitado)
static u32 lk_reg_tick(void) { return gPsRegTick; }
static void lk_prof_set(int slot, const char* nm, s32 pic) { memcpy(gPsProfName2[slot], nm, 12); gPsProfPortrait2[slot] = pic; }
static void lk_sleep_ms(u32 ms) { OSSleepTicks(OSMillisecondsToTicks(ms)); }
#endif
#define LK_GUEST_DIR GB_DIR "/invitados"
#define LK_LB_OUT 0x10000
struct LkGuest {
    int sock = -1; int slot; LkPeer who; u8 rb[8 + 4 + 0x464 + 16]; u32 rn; u64 lastIn, lastPing, lastMirror, sentAt; u32 flushes; bool waitAck; char path[220]; int ver;
    // Lo que el tablero del 3DS necesita se manda solo cuando cambia; sin nada que decir, un latido por segundo.
    u8 head[LK_MIRROR_HEAD]; bool headSent; u64 lastOut;
    bool tickInit; u32 batTick, selTick; u64 batAt, selAt; // los contadores "esta en el menu" del juego, vistos desde aqui
    u32 regTick; u64 regAt; // lo mismo para la pantalla donde se registran los equipos (ahi el 3DS muestra su Profile)
    char why[52]; // lo que el 3DS dijo al irse
    // Su cartucho en el Transfer Pak de su numero. El cambio se hace cuando el juego no tiene cargada la partida de
    // ese Transfer Pak (ps_gbpak_busy): cambiarlo debajo de una pantalla que la esta usando mezclaria dos partidas.
    GbEntry cart; bool hasCart, cartWait, cartIn, sendPending;
    // batalla compartida (port/ps_linkbat.c): el 3DS corre la misma batalla
    bool lbCap, lb;      // el 3DS la puede seguir; va en la batalla que corre
    // Entre dos 3DS el invitado elige su equipo en su consola (host_sel): 0 nada, 1 pedido, 2 lo esta eligiendo,
    // 3 llego su equipo (selRes), 4 regreso
    u8 selSt; u64 selAsk; u8 selRes[0x464];
    u32 lbTurn;          // turno al que ya llego el 3DS
    u64 lbWaitFrom;      // desde cuando la Wii U lo espera
    u32 lbN; u8 lbOut[LK_LB_OUT];
    LkOut out; u8 body[LK_MIRROR_BODY]; u64 bodyAt; bool bodySent; u32 skips, bodies, heads; // el espejo
};
static LkGuest sLkG[4];
static void lk_mark_path(char* out, size_t n, const LkPeer& p) { snprintf(out, n, LK_GUEST_DIR "/pendiente_%08lx%08lx.txt", (unsigned long)p.id_hi, (unsigned long)p.id_lo); }
static bool sLkRestoreWait[4]; // el cartucho de la Wii U vuelve a ese Transfer Pak en cuanto el juego lo suelte
static bool sLkPakOpen[4];     // cartuchos que su dueno desbloqueo para los demas (ps_pak_allowed)
static void lk_host_send_gb(LkGuest& g) {
    const GbSlot& c = sGb[g.slot];
    if (!g.cartIn || !g.hasCart) return; // (lo que hay ahi no es su cartucho)
    if (!c.present || !c.file) return;
    u8 h[8]; lk_put32(h, c.fileSize); lk_put32(h + 4, lk_sum(c.file, c.fileSize));
    if (lk_out_wait(g.sock, g.out) && lk_send_msg(g.sock, "PSLG", h, 8, c.file, c.fileSize)) { g.waitAck = true; g.sentAt = svcGetSystemTick(); logf("[invitado] jugador %d: cambios de su cartucho mandados al 3DS\n", g.slot + 1); }
}
// Un invitado que se va a media batalla deja la batalla esperando su orden. Su lugar se queda apartado ("fantasma")
// hasta que ese 3DS vuelve a entrar o la batalla termina, y la tele (y el GamePad) muestra un aviso con dos salidas: seguir
// esperando, o terminar la batalla (ese jugador huye: START en su menu y "si", como lo haria el con su control).
static bool sLkHostExit; // la Wii U se esta cerrando
struct LkGhost {
    bool on, run, dirty, shown;
    LkPeer who;
    u64 hideUntil, nextAt, tickAt, runFrom;
    u32 tick; int edges, pick;
    char why[80];
};
static LkGhost sLkGhost[4];
static void lk_ghost_end(int slot, const char* how) {
    LkGhost& gh = sLkGhost[slot];
    if (!gh.on) return;
    logf("[invitado] jugador %d: su lugar ya no se aparta (%s)\n", slot + 1, how);
    gh = LkGhost{};
}
// el jugador que se fue huye de la batalla: un boton a la vez, segun lo que su menu muestra
static void lk_ghost_run(int slot, LkGhost& gh, u64 now) {
    const int side = slot & 1;
    const u32 p = intro_be(BLOB_BATTLE_MON + 4 * side);
    if (p < BLOB_BASE) return;
    const u32 t = intro_be(side ? BLOB_BAT_TICK2 : BLOB_BAT_TICK);
    if (t != gh.tick) { gh.tick = t; gh.tickAt = now; }
    const bool fresh = gh.tickAt && now - gh.tickAt < 268111856ull * 6 / 10;
    const u32 u10 = intro_be(p + 0x654 + 0x10), msg = intro_be(p + 0x8C4);
    const u8 u2F = *(const u8*)(p + 0x654 + 0x2F);
    const u8* m = (const u8*)(uintptr_t)(p + 0x654 + 0x38);
    const bool fainted = m[0x0C] == 0 && m[0x0D] == 0;
    if (now < gh.nextAt) return;
    u16 want = 0;
    if (msg) want = 0x2000;                                          // un aviso del juego: se quita
    else if (u10 == 4) want = u2F != 1 ? 0x0100 : 0x8000;            // la pregunta de huir: cruz derecha (si) y A
    else if (u10 == 1 || (u10 == 2 && !fainted)) want = 0x0020;      // otro menu abierto: se cierra con L
    else if (u10 == 2) { static const u16 kP[6] = { 0x0008, 0x0001, 0x0004, 0x0002, 0x4000, 0x8000 }; want = kP[gh.pick++ % 6]; } // cambio obligado: el que el juego acepte
    else if (u10 == 0 && fresh) want = 0x1000;                       // su menu principal: START
    const bool late = now - gh.runFrom > 268111856ull * 90;
    if ((!want && late) || gh.edges >= 60) {
        logf("[invitado] jugador %d: no se pudo terminar la batalla (menu %lu, aviso %lu, %d botones)\n", slot + 1, (unsigned long)u10, (unsigned long)msg, gh.edges);
        gh.run = false; gh.dirty = true;
        return;
    }
    if (!want) return; // todavia no le toca (corre el turno): se espera
    logf("[invitado] jugador %d huye: menu %lu, aviso %lu, cursor %u%s -> boton %04X\n", slot + 1, (unsigned long)u10, (unsigned long)msg, u2F, fainted ? ", debilitado" : "", want);
    wiiu_guest_input(slot, want, 0, 0);
    wiiu_guest_input(slot, 0, 0, 0);
    gh.edges++;
    // tras contestar "si" se le da tiempo al juego de cerrar la batalla antes de tocar otro boton
    gh.nextAt = now + (u10 == 4 && want == 0x8000 ? 268111856ull * 5 : 268111856ull * 6 / 10);
}
static void lk_ghost_notice(u64 now);
// cada vuelta de la Wii U
static void lk_ghost_frame(u64 now) {
    for (int i = 0; i < 4; i++) {
        LkGhost& gh = sLkGhost[i];
        if (!gh.on) continue;
        if (intro_be(BLOB_BAT_ON) == 0) { const bool ran = gh.run; lk_ghost_end(i, ran ? "la batalla se termino: huyo" : "la batalla termino"); wiiu_guest_leave(i); continue; }
        if (gh.run) lk_ghost_run(i, gh, now);
    }
    lk_ghost_notice(now);
}
// El aviso: en la tele y en el GamePad. Se contesta con el control de cualquier jugador de la Wii U (A / B) o tocando
// el GamePad. Mientras pregunta, la tele muestra el aviso en lugar del juego (que esta detenido esperando a ese jugador)
// y los botones no le llegan al juego; al contestar, la tele vuelve al juego.
#ifndef __3DS__
extern "C" { extern volatile int gPsTvNotice; void wiiu_pad_capture(int on); uint16_t wiiu_pad_captured(void); }
#endif
static bool sLkGhostShown; // la pantalla de abajo es del aviso (el tablero no se dibuja ni recibe toques)
static bool sLkConnShown; // la pantalla de abajo es la de Conexion
static bool lk_ghost_tick(u64) {
    static bool sWas;
    const bool on = sLkGhostShown || sLkConnShown;
    if (sWas && !on) { // se quito: el tablero y la pantalla libre se pintan de nuevo completos
        sGbBatRedraw = true;
#ifdef __3DS__
        gb_roam_reset();
#endif
    }
    sWas = on;
    return on;
}
static void lk_ghost_notice(u64 now) {
    static bool sTouchWas, sArmed;
    static u16 sPadWas;
    static u64 sShownAt;
    int slot = -1;
    for (int i = 0; i < 4 && slot < 0; i++) if (sLkGhost[i].on) slot = i;
    const auto off = [&]() {
        if (sLkGhostShown) sGbBatRedraw = true;
        sLkGhostShown = false;
        if (gPsTvNotice) { gPsTvNotice = 0; wiiu_pad_capture(0); }
    };
    if (slot < 0) { off(); return; }
    LkGhost& gh = sLkGhost[slot];
    if (gh.hideUntil) {
        if (now < gh.hideUntil) { off(); return; }
        gh.hideUntil = 0;
    }
    const bool down = (hidKeysHeld() & KEY_TOUCH) != 0;
    if (!gh.shown) { gh.shown = true; gh.dirty = true; sTouchWas = true; sArmed = false; sPadWas = 0xFFFF; sShownAt = now; } // (lo que ya estaba apretado no cuenta)
    sLkGhostShown = true;
    const int ask = !gh.run;
    if (ask != gPsTvNotice) { gPsTvNotice = ask; wiiu_pad_capture(ask); }
    int answer = 0; // 1: seguir esperando, 2: terminar la batalla
    if (ask) {
        const u16 pad = wiiu_pad_captured();
        if (!sArmed) { if (pad == 0 && now - sShownAt > 268111856ull / 2) sArmed = true; }
        else {
            const u16 hit = pad & ~sPadWas;
            if (hit & 0x8000) answer = 2;
            else if (hit & 0x4000) answer = 1;
        }
        sPadWas = pad;
        if (!answer && down && !sTouchWas) {
            touchPosition tp; hidTouchRead(&tp);
            if (tp.px >= 40 && tp.px < 280 && tp.py >= 144 && tp.py < 186) answer = 2;
            else if (tp.px >= 40 && tp.px < 280 && tp.py >= 192 && tp.py < 234) answer = 1;
        }
    }
    sTouchWas = down;
    if (answer == 1) {
        logf("[invitado] jugador %d: se sigue esperando a su 3DS\n", slot + 1);
        gh.hideUntil = now + 268111856ull * 30; gh.shown = false;
        off();
        return;
    }
    if (answer == 2) {
        logf("[invitado] jugador %d: se termina la batalla (huye)\n", slot + 1);
        gh.run = true; gh.runFrom = now; gh.edges = 0; gh.pick = 0; gh.nextAt = 0; gh.dirty = true;
        gPsTvNotice = 0; wiiu_pad_capture(0); // la tele vuelve al juego, para ver como termina
    }
    const bool noWait = sGbNoWait;
    sGbNoWait = true; // en juego: se presenta sin esperar al retrazo
    if (gh.dirty && gb_screen_begin()) {
        gh.dirty = false;
        char t[64];
        gb_bg("Link");
        gb_panel(12, 34, 296, 100, 0x101A66, 0xFFA096, 2, 240);
        snprintf(t, sizeof t, "Player %d (%s) disconnected", slot + 1, gh.who.name);
        gb_label(160, 42, t, 0xFFD830, kUiFontSm, true);
        if (gh.run) {
            gb_label(160, 70, "Ending the battle...", 0xFFFFFF, kUiFontSm, true);
            snprintf(t, sizeof t, "Player %d runs when its turn comes.", slot + 1);
            gb_label(160, 92, t, 0xC8D8FF, kUiFontSm, true);
        } else {
            gb_label(160, 64, "The battle is waiting for that player.", 0xFFFFFF, kUiFontSm, true);
            gb_label(160, 86, "The 3DS can join again from its Link", 0xC8D8FF, kUiFontSm, true);
            gb_label(160, 102, "screen and keep playing.", 0xC8D8FF, kUiFontSm, true);
            gb_button(40, 144, 240, 42, "A", 0x802020, "End the battle", 0xA02828, 0xFFA096);
            gb_button(40, 192, 240, 42, "B", 0x2C3A9C, "Keep waiting", 0x2C3A9C, 0x6088F0);
        }
        gb_screen_end();
    }
    sGbNoWait = noWait;
}
static void lk_restore_slot(int slot) { // el cartucho que tenia la Wii U en ese Transfer Pak
    GbSlot& c = sGb[slot];
    free(c.file); free(c.orig); GB_FREE_ROM(c);
    c = GbSlot{};
    if (sGbUiPick[slot] >= 0) gb_load(slot, sGbUiList[sGbUiPick[slot]]);
}
static bool sLkLeaveQuiet; // la conexion ya es de otra sesion: no se le manda nada ni se cierra
static void lk_host_leave(LkGuest& g, const char* why) {
    if (g.sock < 0) return;
    if (!sLkLeaveQuiet && lk_out_wait(g.sock, g.out)) lk_send_msg(g.sock, "PSLE", nullptr, 0);
    g.out.n = g.out.pos = 0; g.bodySent = false;
    if (g.heads || g.bodies) logf("[invitado] jugador %d: avisos al tablero: %lu con datos de batalla y %lu cortos; %lu esperaron una vuelta\n", g.slot + 1, (unsigned long)g.bodies,
                      (unsigned long)g.heads, (unsigned long)g.skips);
    g.skips = g.bodies = g.heads = 0;
    const bool mine = g.cartIn && g.hasCart; // en ese Transfer Pak esta su cartucho
    if (mine) gb_flush_slot(g.slot, "se va el invitado");
    const bool pending = mine && sGb[g.slot].present && (g.waitAck || sGb[g.slot].flushes != g.flushes);
    char mark[220]; lk_mark_path(mark, sizeof mark, g.who);
    if (pending) { if (FILE* f = fopen(mark, "wb")) { fprintf(f, "%d\n%s\n", g.ver, g.path); fclose(f); } logf("[invitado] %s: cambios pendientes de mandar (%s)\n", g.who.name, g.path); }
    else if (g.path[0]) { char bak[230]; snprintf(bak, sizeof bak, "%s.bak", g.path); remove(g.path); remove(bak); }
    if (g.cartIn) { // el Transfer Pak vuelve a ser de la Wii U (si una pantalla lo esta usando, cuando lo suelte)
        if (lk_gbpak_busy(g.slot)) { sLkRestoreWait[g.slot] = true; logf("[invitado] jugador %d: el juego esta usando su Transfer Pak; el de la Wii U vuelve cuando lo suelte\n", g.slot + 1); }
        else { lk_restore_slot(g.slot); lk_gbpak_changed_or(1u << g.slot); }
    }
    if (!sLkLeaveQuiet) lk_close(g.sock);
    g.sock = -1;
    { static const char z[12] = {}; lk_prof_set(g.slot, z, -1); } // su perfil se va con el
    logf("[invitado] %s (jugador %d) se fue: %s\n", g.who.name, g.slot + 1, why);
    if (intro_be(BLOB_BAT_ON) != 0 && !sLkHostExit) { // a media batalla: su lugar se aparta y el GamePad avisa
        LkGhost& gh = sLkGhost[g.slot];
        gh = LkGhost{};
        gh.on = true; gh.who = g.who; snprintf(gh.why, sizeof gh.why, "%s", why);
        wiiu_guest_input(g.slot, 0, 0, 0); // (suelta lo que tuviera apretado)
        logf("[invitado] jugador %d: se fue a media batalla; su lugar queda apartado y el GamePad pregunta\n", g.slot + 1);
    } else wiiu_guest_leave(g.slot);
}
// El cartucho del invitado entra al Transfer Pak de su numero (el de la Wii U se guarda y se suelta; sin cartucho, queda
// vacio: un invitado no usa los cartuchos de la Wii U) y se le avisa al juego, que solo los lee al encender.
static void lk_host_cart_try(LkGuest& g) {
    if (!g.cartWait) return;
    if (lk_gbpak_busy(g.slot)) {
        static u64 sSaid; const u64 now = svcGetSystemTick();
        if (now - sSaid > 268111856ull * 5) { sSaid = now; logf("[invitado] jugador %d: el juego esta usando el Transfer Pak %d; su cartucho entra cuando lo suelte\n", g.slot + 1, g.slot + 1); }
        return;
    }
    g.cartWait = false;
    const int slot = g.slot;
    logf("[invitado] jugador %d: se cambia el Transfer Pak %d\n", slot + 1, slot + 1);
    gb_flush_slot(slot, "entra un invitado");
    { GbSlot& cs = sGb[slot]; free(cs.file); free(cs.orig); GB_FREE_ROM(cs); cs = GbSlot{}; }
    if (g.hasCart && !gb_load(slot, g.cart)) { g.path[0] = 0; g.hasCart = false; }
    g.cartIn = true;
    g.flushes = sGb[slot].flushes;
    lk_gbpak_changed_or(1u << slot);
    for (int i = 0; i < 4; i++) sLkPakOpen[i] = false; // entra un invitado: todo vuelve a estar bloqueado para el que no es su dueno
    logf("[invitado] jugador %d: Transfer Pak %d = %s; se le avisa al juego\n", slot + 1, slot + 1, g.hasCart ? g.cart.name : "vacio (no trajo cartucho)");
}
static bool lk_host_join(int c, const LkPeer& who) {
    u8 h[0x160], r[12] = {};
    if (!lk_io(c, h, sizeof h, false)) return false;
    const int ver = (int)lk_get32(h);
    const bool romH = lk_get32(h + 4) != 0;
    const u32 size = lk_get32(h + 8 + 0x150), sum = lk_get32(h + 0x15C);
    static u8 data[GB_MAX_FILE];
    if (size > GB_MAX_FILE || (size && size < GB_RAM_SIZE) || (size && !lk_io(c, data, size, false))) { logf("[invitado] %s: pedido incompleto (%lu bytes)\n", who.name, (unsigned long)size); return false; }
    int st = LK_OK, slot = -1;
    if (c < LKU_FD && lk_pair_index(who) < 0) st = LK_NOTLINKED; // (por la red local de las consolas no hace falta vincular)
    else if (size && lk_sum(data, size) != sum) st = LK_IOERR;
    else {
        for (int i = 0; i < 4 && slot < 0; i++) if (sLkGhost[i].on && lk_same(sLkGhost[i].who, who)) slot = i; // vuelve a media batalla: a su lugar
        if (slot >= 0) { lk_ghost_end(slot, "su 3DS volvio a entrar"); wiiu_guest_input(slot, 0, 0, 0); }
        else if ((slot = wiiu_guest_join()) < 0) st = LK_FULL;
    }
    if (st != LK_OK) { lk_put32(r, st); lk_io(c, r, 4, true); logf("[invitado] %s no pudo entrar (%d)\n", who.name, st); return false; }
    logf("[invitado] %s: entra como jugador %d (partida de %lu bytes)\n", who.name, slot + 1, (unsigned long)size);
    LkGuest& g = sLkG[slot];
    g = LkGuest{};
    g.sock = c; g.slot = slot; g.who = who; g.lastIn = g.lastPing = svcGetSystemTick(); g.ver = ver;
    g.out.n = g.out.pos = 0; g.bodySent = false; g.skips = g.bodies = g.heads = 0;
    g.lastOut = g.lastIn;
    lk_nodelay(c);
    // el Transfer Pak de su numero: el de la Wii U se guarda y se suelta, y entra el suyo (lk_host_cart_try)
    sLkRestoreWait[slot] = false;
    bool pendingSent = false;
    if (size && ver >= 0 && ver < GB_VER_COUNT) {
        mkdir(LK_GUEST_DIR, 0777);
        snprintf(g.path, sizeof g.path, LK_GUEST_DIR "/Invitado 3DS #%04lX - %s.sav", (unsigned long)(who.id_lo & 0xFFFF), kGbVerName[ver]);
        char mark[220]; lk_mark_path(mark, sizeof mark, who);
        bool usePending = false;
        if (FILE* f = fopen(mark, "rb")) { // cambios de la vez pasada que no le llegaron: mandan sobre lo que trae
            int pv = -1; char pp[220] = "";
            if (fscanf(f, "%d\n%219[^\n]", &pv, pp) == 2 && pv == ver && !strcmp(pp, g.path)) usePending = true;
            fclose(f);
            if (usePending) { remove(mark); logf("[invitado] %s: se usan sus cambios pendientes\n", who.name); }
        }
        if (!usePending) { FILE* f = fopen(g.path, "wb"); if (f) { fwrite(data, 1, size, f); fclose(f); } }
        logf("[invitado] %s: partida guardada en %s\n", who.name, g.path);
        GbEntry e = {};
        snprintf(e.path, sizeof e.path, "%s", g.path);
        snprintf(e.name, sizeof e.name, "Invitado 3DS #%04lX", (unsigned long)(who.id_lo & 0xFFFF));
        e.version = ver;
        e.romHeader = romH;
        memcpy(e.header, h + 8, 0x150);
        g.cart = e; g.hasCart = true;
        pendingSent = usePending;
    }
    g.cartWait = true; g.sendPending = pendingSent;
    lk_host_cart_try(g);
    logf("[invitado] %s: se le contesta\n", who.name);
    g.flushes = sGb[slot].flushes;
    lk_put32(r, LK_OK); lk_put32(r + 4, (u32)slot + 1); lk_put32(r + 8, sGb[slot].present);
    if (!lk_io(c, r, 12, true)) { lk_host_leave(g, "no contesto"); return true; }
    if (g.sendPending && g.cartIn) { g.sendPending = false; lk_host_send_gb(g); }
    char t[64]; snprintf(t, sizeof t, "%s joined as player %d", who.name, slot + 1); lk_note(t);
    return true;
}
// la batalla vista desde el lado del invitado (su lado va primero). Cabecera (reloj del menu, ataques) siempre; los datos
// de los dos lados solo cuando cambiaron (o una vez por segundo). false: se corto la conexion.
// Lo que el tablero del invitado lee, mandado solo cuando cambia ("PSLM"): cabecera (banderas, golpes, barra de vida y
// la eleccion de Pokemon de su control) y, en batalla, los datos de los dos lados. Los contadores con que el juego dice
// "sigo en este menu" no viajan: viaja una bandera y el 3DS lleva su propio contador mientras este puesta.
// true: sigue la conexion.
static bool lk_host_mirror(LkGuest& g, u64 now) {
    static u8 m[LK_MIRROR_BYTES];
    memset(m, 0, LK_MIRROR_HEAD);
    const int me = g.slot & 1, sides[2] = { me, 1 - me };
    const bool on = intro_be(BLOB_BAT_ON) != 0;
    u32 n = LK_MIRROR_HEAD;
    if (on && !g.lbCap) { // el que sigue las batallas las corre el mismo: no necesita los datos
        for (int k = 0; k < 2; k++) {
            const u32 p = intro_be(BLOB_BATTLE_MON + 4 * sides[k]);
            const u32 t = p >= BLOB_BASE ? intro_be(p + 0x724) : 0;
            if (p < BLOB_BASE || t < BLOB_BASE) { n = LK_MIRROR_HEAD; break; }
            memcpy(m + n, (const void*)(uintptr_t)(p + LK_MON_OFF), LK_MON_BYTES); n += LK_MON_BYTES;
            memcpy(m + n, (const void*)(uintptr_t)t, LK_TEAM_BYTES); n += LK_TEAM_BYTES;
        }
    }
    const bool full = n > LK_MIRROR_HEAD;
    const u8* sel = (const u8*)(uintptr_t)(g.slot == 0 ? BLOB_SEL : BLOB_SEL2 + (u32)(g.slot - 1) * LK_SEL_BYTES);
    const u32 bt = intro_be(me ? BLOB_BAT_TICK2 : BLOB_BAT_TICK), st = intro_be((u32)(uintptr_t)sel);
    const u32 rt = lk_reg_tick();
    if (!g.tickInit) { g.tickInit = true; g.batTick = bt; g.selTick = st; g.regTick = rt; }
    if (rt != g.regTick) { g.regTick = rt; g.regAt = now; }
    const bool regFresh = g.regAt && now - g.regAt < 268111856ull / 5;
    if (bt != g.batTick) { g.batTick = bt; g.batAt = now; }
    if (st != g.selTick) { g.selTick = st; g.selAt = now; }
    const bool batFresh = g.batAt && now - g.batAt < 268111856ull / 5, selFresh = g.selAt && now - g.selAt < 268111856ull / 5;
    lk_put32(m, (full ? 1u : 0u) | (batFresh ? 2u : 0u) | (selFresh ? 4u : 0u) | (regFresh ? 8u : 0u));
    lk_put32(m + 8, intro_be(BLOB_ATK_START + 4 * sides[0]));
    lk_put32(m + 12, intro_be(BLOB_ATK_START + 4 * sides[1]));
    memcpy(m + 16, (const void*)(uintptr_t)BLOB_HPBAR, 12);
    memcpy(m + 28 + 4, sel + 4, LK_SEL_BYTES - 4); // (sin su contador)
    const bool headNew = !g.headSent || memcmp(g.head, m, LK_MIRROR_HEAD) != 0;
    // los datos de la batalla: la primera vez, y despues cuando cambian (a lo mas 15 veces por segundo)
    const bool body = full && (!g.bodySent || (now - g.bodyAt > 268111856ull / 15 && memcmp(g.body, m + LK_MIRROR_HEAD, LK_MIRROR_BODY) != 0));
    if (!full) g.bodySent = false;
    if (!headNew && !body) return true;
    const int r = lk_out_send(g.sock, g.out, "PSLM", m, body ? n : LK_MIRROR_HEAD);
    if (r < 0) return false;
    if (r == 0) { g.skips++; return true; } // lo anterior no ha salido: se intenta en la vuelta que sigue (no se da por mandado)
    memcpy(g.head, m, LK_MIRROR_HEAD); g.headSent = true; g.lastOut = now;
    if (body) { memcpy(g.body, m + LK_MIRROR_HEAD, LK_MIRROR_BODY); g.bodyAt = now; g.bodySent = true; g.bodies++; }
    else g.heads++;
    return true;
}
static void lk_lb_flush(LkGuest& g) {
    if (g.sock < 0 || !g.lbN) return;
    if (!lk_out_wait(g.sock, g.out) || !lk_send_msg(g.sock, "PSLL", g.lbOut, g.lbN)) logf("[invitado] jugador %d: no se pudo mandar la batalla\n", g.slot + 1);
    g.lbN = 0;
}
// ---- para port/ps_linkbat.c (host_wiiu.c) ----
extern "C" int ps_link_lb_guests(void) { // al empezar una batalla: los 3DS que la van a seguir
    int n = 0;
    for (LkGuest& g : sLkG) {
        lk_lb_flush(g); // (lo que quedo de la batalla anterior)
        g.lb = g.sock >= 0 && g.lbCap;
        if (g.lb) { g.lbTurn = 0; g.lbWaitFrom = 0; n++; }
    }
    return n;
}
extern "C" void ps_link_lb_write(const void* p, u32 n) {
    for (LkGuest& g : sLkG) {
        if (g.sock < 0 || !g.lb) continue;
        if (g.lbN + n > LK_LB_OUT) lk_lb_flush(g);
        if (n > LK_LB_OUT) continue;
        memcpy(g.lbOut + g.lbN, p, n);
        g.lbN += n;
    }
}
extern "C" int ps_link_lb_turn(u32 n) { // puede empezar el turno n: cada 3DS ya va en el anterior
    const u64 now = svcGetSystemTick();
    bool ok = true;
    for (LkGuest& g : sLkG) {
        if (g.sock < 0 || !g.lb) continue;
        lk_lb_flush(g);
        // el turno n empieza si su 3DS va al menos en el anterior (el 3DS se pone al corriente solo: corre sin dibujar
        // mientras va atras, ps_linkbat.c); solo se le espera si se quedo mas de un turno atras
        if (g.lbTurn + 1 >= n) {
            if (g.lbWaitFrom) logf("[linkbat] turno %lu: se espero %lu ms al 3DS del jugador %d\n", (unsigned long)n, (unsigned long)((now - g.lbWaitFrom) / (268111856ull / 1000)), g.slot + 1);
            g.lbWaitFrom = 0; continue;
        }
        if (!g.lbWaitFrom) g.lbWaitFrom = now;
        if (now - g.lbWaitFrom > 268111856ull * 30) { // 30 s sin llegar: se deja de esperar a ese 3DS
            logf("[invitado] jugador %d: el 3DS no llego al turno %lu, se sigue sin el\n", g.slot + 1, (unsigned long)n);
            g.lb = false;
            continue;
        }
        ok = false;
    }
    return ok;
}
extern "C" void ps_link_host_frame(void);
extern "C" void ps_link_lb_wait(void) { lk_sleep_ms(4); ps_link_host_frame(); }

// ---- Conexion: el edificio de ONLINE del mapa ----
// El mapa la pide (gPsConnReq) y aqui se muestra en la pantalla de abajo (el GamePad en la Wii U). "Local wireless": el
// 3DS busca un momento una consola que ya este esperando y entra a ella; si no hay, abre su red y espera (la Wii U
// siempre abre la suya). ONLINE todavia no. Mientras se muestra, el mapa no toma botones.
static bool lk_guest_joined(void);
#ifdef __3DS__
static u32 lk_conn_req(void) { return BLOB_CONN_REQ ? intro_be(BLOB_CONN_REQ) : 0; }
static void lk_conn_req_clear(void) { if (BLOB_CONN_REQ) lk_wr32(BLOB_CONN_REQ, 0); }
static void lk_conn_leave(void) { if (BLOB_CONN_LEAVE) lk_wr32(BLOB_CONN_LEAVE, 1); }
// las consolas cercanas esperando (con y sin la bandera del id: la Wii U arma su id con otra que el 3DS)
static int lk_local_scan(udsNetworkStruct* nets, LkPeer* peers, int max) {
    static u8 tmp[0x4000];
    int m = 0;
    // el anfitrion arma su red con id8 = PS_UDS_ID8 (antes se buscaba con 0 y el sistema filtra por ese valor)
    static const u8 kId8[2] = { PS_UDS_ID8, 0 };
    for (u32 k = 0; k < 4 && !m; k++) {
        const u32 wl = PS_UDS_WLANCOMM | (k & 1); const u8 id8 = kId8[k >> 1];
        udsNetworkScanInfo* found = nullptr; size_t total = 0;
        const Result r = udsScanBeacons(tmp, sizeof tmp, &found, &total, wl, id8, nullptr, false);
        logf("[local] busqueda id %08lx id8 %u: %08lx, %lu redes\n", (unsigned long)wl, (unsigned)id8, (unsigned long)r, (unsigned long)(R_SUCCEEDED(r) ? total : 0));
        if (R_SUCCEEDED(r)) {
            for (size_t i = 0; i < total && m < max; i++) {
                u8 app[4 + LK_PEER_BYTES] = {}; size_t an = 0;
                udsGetNetworkStructApplicationData(&found[i].network, app, sizeof app, &an);
                logf("[local]   red %lu: id %08lx id8 %u, datos %lu bytes '%.4s'\n", (unsigned long)i, (unsigned long)__builtin_bswap32(found[i].network.wlancommID), (unsigned)found[i].network.id8, (unsigned long)an, (const char*)app);
                if (an < sizeof app || memcmp(app, "PSLK", 4)) continue;
                nets[m] = found[i].network; lk_get_peer(app + 4, peers[m]); m++;
            }
        }
        if (found) free(found);
    }
    if (!m) { // (diagnostico) sin filtro de id: que redes de consolas ve el 3DS aqui cerca
        udsNetworkScanInfo* found = nullptr; size_t total = 0;
        const Result r = udsScanBeacons(tmp, sizeof tmp, &found, &total, 0, 0, nullptr, false);
        logf("[local] busqueda sin filtro: %08lx, %lu redes\n", (unsigned long)r, (unsigned long)(R_SUCCEEDED(r) ? total : 0));
        if (R_SUCCEEDED(r)) for (size_t i = 0; i < total && i < 8; i++)
            logf("[local]   red %lu: id %08lx id8 %u, nodos %u de %u\n", (unsigned long)i, (unsigned long)__builtin_bswap32(found[i].network.wlancommID), (unsigned)found[i].network.id8, (unsigned)found[i].network.total_nodes, (unsigned)found[i].network.max_nodes);
        if (found) free(found);
    }
    logf("[local] busqueda: %d consolas esperando\n", m);
    return m;
}
#else
extern "C" { extern u32 gPsConnReq, gPsConnLeave; }
static u32 lk_conn_req(void) { return gPsConnReq; }
static void lk_conn_req_clear(void) { gPsConnReq = 0; }
#endif
static void lk_conn_draw(int st, const char* note) {
    if (!gb_screen_begin()) return;
    char t[64];
    gb_bg("Connection");
    gb_rect_title("CONNECTION");
    if (st == 1) {
        gb_button(16, 44, 288, 52, "A", 0x0C7028, "Local wireless", 0x189040, 0xA8F4C0);
        gb_panel(16, 104, 288, 52, 0x282C46, 0x6E6E82, 1, 235);
        gb_label(160, 112, "ONLINE", 0x9696A5, kUiFontSm, true);
        gb_label(160, 130, "Coming in a future update", 0x9696A5, kUiFontSm, true);
    } else {
        int n = 0, who = -1;
        for (int i = 0; i < 4; i++) if (sLkG[i].sock >= 0) { n++; if (who < 0) who = i; }
        gb_panel(16, 44, 288, 112, 0x101A66, 0x6088F0, 2, 240);
        gb_label(160, 54, "Local wireless is open", 0xFFD830, kUiFontSm, true);
        if (n) { snprintf(t, sizeof t, "Player %d: %s joined", who + 1, sLkG[who].who.name); gb_label(160, 84, t, 0xFFFFFF, kUiFontSm, true); }
        else {
            gb_label(160, 80, "Waiting for another console...", 0xFFFFFF, kUiFontSm, true);
            gb_label(160, 100, "On it, open this building too", 0xC8D8FF, kUiFontSm, true);
            gb_label(160, 116, "and choose Local wireless.", 0xC8D8FF, kUiFontSm, true);
        }
        snprintf(t, sizeof t, "You are Player 1 (%s)", sLkMe.name);
        gb_label(160, 138, t, 0xC8D8FF, kUiFontSm, true);
        gb_button(16, 164, 140, 30, "X", 0x802020, "Close it", 0x782424, 0xFFA096);
    }
    if (note && note[0]) gb_label(160, 168 + (st == 1 ? 0 : 30), note, 0xFFA096, kUiFontSm, true);
    if (st == 1) gb_button(164, 204, 148, 30, "B", 0x2C3A9C, "Back to the game", 0x1C2C90, 0x6088F0);
    else gb_button(164, 164, 140, 30, "B", 0x2C3A9C, "Back to the game", 0x1C2C90, 0x6088F0);
    gb_screen_end();
}
static void lk_conn_tick(void) {
    static int st; // 0 cerrada, 1 opciones, 2 red local abierta (anfitrion)
    static char note[64];
    static int shownGuests = -1;
    static u32 sHeldWas;
    const u32 held = hidKeysHeld(), d = held & ~sHeldWas;
    sHeldWas = held;
    if (!st) {
        if (!lk_conn_req()) return;
        st = sLkuOn && sLkuHost ? 2 : 1; note[0] = 0; shownGuests = -1;
        sLkConnShown = true;
        logf("[local] conexion: pantalla abierta (%s)\n", st == 2 ? "red ya abierta" : "opciones");
        lk_conn_draw(st, note);
        return; // (el boton que la abrio no cuenta)
    }
    int guests = 0;
    for (int i = 0; i < 4; i++) if (sLkG[i].sock >= 0) guests++;
    int act = 0; // 1 red local, 2 online, 3 regresar al juego, 4 cerrar la red
    if (d & KEY_TOUCH) {
        touchPosition tp; hidTouchRead(&tp);
        if (st == 1 && tp.py >= 204 && tp.px >= 164) act = 3;
        else if (st == 2 && tp.py >= 164 && tp.py < 194 && tp.px >= 164) act = 3;
        else if (st == 1 && tp.py >= 44 && tp.py < 96) act = 1;
        else if (st == 1 && tp.py >= 104 && tp.py < 156) act = 2;
        else if (st == 2 && tp.py >= 164 && tp.py < 194 && tp.px < 156) act = 4;
    }
    if (d & KEY_B) act = 3;
    if (st == 1 && (d & KEY_A)) act = 1;
    if (st == 2 && (d & KEY_X)) act = 4;
    bool dirty = false;
    if (act == 3) {
        logf("[local] conexion: regreso al juego (red %s)\n", sLkuOn ? "abierta" : "cerrada");
        st = 0; sLkConnShown = false; lk_conn_req_clear(); sGbBatRedraw = true;
#ifdef __3DS__
        gb_roam_reset(); // la pantalla libre se vuelve a pintar completa (la de Conexion la tapo)
#endif
        return;
    }
    if (act == 2) { snprintf(note, sizeof note, "ONLINE is not available yet"); dirty = true; }
    if (act == 4) {
        for (LkGuest& g : sLkG) lk_host_leave(g, "se cerro la red local");
        lku_end(); st = 1; note[0] = 0; dirty = true;
    }
    if (act == 1) {
        note[0] = 0;
#ifdef __3DS__
        if (gb_screen_begin()) { gb_bg("Connection"); gb_rect_title("CONNECTION"); gb_label(160, 110, "Searching for a console nearby...", 0xFFFFFF, kUiFontSm, true); gb_screen_end(); }
        if (R_FAILED(udsInit(0x3000, nullptr))) snprintf(note, sizeof note, "Local wireless is not available");
        else {
            static udsNetworkStruct nets[4];
            static LkPeer peers[4];
            int n = 0;
            for (int t = 0; t < 2 && !n; t++) n = lk_local_scan(nets, peers, 4);
            if (n) { // ya hay una esperando: se entra a esa
                const int fd = lku_join(nets[0]);
                if (fd >= 0) {
                    LkFound f = {}; f.p = peers[0]; f.ingame = true;
                    sLkUseFd = fd; sLkJoinInGame = true;
                    lk_guest_session(f);
                    sLkJoinInGame = false;
                    if (lk_guest_joined()) { logf("[local] conexion: dentro de %s, regreso al juego\n", peers[0].name); lk_conn_leave(); st = 0; sLkConnShown = false; lk_conn_req_clear(); sGbBatRedraw = true; gb_roam_reset(); return; } // el juego espera sus batallas
                } else if (sLkuOn) lku_end(); else udsExit();
                snprintf(note, sizeof note, "Could not join %s", peers[0].name);
            } else { // nadie esperando: esta consola abre su red y espera
                udsExit();
                if (lku_host_start()) st = 2; else snprintf(note, sizeof note, "Local wireless is not available");
            }
        }
#else
        if (lku_host_start()) st = 2; else snprintf(note, sizeof note, "Local wireless is not available");
#endif
        dirty = true;
    }
    if (act == 1) logf("[local] conexion: Local wireless -> %s%s%s\n", st == 2 ? "esperando como anfitrion" : "sin red", note[0] ? ": " : "", note);
    if (st == 2 && guests != shownGuests) { shownGuests = guests; dirty = true; }
    if (dirty) lk_conn_draw(st, note);
}
extern "C" void ps_link_host_frame(void) {
    // La red local se abre solo cuando el jugador elige "Local wireless" en la pantalla de Conexion (el edificio de
    // ONLINE del mapa); mientras esta abierta, esta consola es el anfitrion.
    static bool sInit;
    if (!sInit) { sInit = true; lk_cfg_load(); }
    lk_conn_tick();
    sLkInGame = sLkuOn && sLkuHost;
    if (!sLkInGame) return;
    {
    lku_poll();
    for (int i = 0; i < LKU_MAXC; i++) { // conexiones nuevas: se atienden como un socket recien aceptado (su primer pedido)
        LkuConn& c = sLku[i];
        if (!c.on || !c.fresh || c.rTail - c.rHead < 8 + LK_PEER_BYTES) continue;
        c.fresh = false;
        for (LkGuest& g : sLkG) if (g.sock == LKU_FD + i) { sLkLeaveQuiet = true; lk_host_leave(g, "su consola volvio a entrar"); sLkLeaveQuiet = false; }
        if (!lk_serve(LKU_FD + i)) lku_close(LKU_FD + i);
    }
    }
    const u64 now = svcGetSystemTick();
    // si la Wii U misma se detuvo (una carga, la red), ese rato no cuenta contra los invitados: no los estaba leyendo
    static u64 sPrevFrame;
    const bool stalled = sPrevFrame != 0 && now - sPrevFrame > 268111856ull / 2;
    if (stalled) { static u32 sN; if (sN++ < 40) logf("[invitado] la Wii U no atendio a los invitados %lu ms\n", (unsigned long)((now - sPrevFrame) / (268111856ull / 1000))); }
    sPrevFrame = now;
    for (LkGuest& g : sLkG) {
        if (g.sock < 0) continue;
        if (stalled) g.lastIn = now;
        bool dead = false;
        for (bool more = true; more && !dead;) { // lo que llego (se lee y se procesa por partes: el bufer es chico)
            const int got = lk_recv(g.sock, g.rb + g.rn, sizeof g.rb - g.rn);
            if (got > 0) { g.rn += (u32)got; g.lastIn = now; } // (cualquier dato suyo dice que sigue ahi)
            else {
                more = false;
                if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) { dead = true; if (got) logf("[invitado] jugador %d: error de red %d\n", g.slot + 1, errno); }
            }
            while (g.rn >= 8) {
                const u32 len = lk_get32(g.rb + 4);
                if (len > sizeof g.rb - 8) { dead = true; break; }
                if (g.rn < 8 + len) break;
                const u8* d = g.rb + 8;
                if (!memcmp(g.rb, "PSLI", 4) && len >= 4) { wiiu_guest_input(g.slot, (u16)(d[0] << 8 | d[1]), (s8)d[2], (s8)d[3]); g.lastIn = now; }
                else if (!memcmp(g.rb, "PSLA", 4) && len >= 4) {
                    g.lastIn = now;
                    if (lk_get32(d) == LK_OK) { g.waitAck = false; logf("[invitado] jugador %d: el 3DS guardo los cambios de su cartucho\n", g.slot + 1); }
                    else g.sentAt = 0; // fallo alla: se vuelve a mandar
                }
                else if (!memcmp(g.rb, "PSLN", 4) && len >= 16) { // su perfil (pantalla Profile del 3DS): nombre y retrato
                    g.lastIn = now;
                    char nm[12] = {};
                    for (int k = 0; k < 11 && d[k]; k++) { const char ch = (char)d[k]; nm[k] = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == ' ' || ch == '.' || ch == '-' || ch == '\'' || ch == '!' || ch == '?' ? ch : '?'; }
                    lk_prof_set(g.slot, nm, (s32)lk_get32(d + 12));
                    logf("[invitado] jugador %d: su perfil: nombre %s, retrato %ld\n", g.slot + 1, nm[0] ? nm : "(el del juego)", (long)(s32)lk_get32(d + 12));
                }
                else if (!memcmp(g.rb, "PSLE", 4)) { dead = true; const u32 w = len < sizeof g.why - 1 ? len : (u32)sizeof g.why - 1; memcpy(g.why, d, w); g.why[w] = 0; }
                else if (!memcmp(g.rb, "PSLF", 4)) { g.lastIn = now; if (!g.lbCap) logf("[invitado] jugador %d: su 3DS sigue la batalla\n", g.slot + 1); g.lbCap = true; }
                else if (!memcmp(g.rb, "PSLK", 4)) { g.lastIn = now; if (g.selSt == 1) { g.selSt = 2; logf("[eleccion] jugador %d: elige su equipo en su 3DS\n", g.slot + 1); } }
                else if (!memcmp(g.rb, "PSLR", 4) && len >= 4) {
                    g.lastIn = now;
                    if (g.selSt == 1 || g.selSt == 2) {
                        if (d[0] == 1 && len >= 4 + sizeof g.selRes) { memcpy(g.selRes, d + 4, sizeof g.selRes); g.selSt = 3; logf("[eleccion] jugador %d: llego su equipo\n", g.slot + 1); }
                        else { g.selSt = 4; logf("[eleccion] jugador %d: regreso la eleccion al jugador 1\n", g.slot + 1); }
                    }
                }
                else if (!memcmp(g.rb, "PSLT", 4) && len >= 8) {
                    g.lastIn = now;
                    g.lbTurn = lk_get32(d);
                    if (!lk_get32(d + 4)) logf("[invitado] jugador %d: su 3DS se separo de la batalla en el turno %lu\n", g.slot + 1, (unsigned long)g.lbTurn);
                }
                else g.lastIn = now;
                memmove(g.rb, g.rb + 8 + len, g.rn - 8 - len);
                g.rn -= 8 + len;
            }
        }
        if (dead) { char w[80]; snprintf(w, sizeof w, "%s", g.why[0] ? g.why : "su 3DS cerro la conexion"); lk_host_leave(g, w); continue; }
        // El 3DS avisa cuando se va (boton, cerrar el juego, HOME, tapa) y la red avisa cuando cierra. Lo unico que no
        // avisa es un 3DS que se apaga o queda fuera de alcance: manda un latido por segundo, y 5 seguidos sin llegar es eso.
        if (now - g.lastIn > 268111856ull * 5) { lk_host_leave(g, "se perdio su senal (5 latidos sin llegar: apagado o fuera de alcance)"); continue; }
        // lo que el jugador 1 le cambio a su cartucho (ya guardado en saves/invitados): al 3DS
        lk_host_cart_try(g);
        if (g.sendPending && g.cartIn) { g.sendPending = false; lk_host_send_gb(g); }
        if (g.cartIn && sGb[g.slot].flushes != g.flushes) { g.flushes = sGb[g.slot].flushes; lk_host_send_gb(g); }
        else if (g.waitAck && g.sentAt == 0) lk_host_send_gb(g);
        lk_lb_flush(g);
        if (!lk_host_mirror(g, now)) { lk_host_leave(g, "se corto la conexion"); continue; } // (al que sigue las batallas: solo la eleccion)
        if (now - g.lastOut > 268111856ull) { // sin nada que decirle: el latido
            const int r = lk_out_send(g.sock, g.out, "PSLP", nullptr, 0);
            if (r < 0) { lk_host_leave(g, "se corto la conexion"); continue; }
            if (r > 0) g.lastOut = now;
        }
    }
    lk_ghost_frame(now);
    for (int i = 0; i < 4; i++) {
        // un Transfer Pak que esperaba a que el juego lo soltara para volver a ser de la Wii U
        if (sLkRestoreWait[i] && !lk_gbpak_busy(i)) { sLkRestoreWait[i] = false; if (sLkG[i].sock < 0) { lk_restore_slot(i); lk_gbpak_changed_or(1u << i); } }
        // lo que el juego vio al volver a leer un Transfer Pak
        static u32 sInfo[4];
        if (lk_gbpak_info(i) != sInfo[i]) {
            sInfo[i] = lk_gbpak_info(i);
            const u32 v = sInfo[i], st = (v >> 8) & 0xF;
            logf("[gb] Transfer Pak %d: el juego lo volvio a leer (vez %lu): %s%s%s%s%s, version %lu, estado %lu (%s)\n", i + 1, (unsigned long)(v >> 16),
                 v & 1 ? "hay cartucho" : "sin cartucho", v & 4 ? ", cabecera leida" : "", v & 8 ? ", Pokemon compatible" : "", v & 0x20 ? ", dado de alta" : "",
                 v & 0x80 ? ", la prueba de escritura fallo" : "", (unsigned long)((v >> 12) & 0xF), (unsigned long)st,
                 st == 0 ? "partida valida" : st == 1 ? "no hay" : st == 2 ? "no es un Pokemon que el juego use" : "partida no valida");
        }
    }
}
// Cartuchos con dueno, para el juego (fragment61: de donde saca cada jugador sus Pokemon; todo se ve y se contesta en la
// tele). Solo cuenta cuando hay un 3DS invitado: su cartucho es suyo y los de la Wii U son de la Wii U. El de otro sale
// oscurecido hasta que su dueno lo desbloquea; desbloqueado queda asi hasta que entra otra vez un invitado.
static bool lk_pak_guest(int pak) { return sLkG[pak].sock >= 0 && sLkG[pak].cartIn; } // en ese Transfer Pak esta el cartucho de un 3DS
#ifndef __3DS__
extern "C" int ps_pad_present(int ch);
#endif
extern "C" int ps_pak_allowed(int cont, int pak) {
    if (cont < 0 || cont >= 4 || pak < 0 || pak >= 4 || cont == pak) return 1;
    const bool guestPak = lk_pak_guest(pak), guestCont = sLkG[cont].sock >= 0;
    if (!guestPak && !guestCont) return 1; // cartucho de la Wii U y jugador de la Wii U
    return sLkPakOpen[pak];
}
extern "C" int ps_pak_owner(int pak) {
    if (pak < 0 || pak >= 4) return 0;
    if (lk_pak_guest(pak)) return pak;                             // el 3DS que lo trajo
    return sLkG[pak].sock < 0 && ps_pad_present(pak) ? pak : 0;    // de la Wii U: el jugador de ese numero, o el 1
}
extern "C" void ps_pak_unlock(int pak) {
    if (pak < 0 || pak >= 4) return;
    sLkPakOpen[pak] = true;
    logf("[gb] Transfer Pak %d: su dueno (jugador %d) lo desbloqueo para los demas\n", pak + 1, ps_pak_owner(pak) + 1);
}
#ifdef __3DS__
// el 3DS anfitrion cierra la tapa: sus invitados reciben el aviso y la red local se cierra
static void lk_host_sleep(void) {
    if (!sLkuOn || !sLkuHost) return;
    logf("[local] tapa cerrada: se avisa a los invitados y se cierra la red local\n");
    for (LkGuest& g : sLkG) lk_host_leave(g, "el anfitrion cerro la tapa");
    lku_end();
}
#endif
extern "C" void ps_link_host_exit(void) {
    sLkHostExit = true; for (LkGuest& g : sLkG) lk_host_leave(g, "la Wii U se cierra");
    lku_end();
}

#ifdef __3DS__
// ---- lado del 3DS invitado ----
static bool lk_join_confirm(const LkFound& f) {
    if (gb_screen_begin()) {
        gb_bg("Link");
        gb_panel(12, 36, 296, 138, 0x101A66, 0x6088F0, 2, 240);
        char t[64];
        snprintf(t, sizeof t, "Join %s as a player?", f.p.name);
        gb_label(160, 44, t, 0xFFD830, kUiFontSm, true);
        if (sLkSlot1) snprintf(t, sizeof t, "Game Pak: %s", sLkSlot1->name);
        else snprintf(t, sizeof t, "No Game Pak in Transfer Pak 1");
        gb_label(160, 66, t, 0xFFFFFF, kUiFontSm, true);
        gb_label(160, 90, "Player 1 on the Wii U can change it;", 0xC8D8FF, kUiFontSm, true);
        gb_label(160, 106, "the changes are copied back here.", 0xC8D8FF, kUiFontSm, true);
        gb_label(160, 130, "Back up your saves first.", 0xFFC8C0, kUiFontSm, true);
        gb_label(160, 148, "(Each copy is checked before replacing.)", 0xC8D8FF, kUiFontSm, true);
        gb_button(8, 182, 148, 50, "B", 0x802020, "Cancel", 0x1C2C90, 0x6088F0);
        gb_button(164, 182, 148, 50, "A", 0x0C7028, "Join", 0x189040, 0xA8F4C0);
        gb_screen_end();
    }
    for (;;) {
        touchPosition tp = {};
        const u32 k = lk_wait(&tp, false);
        if (k & KEY_A) return true;
        if (k & KEY_B) return false;
        if ((k & KEY_TOUCH) && tp.py >= 182) return tp.px >= 160;
    }
}
static void lk_guest_status(const LkFound& f, int player, const char* note) {
    if (!gb_screen_begin()) return;
    gb_bg("Link");
    char t[64];
    gb_panel(12, 40, 296, 120, 0x101A66, 0x6088F0, 2, 240);
    snprintf(t, sizeof t, "Player %d on %s", player, f.p.name);
    gb_label(160, 52, t, 0xFFD830, kUiFontSm, true);
    gb_label(160, 76, "Look at the TV.", 0xFFFFFF, kUiFontSm, true);
    gb_label(160, 94, "Waiting for Player 1 to start a battle.", 0xFFFFFF, kUiFontSm, true);
    gb_label(160, 112, "Your battle menus show up here.", 0xC8D8FF, kUiFontSm, true);
    if (note && note[0]) gb_label(160, 136, note, 0x80E8A0, kUiFontSm, true);
    lk_btn(84, 182, 152, 50, "Leave", 0x802020, 0xFFA096);
    gb_screen_end();
}
// la batalla que manda la Wii U, puesta donde el tablero la lee (en el bloque del juego, que aqui no corre)
static bool sLkBatFresh, sLkSelFresh; // la Wii U esta en el menu de batalla / en la eleccion de Pokemon de este jugador
static bool sLkRegFresh;              // la Wii U esta en la pantalla donde se registran los equipos
static bool sLkPfShown;               // la pantalla de abajo es la de Profile
// Siguiendo las batallas de un 3DS: el juego de este 3DS es dueno de su memoria; fuera de la batalla solo se pone la
// eleccion de Pokemon de este jugador (la pantalla de abajo la muestra) y si el anfitrion esta en ella / registrando.
static void lk_guest_sel_only(const u8* m, u32 n) {
    if (n < LK_MIRROR_HEAD) return;
    const u32 fl = lk_get32(m);
    sLkSelFresh = (fl & 4) != 0; sLkRegFresh = (fl & 8) != 0;
    if (BLOB_BAT_ON && intro_be(BLOB_BAT_ON) != 0) return;
    if (BLOB_SEL) memcpy((void*)(BLOB_SEL + 4), m + 28 + 4, LK_SEL_BYTES - 4);
}
static bool lk_guest_mirror(const u8* m, u32 n) {
    static bool sHave; // ya llegaron los datos de los dos lados de esta batalla
    if (n < LK_MIRROR_HEAD) return false;
    const u32 fl = lk_get32(m);
    const bool battle = (fl & 1) != 0, body = battle && n >= LK_MIRROR_BYTES;
    sLkBatFresh = (fl & 2) != 0; sLkSelFresh = (fl & 4) != 0; sLkRegFresh = (fl & 8) != 0;
    if (!battle) sHave = false;
    if (body) sHave = true;
    const bool on = battle && sHave;
    if (BLOB_ATK_START) memcpy((void*)BLOB_ATK_START, m + 8, 8);
    if (BLOB_HPBAR) memcpy((void*)BLOB_HPBAR, m + 16, 12);
    if (BLOB_SEL) memcpy((void*)(BLOB_SEL + 4), m + 28 + 4, LK_SEL_BYTES - 4); // la eleccion de Pokemon de este jugador (su contador lo lleva lk_guest_frame)
    if (body) {
        const u8* q = m + LK_MIRROR_HEAD;
        for (int k = 0; k < 2; k++) {
            const u32 mon = BLOB_BASE + 0x1000 + (u32)k * 0xC00, team = BLOB_BASE + 0x3000 + (u32)k * 0x300;
            memcpy((void*)(mon + LK_MON_OFF), q, LK_MON_BYTES); q += LK_MON_BYTES;
            memcpy((void*)team, q, LK_TEAM_BYTES); q += LK_TEAM_BYTES;
            lk_put32((u8*)(mon + 0x724), team);
            lk_put32((u8*)(BLOB_BATTLE_MON + 4 * k), mon);
        }
    }
    lk_put32((u8*)BLOB_BAT_ON, on ? 1 : 0);
    return on;
}
// cambios que el jugador 1 le hizo al cartucho: se guardan aqui y se revisa lo escrito
static bool lk_guest_take_gb(const u8* d, u32 n) {
    GbSlot& c = sGb[0];
    if (n < 8 || !c.present || !c.file) return false;
    const u32 size = lk_get32(d), sum = lk_get32(d + 4);
    if (size != c.fileSize || n != 8 + size || lk_sum(d + 8, size) != sum) { logf("[invitado] cartucho recibido mal (%lu bytes)\n", (unsigned long)size); return false; }
    memcpy(c.file, d + 8, size);
    c.dirty = true;
    const u32 before = c.flushes;
    gb_flush_slot(0, "cambios del jugador 1");
    if (c.flushes == before) return false;
    bool ok = false;
    if (FILE* fp = fopen(gb_file_path(0), "rb")) {
        static u8 back[GB_MAX_FILE];
        ok = fread(back, 1, size, fp) == size && lk_sum(back, size) == sum;
        fclose(fp);
    }
    logf("[invitado] cambios del jugador 1 al cartucho: %s\n", ok ? "guardados y revisados" : "NO se pudieron revisar");
    return ok;
}
// ---- el 3DS unido a una Wii U: el juego de este 3DS sigue sus batallas (port/ps_linkbat.c) ----
// Al unirse (pantalla Link, antes de que arranque el juego) se guarda la conexion y arranca el juego. Mientras esta
// unido, el juego espera en vez de entrar a la pantalla de titulo; cuando la Wii U empieza una batalla corre la misma
// con lo que ella manda. Los botones de este 3DS (y su tablero) van a la Wii U como los de un control de su numero.
#define LK_LB_RING (256 * 1024)
struct LkGuestConn {
    int sock = -1; int player; LkFound host;
    u8 rx[8 + 8 + GB_MAX_FILE]; u32 rn;
    u64 lastIn, lastSend;
    char note[64]; bool dirty;
    u8 ring[LK_LB_RING]; u32 rHead, rTail; // lo que llega de la batalla, para host_lb_read
    LkOut out; // los botones
    u16 q[16]; u32 qn; u16 lastB; bool anyB; u64 lastOut; // cambios de botones por mandar (ninguno se pierde ni se junta)
};
static LkGuestConn sLkGs;
static u32 sLkSelReq; static u8 sLkSelSetup[0x11F8]; // (invitado) lo que pidio el anfitrion
// Dos maneras de ser invitado:
//  - control (la de siempre en la red local): este 3DS es solo el control y el tablero. La Wii U corre la batalla y manda,
//    cada vez que cambia, lo que el tablero lee ("PSLM", lk_guest_mirror); el juego de este 3DS no arranca. Sin atraso:
//    el tablero ve el menu de la Wii U casi al momento. Los botones tambien viajan solo cuando cambian ("PSLI"), y cada
//    lado manda un latido por segundo ("PSLP") cuando no tiene nada que decir.
//  - seguir (link_seguir.txt, para el juego por internet): este 3DS corre la misma batalla (port/ps_linkbat.c). Su copia
//    va atras de la Wii U y cada boton del tablero espera ese atraso (2 a 8 s por orden medidos en la consola).
static bool sLkGsCtrl;
static bool lk_guest_joined(void) { return sLkGs.sock >= 0 && !sLkGsCtrl; } // (en modo control no arranca el juego)
static bool sLkGsLost; // la ultima salida no la pidio el jugador (se corto la conexion, la Wii U no contesta o lo saco)
static void lk_guest_close(const char* why) {
    if (sLkGs.sock < 0) return;
    sLkGsLost = strncmp(why, "salio", 5) != 0 && strncmp(why, "cerro", 5) != 0 && strncmp(why, "se cierra", 9) != 0;
    if (lk_out_wait(sLkGs.sock, sLkGs.out)) lk_send_msg(sLkGs.sock, "PSLE", (const u8*)why, (u32)(strlen(why) < 48 ? strlen(why) : 48)); // la Wii U sabe por que
    lk_close(sLkGs.sock);
    sLkGs.sock = -1;
    sGbGuest = false;
    sGbBatMe = 0;
    logf("[invitado] fuera de %s: %s\n", sLkGs.host.p.name, why);
    if (!sLkGsCtrl) lk_soc_exit(); // la red solo era para la partida como invitado (en modo control sigue en Link)
}
static u32 sLkGsMirrors;
static void lk_guest_frame(void);
// Siguiendo las batallas de otro 3DS, fuera de la batalla el juego de este 3DS espera (port/ps_linkbat.c) y la pantalla
// de arriba quedaria con lo ultimo que se dibujo: va una pantalla del Link. Se dibuja con lo mismo que la de abajo (en
// un cuadro de 320x240) y se copia al centro de la de arriba, en las dos paginas. Solo cuando cambia lo que dice.
static void lk_guest_top(bool force) {
    static char sShown[96];
    char t[96];
    const bool sel = sSelShown, pf = sLkPfShown;
    snprintf(t, sizeof t, "%s|%d|%d|%d", sLkGs.host.p.name, sLkGs.player, sel, pf);
    if (!force && !strcmp(t, sShown)) return;
    memcpy(sShown, t, sizeof sShown);
    static u8 buf[240 * 320 * 3];
    u8* const bottom = sGbFb;
    sGbFb = buf;
    gb_bg("Link");
    gb_panel(20, 46, 280, 148, 0x101A66, 0x6088F0, 2, 240);
    snprintf(t, sizeof t, "Linked with %s", sLkGs.host.p.name);
    gb_label(160, 58, t, 0xFFD830, kUiFontSm, true);
    snprintf(t, sizeof t, "You are Player %d", sLkGs.player);
    gb_label(160, 86, t, 0xFFFFFF, kUiFontSm, true);
    gb_label(160, 116, sel ? "Choose your team on the bottom screen." : pf ? "Set your name and picture below." : "Waiting for Player 1...", 0xC8D8FF, kUiFontSm, true);
    gb_label(160, 140, "The battle shows up here.", 0xC8D8FF, kUiFontSm, true);
    gb_label(160, 170, "L + R + START: leave", 0x9FB4F0, kUiFontSm, true);
    sGbFb = bottom;
    const GSPGPU_FramebufferFormat fmt = gfxGetScreenFormat(GFX_TOP);
    const int bpp = fmt == GSP_RGBA8_OES ? 4 : fmt == GSP_BGR8_OES ? 3 : fmt == GSP_RGB565_OES ? 2 : 0;
    for (int page = 0; bpp && page < 2; page++) {
        u16 fw = 0, fh = 0;
        u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &fw, &fh);
        if (!fb || fw != 240) continue;
        const int step = fh >= 800 ? 2 : 1;
        for (int x = 0; x < (int)fh; x++) {
            const int ix = x / step - 40; // los 320 al centro de los 400
            u8* p = fb + (size_t)x * 240 * bpp;
            const u8* q = ix >= 0 && ix < 320 ? buf + (size_t)ix * 240 * 3 : nullptr;
            for (int y = 0; y < 240; y++, p += bpp) {
                const u8 b = q ? q[y * 3] : 0, g = q ? q[y * 3 + 1] : 0, r = q ? q[y * 3 + 2] : 0;
                if (bpp == 3) { p[0] = b; p[1] = g; p[2] = r; }
                else if (bpp == 4) { p[0] = 255; p[1] = b; p[2] = g; p[3] = r; }
                else { const u16 v = (u16)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)); p[0] = (u8)v; p[1] = (u8)(v >> 8); }
            }
        }
        gfxFlushBuffers();
        gfxScreenSwapBuffers(GFX_TOP, false);
        gspWaitForVBlank();
    }
}
// Modo control: mientras en la Wii U se registran los equipos, la pantalla de abajo es la de Profile (la misma del
// juego: gb_prof.inc), y lo guardado ahi (nombre y retrato) se le manda a la Wii U para este jugador ("PSLN").
static bool sLkPfSent;
static char sLkPfSentName[12];
static u32 sLkPfSentPic;
static void lk_guest_profile(void) {
    if (sLkGs.sock < 0) return;
    pf_init();
    {   // lo guardado en Profile: a la Wii U, al entrar y cada vez que cambia
        const u32 pic = (u32)(sPfSavedIdx < 0 ? -1 : sPfSavedSrc ? 0x100 + sPfSavedIdx : sPfSavedIdx);
        if (!sLkPfSent || pic != sLkPfSentPic || memcmp(sLkPfSentName, sPfSavedName, 12) != 0) {
            u8 d[16]; memcpy(d, sPfSavedName, 12); d[11] = 0; lk_put32(d + 12, pic);
            const int r = lk_out_send(sLkGs.sock, sLkGs.out, "PSLN", d, 16);
            if (r < 0) { lk_guest_close("se corto la conexion"); return; }
            if (r > 0) { sLkPfSent = true; sLkPfSentPic = pic; memcpy(sLkPfSentName, sPfSavedName, 12); logf("[invitado] perfil mandado a la Wii U: %s, retrato %ld\n", sPfSavedName, (long)(s32)pic); }
        }
    }
    static bool sTouchWas;
    const bool inBattle = BLOB_BAT_ON && intro_be(BLOB_BAT_ON) != 0;
    const bool want = sLkRegFresh && !sSelShown && !inBattle;
    const bool down = (hidKeysHeld() & KEY_TOUCH) != 0;
    if (!want) {
        if (sLkPfShown) { sLkPfShown = false; sPfPick = false; sLkGs.dirty = true; }
        sTouchWas = down;
        return;
    }
    bool redraw = !sLkPfShown;
    if (!sLkPfShown) { sLkPfShown = true; sTouchWas = true; }
    if (down && !sTouchWas) { touchPosition tp; hidTouchRead(&tp); if (pf_tap(tp.px, tp.py)) redraw = true; }
    sTouchWas = down;
    if (sPfKb) { pf_kb_run(); redraw = true; } // el teclado del nombre
    if (redraw) pf_draw();
}
static void lk_guest_session(const LkFound& f) {
    if (!lk_join_confirm(f)) { if (sLkUseFd >= 0) { lk_close(sLkUseFd); sLkUseFd = -1; } return; }
    const bool cart = sLkJoinInGame ? (sGb[0].present && sGb[0].file != nullptr) : (sLkSlot1 && gb_load(0, *sLkSlot1)); // (con el juego corriendo: el que ya esta puesto)
    static u8 jh[0x160];
    memset(jh, 0, sizeof jh);
    lk_put32(jh, cart ? (u32)sGb[0].e.version : 0xFFFFFFFFu);
    lk_put32(jh + 4, cart && sGb[0].e.romHeader);
    if (cart) memcpy(jh + 8, sGb[0].e.header, 0x150);
    lk_put32(jh + 8 + 0x150, cart ? sGb[0].fileSize : 0);
    lk_put32(jh + 0x15C, cart ? lk_sum(sGb[0].file, sGb[0].fileSize) : 0);
    int s = sLkUseFd >= 0 ? sLkUseFd : lk_connect(f.ip, f.port); // (red local: ya conectado)
    sLkUseFd = -1;
    int st = -1, player = 0;
    if (s >= 0) {
        if (s < LKU_FD) lk_nonblock(s);
        u8 h[8 + LK_PEER_BYTES], r[12];
        memcpy(h, "PSLQ", 4); lk_put32(h + 4, LK_JOIN); lk_put_peer(h + 8, sLkMe);
        if (lk_io(s, h, sizeof h, true) && lk_io(s, jh, sizeof jh, true) && (!cart || lk_io(s, sGb[0].file, sGb[0].fileSize, true)) && lk_io(s, r, 4, false)) {
            st = (int)lk_get32(r);
            if (st == LK_OK) { if (lk_io(s, r + 4, 8, false)) player = (int)lk_get32(r + 4); else st = -1; }
        }
    }
    // Con un 3DS anfitrion este 3DS corre la misma batalla (se ve en su pantalla de arriba); con una Wii U, modo control
    // (link_seguir.txt lo cambia a seguir tambien con la Wii U)
    const int sFollow = sLkJoinInGame || f.p.type == 0 || host_flag("link_seguir") == 1; // (desde el juego siempre se siguen: su memoria es del juego)
    const auto dropCart = [&]() { if (cart && !sLkJoinInGame) { if (sGb[0].vcMounted) { archiveUnmount(kGbVcDev[0]); sGb[0].vcMounted = false; } free(sGb[0].file); free(sGb[0].orig); GB_FREE_ROM(sGb[0]); sGb[0] = GbSlot{}; } };
    if (sFollow || st != LK_OK) dropCart(); // (en modo control el cartucho se queda cargado: ahi llegan los cambios del jugador 1)
    if (st != LK_OK) {
        if (s >= 0) lk_close(s);
        lk_message(st == LK_FULL ? "The Wii U already has 4 players" : st == LK_NOTLINKED ? "That Wii U is not linked" : st == LK_BUSY ? "That Wii U is not playing yet" : "No answer from the Wii U", nullptr);
        return;
    }
    sLkGs.sock = s; sLkGs.player = player; sLkGs.host = f; sLkGs.rn = 0; sLkGs.rHead = sLkGs.rTail = 0;
    sLkGs.out.n = sLkGs.out.pos = 0;
    sLkGs.qn = 0; sLkGs.anyB = false; sLkBatFresh = sLkSelFresh = false;
    lk_nodelay(s);
    sLkGs.lastIn = sLkGs.lastSend = sLkGs.lastOut = svcGetSystemTick(); sLkGs.note[0] = 0; sLkGs.dirty = true;
    sGbGuest = true;
    logf("[invitado] dentro de %s como jugador %d (%s), %s\n", f.p.name, player, sLkSlot1 ? sLkSlot1->name : "sin cartucho",
         sFollow ? "siguiendo sus batallas" : "como control y tablero");
    if (sFollow) {
        sGbBatMe = (u32)(player - 1) & 1;
        lk_send_msg(s, "PSLF", nullptr, 0); // este 3DS corre las batallas con la Wii U
        return;
    }
    // ---- modo control: el tablero lee del espejo que manda la Wii U; aqui se queda hasta salir ----
    u32 out = 0;
    if (R_FAILED(svcControlMemory(&out, BLOB_BASE, 0, BLOB_SIZE, MEMOP_ALLOC, (MemPerm)(MEMPERM_READ | MEMPERM_WRITE)))) {
        sLkGsCtrl = true; lk_guest_close("sin memoria para el tablero"); sLkGsCtrl = false;
        dropCart();
        lk_message("Not enough memory", nullptr);
        return;
    }
    memset((void*)BLOB_BASE, 0, BLOB_SIZE);
    memcpy((void*)BLOB_BASE, blob_bin, blob_bin_size); // (los datos que el tablero lee del juego)
    const bool uiWas = sGbUiOn;
    sLkGsCtrl = true;
    sGbUiOn = true;
    sPfHint = ""; sLkPfSent = false; sLkPfShown = false;
    sGbGuestCtrl = true;
    sGbBatMe = 0; // el espejo ya viene con el lado de este jugador primero
    u32 frames = 0, mirrors0 = sLkGsMirrors;
    const u64 t0 = svcGetSystemTick();
    while (sLkGs.sock >= 0) {
        if (!aptMainLoop()) { lk_guest_close("se cierra el juego"); break; }
        lk_guest_frame();
        if (sLkGs.sock < 0) break;
        gb_bat_tick();
        lk_guest_profile();
        gspWaitForVBlank();
        frames++;
    }
    logf("[invitado] modo control: %lu vueltas y %lu espejos en %lu s\n", (unsigned long)frames, (unsigned long)(sLkGsMirrors - mirrors0),
         (unsigned long)((svcGetSystemTick() - t0) / 268111856ull));
    lk_put32((u8*)BLOB_BAT_ON, 0);
    gb_bat_tick(); // el tablero se limpia
    sGbUiOn = uiWas;
    sPfHint = "L / R: switch"; sLkPfShown = false;
    sGbGuestCtrl = false;
    sLkGsCtrl = false;
    gb_flush_slot(0, "al salir de la Wii U");
    dropCart();
    svcControlMemory(&out, BLOB_BASE, 0, BLOB_SIZE, MEMOP_FREE, (MemPerm)0);
    if (sLkGsLost) lk_message("Lost the connection to the Wii U.", "Tap the Wii U in Link to join again.");
    else lk_message("You left the Wii U game.", sLkGs.note[0] ? sLkGs.note : nullptr);
}
// cada cuadro del juego (host_pump) y mientras el juego espera datos (host_lb_wait)
static void lk_guest_frame(void) {
    LkGuestConn& g = sLkGs;
    if (g.sock < 0) return;
    const u64 now = svcGetSystemTick();
    for (;;) { // lo que llega
        const u32 want = g.rn < 8 ? 8 : 8 + lk_get32(g.rx + 4);
        if (want > sizeof g.rx) { lk_guest_close("mensaje demasiado grande"); return; }
        const int got = lk_recv(g.sock, g.rx + g.rn, want - g.rn);
        if (got == 0 || (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) { lk_guest_close("se corto la conexion"); return; }
        if (got < 0) break;
        g.rn += (u32)got;
        g.lastIn = now; // (cualquier dato cuenta: un mensaje grande puede tardar segundos en llegar completo)
        if (g.rn < 8 || g.rn < 8 + lk_get32(g.rx + 4)) continue;
        const u32 len = lk_get32(g.rx + 4);
        g.lastIn = now;
        if (!memcmp(g.rx, "PSLL", 4)) {
            for (u32 i = 0; i < len; i++) {
                if (g.rTail - g.rHead >= LK_LB_RING) { logf("[invitado] se lleno la batalla\n"); break; }
                g.ring[g.rTail++ % LK_LB_RING] = g.rx[8 + i];
            }
        } else if (!memcmp(g.rx, "PSLM", 4)) {
            if (sLkGsCtrl) { lk_guest_mirror(g.rx + 8, len); sLkGsMirrors++; }
            else lk_guest_sel_only(g.rx + 8, len); // sigue las batallas: de lo que manda el anfitrion solo la eleccion
        } else if (!memcmp(g.rx, "PSLG", 4)) {
            u8 a[4]; lk_put32(a, lk_guest_take_gb(g.rx + 8, len) ? LK_OK : LK_IOERR);
            if (lk_out_wait(g.sock, g.out)) lk_send_msg(g.sock, "PSLA", a, 4);
            if (lk_get32(a) == LK_OK) { snprintf(g.note, sizeof g.note, "Your Game Pak was changed by Player 1"); lk_note(g.note); g.dirty = true; }
        } else if (!memcmp(g.rx, "PSLS", 4) && len == 4 + sizeof sLkSelSetup) { // el anfitrion (otro 3DS): elige aqui tu equipo
            memcpy(sLkSelSetup, g.rx + 12, sizeof sLkSelSetup);
            sLkSelReq = (u32)(g.rx[8] + 1) | ((u32)g.rx[9] << 8);
            logf("[eleccion] el anfitrion pide elegir aqui el equipo del jugador %d\n", g.rx[8] + 1);
            if (lk_out_wait(g.sock, g.out)) lk_send_msg(g.sock, "PSLK", nullptr, 0);
        } else if (!memcmp(g.rx, "PSLE", 4)) { g.rn = 0; lk_guest_close("la Wii U lo saco"); return; }
        g.rn = 0;
    }
    if (now - g.lastIn > 268111856ull * 6) { lk_guest_close("la Wii U no contesta (6 latidos sin llegar)"); return; }
    if (now - g.lastSend < 268111856ull / 60) return; // los botones se leen unas 60 veces por segundo
    if (sLkGsCtrl) { // mientras la Wii U diga que sigue en ese menu, el contador que el tablero mira avanza aqui
        if (sLkBatFresh && BLOB_BAT_TICK) lk_put32((u8*)BLOB_BAT_TICK, lk_get32((const u8*)BLOB_BAT_TICK) + 1);
        if (sLkSelFresh && BLOB_SEL) lk_put32((u8*)BLOB_SEL, lk_get32((const u8*)BLOB_SEL) + 1);
    } else if (sLkSelFresh && BLOB_SEL && !(BLOB_BAT_ON && intro_be(BLOB_BAT_ON) != 0)) lk_put32((u8*)BLOB_SEL, lk_get32((const u8*)BLOB_SEL) + 1);
    g.lastSend = now;
    hidScanInput();
    const u32 k = hidKeysHeld(), d = hidKeysDown();
    // Leave con la pluma solo en la pantalla de espera. Dentro de una batalla (aunque el tablero muestre otra vista o
    // este oculto en ese momento) o eligiendo Pokemon, un toque ahi no saca al jugador: se sale con L+R+START.
    const bool inBattle = BLOB_BAT_ON && intro_be(BLOB_BAT_ON) != 0;
    const bool board = inBattle || sSelShown || sLkPfShown; // la pantalla de abajo es del tablero, de la eleccion de Pokemon o de Profile
    if (!board && (d & KEY_TOUCH)) { touchPosition tp; hidTouchRead(&tp); if (tp.py >= 182 && tp.px >= 84 && tp.px < 236) { lk_guest_close("salio (boton Leave)"); return; } }
    u16 b = 0;
    if (!(k & KEY_L && k & KEY_R)) {
        if (k & KEY_A) b |= 0x8000;
        if (k & KEY_B) b |= 0x4000;
        if (k & KEY_Y) b |= 0x2000;
        if (k & KEY_START) b |= 0x1000;
        if (k & KEY_DUP) b |= 0x0800;
        if (k & KEY_DDOWN) b |= 0x0400;
        if (k & KEY_DLEFT) b |= 0x0200;
        if (k & KEY_DRIGHT) b |= 0x0100;
        if (k & (KEY_L | KEY_ZL)) b |= 0x0020;
        if (k & KEY_R) b |= 0x0010;
        if (k & (KEY_X | KEY_CSTICK_UP | KEY_CPAD_UP)) b |= 0x0008;
        if (k & (KEY_SELECT | KEY_CSTICK_DOWN | KEY_CPAD_DOWN)) b |= 0x0004;
        if (k & (KEY_CSTICK_LEFT | KEY_CPAD_LEFT)) b |= 0x0002;
        if (k & (KEY_ZR | KEY_CSTICK_RIGHT | KEY_CPAD_RIGHT)) b |= 0x0001;
    } else if (d & KEY_START) { lk_guest_close("salio (L+R+START)"); return; }
    b |= gb_bat_buttons();
    if (sLkGsCtrl || !inBattle) b |= gb_sel_buttons(); // (en la batalla que sigue este 3DS los lee su juego, host_3ds.cpp)
    // Solo los cambios, en orden y sin perder ninguno (un toque en el tablero es "aprieta" y "suelta"); la Wii U los
    // aplica de uno en uno. Sin cambios, un latido por segundo dice que este 3DS sigue aqui.
    if (!g.anyB || b != g.lastB) {
        if (g.qn < 16) g.q[g.qn++] = b; else g.q[15] = b;
        g.lastB = b; g.anyB = true;
    }
    while (g.qn) {
        const u8 in[4] = { (u8)(g.q[0] >> 8), (u8)g.q[0], 0, 0 };
        const int r = lk_out_send(g.sock, g.out, "PSLI", in, 4);
        if (r < 0) { lk_guest_close("se corto la conexion"); return; }
        if (r == 0) break; // el anterior no ha salido: en la vuelta que sigue
        g.qn--; memmove(&g.q[0], &g.q[1], sizeof g.q[0] * g.qn); g.lastOut = now;
    }
    if (now - g.lastOut > 268111856ull) {
        const int r = lk_out_send(g.sock, g.out, "PSLP", nullptr, 0);
        if (r < 0) { lk_guest_close("se corto la conexion"); return; }
        if (r > 0) g.lastOut = now;
    }
    if (!board && g.dirty) { g.dirty = false; lk_guest_status(g.host, g.player, g.note); }
    if (board) g.dirty = true; // al acabar la batalla se vuelve a dibujar
}

// ---- para port/ps_linkbat.c (tramp.s / blob_host.c) ----
// Prueba sin red: con batalla_seguir.txt se repite sdmc:/3ds/pokestadium/batalla.rec (grabado en la Wii U)
static int sLbFileMode = -1;
static u8* sLbFile;
static u32 sLbFileSize, sLbFilePos;
static bool lk_lb_file(void) {
    if (sLbFileMode < 0) {
        sLbFileMode = 0;
        if (host_flag("batalla_seguir") != 0xFFFFFFFFu) {
            if (FILE* f = fopen("sdmc:/3ds/pokestadium/batalla.rec", "rb")) {
                fseek(f, 0, SEEK_END); sLbFileSize = (u32)ftell(f); fseek(f, 0, SEEK_SET);
                sLbFile = (u8*)malloc(sLbFileSize ? sLbFileSize : 1);
                if (fread(sLbFile, 1, sLbFileSize, f) == sLbFileSize) sLbFileMode = 1;
                fclose(f);
                logf("[linkbat] batalla.rec: %lu bytes\n", (unsigned long)sLbFileSize);
            }
        }
    }
    return sLbFileMode == 1;
}
// Este 3DS sigue la batalla de su anfitrion (2), o es el anfitrion de un 3DS que la sigue (1: graba y la manda)
extern "C" u32 host_lb_mode(void) { return lk_lb_file() || sLkGs.sock >= 0 ? 2 : ps_link_lb_guests() > 0 ? 1 : 0; }
extern "C" void host_lb_write(const void* p, u32 n) { if (sLkGs.sock < 0) ps_link_lb_write(p, n); }
// cartuchos con dueno, para el juego de este 3DS cuando es anfitrion (blob_host.c): lo mismo que usa la Wii U
extern "C" u32 host_pak(u32 op, u32 a, u32 b) {
    if (op == 0) return (u32)ps_pak_allowed((int)a, (int)b);
    if (op == 1) return (u32)ps_pak_owner((int)a);
    ps_pak_unlock((int)a);
    return 0;
}
// El equipo de un 3DS invitado se elige en su consola (fragment61_2D78B0.c, ps_sel_host en blob_host.c)
static LkGuest* lk_sel_guest(u32 ctrl) {
    for (LkGuest& g : sLkG) if (g.sock >= 0 && (u32)g.slot == ctrl) return &g;
    return nullptr;
}
extern "C" u32 host_sel(u32 op, u32 a, void* p, u32 n) {
    const u64 now = svcGetSystemTick();
    if (op == 0) { LkGuest* g = lk_sel_guest(a); return g && g->lbCap ? 1u : 0u; }
    if (op == 1) {
        LkGuest* g = lk_sel_guest((a >> 8) & 0xFF);
        if (!g || n != sizeof sLkSelSetup) return 0;
        u8 h[4] = { (u8)(a & 0xFF), (u8)((a >> 8) & 0xFF), 0, 0 };
        g->selSt = lk_out_wait(g->sock, g->out) && lk_send_msg(g->sock, "PSLS", h, 4, (const u8*)p, n) ? 1 : 0;
        g->selAsk = now;
        logf("[eleccion] jugador %d: se le pide elegir en su 3DS (%s)\n", g->slot + 1, g->selSt ? "mandado" : "no salio");
        return g->selSt;
    }
    if (op == 2) {
        LkGuest* g = lk_sel_guest(a);
        if (!g || !g->selSt) { logf("[eleccion] jugador %lu: se fue; se elige aqui\n", (unsigned long)a + 1); return 3; }
        if (g->selSt == 1 && now - g->selAsk > 268111856ull * 3) { g->selSt = 0; logf("[eleccion] jugador %d: su 3DS no contesto (version vieja?); se elige aqui\n", g->slot + 1); return 3; }
        if (g->selSt == 3) { if (n >= sizeof g->selRes) memcpy(p, g->selRes, sizeof g->selRes); g->selSt = 0; return 1; }
        if (g->selSt == 4) { g->selSt = 0; return 2; }
        return 0;
    }
    if (op == 3) {
        const u32 r = sLkGs.sock >= 0 ? sLkSelReq : 0;
        if (r && n >= sizeof sLkSelSetup) memcpy(p, sLkSelSetup, sizeof sLkSelSetup);
        sLkSelReq = 0;
        return r;
    }
    if (op == 4) {
        if (sLkGs.sock < 0) return 0;
        u8 h[4] = { (u8)a, 0, 0, 0 };
        const bool ok = lk_out_wait(sLkGs.sock, sLkGs.out) && lk_send_msg(sLkGs.sock, "PSLR", h, 4, (const u8*)p, a == 1 ? n : 0);
        logf("[eleccion] se le manda al anfitrion: %s (%s)\n", a == 1 ? "el equipo" : "regreso", ok ? "ok" : "no salio");
        return ok;
    }
    return 0;
}
extern "C" u32 host_lb_turn(u32 n) { return sLkGs.sock >= 0 ? 1u : (u32)ps_link_lb_turn(n); }
extern "C" u32 host_lb_read(void* p, u32 n) {
    if (lk_lb_file()) {
        if (n > sLbFileSize - sLbFilePos) n = sLbFileSize - sLbFilePos;
        memcpy(p, sLbFile + sLbFilePos, n);
        sLbFilePos += n;
        return n;
    }
    LkGuestConn& g = sLkGs;
    u32 i = 0;
    for (; i < n && g.rHead != g.rTail; i++) ((u8*)p)[i] = g.ring[g.rHead++ % LK_LB_RING];
    return i;
}
// En batalla, una espera de mas de medio segundo (esta consola va adelante y espera a la otra): un aviso abajo en la
// pantalla de arriba, encima del ultimo cuadro. Se pinta en las dos paginas; al seguir la batalla el juego la redibuja.
static void lk_wait_banner(void) {
    static u8 buf[240 * 320 * 3];
    u8* const bottom = sGbFb;
    sGbFb = buf;
    const int x0 = 70, x1 = 250, y0 = 198, y1 = 228;
    gb_panel(x0, y0, x1 - x0, y1 - y0, 0x101A66, 0xFFD830, 2, 255);
    gb_label(160, y0 + 8, "Waiting for the other player...", 0xFFFFFF, kUiFontSm, true);
    sGbFb = bottom;
    const GSPGPU_FramebufferFormat fmt = gfxGetScreenFormat(GFX_TOP);
    const int bpp = fmt == GSP_RGBA8_OES ? 4 : fmt == GSP_BGR8_OES ? 3 : fmt == GSP_RGB565_OES ? 2 : 0;
    for (int page = 0; bpp && page < 2; page++) {
        u16 fw = 0, fh = 0;
        u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &fw, &fh);
        if (!fb || fw != 240) continue;
        const int step = fh >= 800 ? 2 : 1;
        for (int ux = x0; ux < x1; ux++) for (int k = 0; k < step; k++) {
            const int x = (ux + 40) * step + k;
            if (x >= (int)fh) continue;
            u8* col = fb + (size_t)x * 240 * bpp;
            const u8* q = buf + (size_t)ux * 240 * 3;
            for (int row = 239 - (y1 - 1); row <= 239 - y0; row++) {
                u8* p = col + row * bpp;
                const u8 b = q[row * 3], g = q[row * 3 + 1], r = q[row * 3 + 2];
                if (bpp == 3) { p[0] = b; p[1] = g; p[2] = r; }
                else if (bpp == 4) { p[0] = 255; p[1] = b; p[2] = g; p[3] = r; }
                else { const u16 v = (u16)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)); p[0] = (u8)v; p[1] = (u8)(v >> 8); }
            }
        }
        gfxFlushBuffers();
        gfxScreenSwapBuffers(GFX_TOP, false);
        gspWaitForVBlank();
    }
}
static void lk_wait_note(void) {
    static u64 sStart, sLast;
    static bool sShown;
    const u64 now = svcGetSystemTick();
    if (now - sLast > 268111856ull / 10) { sStart = now; sShown = false; } // (una espera nueva)
    sLast = now;
    if (sShown || now - sStart < 268111856ull / 2) return;
    if (!(BLOB_BAT_ON && intro_be(BLOB_BAT_ON) != 0) || !(sLkGs.sock >= 0 || (sLkuOn && sLkuHost))) return;
    sShown = true;
    logf("[linkbat] esperando a la otra consola (aviso en pantalla)\n");
    lk_wait_banner();
}
extern "C" void host_lb_wait(void) {
    sLbWaitTick = svcGetSystemTick();
    lk_wait_note();
    if (sLkGs.sock < 0 && !lk_lb_file()) { ps_link_lb_wait(); return; } // anfitrion: esperando a que el invitado alcance el turno
    svcSleepThread(2000000);
    lk_guest_frame();
    gb_bat_tick();
    if (sLkGs.sock >= 0 && !(BLOB_BAT_ON && intro_be(BLOB_BAT_ON) != 0)) { // fuera de la batalla: su Profile y la pantalla de arriba
        lk_guest_profile();
        lk_guest_top(false);
    }
}
extern "C" void host_lb_note(u32 turn, u32 ok) {
    if (sLkGs.sock < 0) return;
    u8 d[8]; lk_put32(d, turn); lk_put32(d + 4, ok);
    if (lk_out_wait(sLkGs.sock, sLkGs.out)) lk_send_msg(sLkGs.sock, "PSLT", d, 8);
    if (!ok) { snprintf(sLkGs.note, sizeof sLkGs.note, "Out of sync with the Wii U (turn %lu)", (unsigned long)turn); lk_note(sLkGs.note); }
}
#else
static void lk_guest_session(const LkFound& f) { (void)f; lk_message("Join from a 3DS", nullptr); }
static bool lk_guest_joined(void) { return false; }
#endif

#ifdef __3DS__
// al cerrar el juego: sin cerrar la red que abrio Link, el 3DS se queda colgado al salir (host_exit_game)
static void lk_shutdown(void) {
    lk_guest_close("se cierra el juego");
    ps_link_host_exit(); // los 3DS invitados de este
    logf("[link] cierre: invitado listo, sockets udp=%d tcp=%d, red propia=%d\n", sLkUdp, sLkTcp, (int)sLkSocOwn);
    log_sync();
    lk_net_close();
    logf("[link] cierre: sockets cerrados\n");
    log_sync();
    if (sLkSocOwn) { lk_soc_exit(); log_sync(); }
}
#endif
