// Conexion directa con un 3DS, sin router: la "conexion local" de Nintendo (UDS), la misma que usaba Smash para que el
// 3DS fuera control de la Wii U. La Wii U crea la red (nn_uds.rpl) y el 3DS se une (nwm::UDS, libctru).
//
// La Wii U crea la red mientras corre el juego; el Link (gb_link.inc, lku_*) va encima con su flujo confiable. Corre en su
// propio hilo: las llamadas de nn_uds pueden tardar y el juego no debe esperarlas.
#include <wut.h>
#include <nn/uds.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../../ps_uds_ids.h"

extern "C" void wiiu_log(const char*);
namespace U = nn::uds::Cafe;

#include <coreinit/mutex.h>

static OSThread sThr;
static uint8_t* sStack;
static volatile int sQuit, sRunning, sNetUp;
static uint8_t sApp[64];
static uint32_t sAppN;
static volatile uint32_t sNodes; // los nodos conectados (bit n-1 = nodo n)

// El hilo de la red no escribe el log.txt el mismo (dos hilos abriendo el archivo de la SD a la vez): deja las lineas
// aqui y el hilo del juego las escribe (uds_log_flush, cada vuelta).
#define ULOG_N 48
static char sLogQ[ULOG_N][160];
static volatile uint32_t sLogHead, sLogTail, sLogLost;
static OSMutex sLogLock;
static volatile int sLogInit;
static void ulog(const char* fmt, ...) {
    char b[160];
    va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (!sLogInit) { wiiu_log(b); return; }
    OSLockMutex(&sLogLock);
    if (sLogTail - sLogHead < ULOG_N) { memcpy(sLogQ[sLogTail % ULOG_N], b, sizeof b); sLogTail = sLogTail + 1; } else sLogLost = sLogLost + 1;
    OSUnlockMutex(&sLogLock);
}
static void uds_log_flush(void) {
    if (!sLogInit) return;
    for (;;) {
        char b[160];
        OSLockMutex(&sLogLock);
        const bool any = sLogHead != sLogTail;
        if (any) { memcpy(b, sLogQ[sLogHead % ULOG_N], sizeof b); sLogHead = sLogHead + 1; }
        OSUnlockMutex(&sLogLock);
        if (!any) break;
        wiiu_log(b);
    }
}
static uint32_t rv(nn::Result r) { uint32_t v; memcpy(&v, &r, sizeof v); return v; }

// Paquetes que van y vienen: dos filas entre el juego y este hilo (todas las llamadas de nn_uds las hace el hilo)
#define UQ 64
#define UMAX 0x5C6
struct UPkt { uint16_t node, n; uint8_t d[UMAX]; };
static UPkt sIn[UQ], sOut[UQ];
static volatile uint32_t sInHead, sInTail, sOutHead, sOutTail;
static OSMutex sLock;
static uint32_t sDropIn, sDropOut;

static int uds_main(int, void*) {
    void* work = memalign(0x1000, U::kWorkMemorySize);
    static uint8_t buf[(UMAX + 3) & ~3] __attribute__((aligned(64))); // ReceiveFrom pide un tamano multiplo de 4 (UMAX = 1478 no lo es)
    if (!work) { ulog("[local] sin memoria\n"); sRunning = 0; return 0; }
    nn::Result r = U::Initialize(work, U::kWorkMemorySize);
    ulog("[local] Initialize: %08X %s\n", (unsigned)rv(r), r.IsSuccess() ? "bien" : "FALLO");
    if (r.IsFailure()) { free(work); sRunning = 0; return 0; }
    const uint32_t lcid = U::CreateLocalCommunicationId(PS_UDS_UNIQUE, false);
    r = U::CreateNetwork(PS_UDS_ID8, 4, lcid, PS_UDS_PASS, sizeof PS_UDS_PASS, 0, sApp, sAppN);
    ulog("[local] CreateNetwork (id %08X, el 3DS busca %08X): %08X %s\n", (unsigned)lcid, (unsigned)PS_UDS_WLANCOMM, (unsigned)rv(r), r.IsSuccess() ? "bien" : "FALLO");
    U::EndpointDescriptor fd = 0;
    bool net = r.IsSuccess(), ep = false;
    if (net) {
        r = U::CreateEndpoint(&fd);
        ep = r.IsSuccess();
        if (ep) r = U::Attach(&fd, UDS_BROADCAST_NODE_ID, PS_UDS_DATACH, 0x3000);
        ulog("[local] endpoint: %08X\n", (unsigned)rv(r));
        r = U::AllowToConnect();
        ulog("[local] AllowToConnect: %08X; la red local esta abierta\n", (unsigned)rv(r));
        sNetUp = 1;
    }
    while (net && !sQuit) {
        if (U::PollStateChange(U::UDS_POLL_NONBLOCK).IsSuccess()) {
            U::ConnectionStatus st;
            memset(&st, 0, sizeof st);
            if (U::GetConnectionStatus(&st).IsSuccess()) {
                sNodes = st.nodeBitmask;
                ulog("[local] estado %u: %u nodos, mascara %04X\n", (unsigned)st.status, (unsigned)st.totalNodes, (unsigned)st.nodeBitmask);
            }
        }
        for (int k = 0; ep && k < 32; k++) {
            uint32_t n = 0;
            uint16_t node = 0;
            r = U::ReceiveFrom(fd, buf, &n, &node, sizeof buf, U::UDS_RECEIVE_NONBLOCK);
            if (r.IsFailure() || n == 0) {
                static uint32_t sLast = 0, sN = 0;
                if (r.IsFailure() && rv(r) != sLast && sN < 10) { sN++; sLast = rv(r); ulog("[local] ReceiveFrom: %08X\n", (unsigned)rv(r)); }
                break;
            }
            { static uint32_t sRx; if (sRx < 12) ulog("[local] recibido del nodo %u: %u bytes '%c%c' tipo %u\n", (unsigned)node, (unsigned)n, buf[0], buf[1], (unsigned)buf[2]); sRx++; }
            OSLockMutex(&sLock);
            if (sInTail - sInHead < UQ) { UPkt& p = sIn[sInTail % UQ]; p.node = node; p.n = (uint16_t)(n < UMAX ? n : UMAX); memcpy(p.d, buf, p.n); sInTail = sInTail + 1; }
            else sDropIn++;
            OSUnlockMutex(&sLock);
        }
        for (int k = 0; ep && k < 32; k++) {
            OSLockMutex(&sLock);
            const bool any = sOutHead != sOutTail;
            UPkt p;
            if (any) { p = sOut[sOutHead % UQ]; sOutHead = sOutHead + 1; }
            OSUnlockMutex(&sLock);
            if (!any) break;
            r = U::SendTo(fd, p.d, p.n, p.node, PS_UDS_DATACH, 1);
            { static uint32_t sTx; if (sTx < 12) ulog("[local] envio al nodo %u: %u bytes tipo %u: %08X\n", (unsigned)p.node, (unsigned)p.n, (unsigned)p.d[2], (unsigned)rv(r)); sTx++; }
            if (r.IsFailure()) { static uint32_t sN; if (sN++ < 8) ulog("[local] SendTo: %08X\n", (unsigned)rv(r)); }
        }
        OSSleepTicks(OSMillisecondsToTicks(1));
    }
    sNetUp = 0;
    if (ep) U::DestroyEndpoint(&fd);
    if (net) U::DestroyNetwork();
    U::Finalize();
    free(work);
    ulog("[local] red local cerrada (%u recibidos tirados, %u por mandar tirados)\n", (unsigned)sDropIn, (unsigned)sDropOut);
    sRunning = 0;
    return 0;
}

// app: lo que el 3DS ve al buscar ("PSLK" + quien es esta Wii U)
extern "C" int wiiu_uds_start(const void* app, uint32_t n) {
    if (sRunning) return 1;
    if (!sLogInit) { OSInitMutex(&sLogLock); sLogInit = 1; }
    sAppN = n < sizeof sApp ? n : sizeof sApp; memcpy(sApp, app, sAppN);
    sQuit = 0; sRunning = 1; sNetUp = 0; sNodes = 0;
    sInHead = sInTail = sOutHead = sOutTail = 0;
    OSInitMutex(&sLock);
    if (!sStack) sStack = (uint8_t*)memalign(16, 0x10000);
    if (!sStack || !OSCreateThread(&sThr, uds_main, 0, nullptr, sStack + 0x10000, 0x10000, 16, OS_THREAD_ATTRIB_AFFINITY_ANY)) {
        ulog("[local] no se pudo crear el hilo\n"); sRunning = 0; return 0;
    }
    OSSetThreadName(&sThr, "ps uds");
    OSResumeThread(&sThr);
    return 1;
}
extern "C" void wiiu_uds_stop(void) {
    if (!sRunning) return;
    // lo que falta por mandar (el aviso de despedida al 3DS) sale antes de cerrar la red
    for (int i = 0; i < 50 && sNetUp && sOutHead != sOutTail; i++) OSSleepTicks(OSMillisecondsToTicks(10));
    OSSleepTicks(OSMillisecondsToTicks(30));
    sQuit = 1;
    for (int i = 0; i < 300 && sRunning; i++) OSSleepTicks(OSMillisecondsToTicks(10));
    uds_log_flush();
}
extern "C" void wiiu_uds_send(uint16_t node, const void* p, uint32_t n) {
    if (!sNetUp || n > UMAX) return;
    OSLockMutex(&sLock);
    if (sOutTail - sOutHead < UQ) { UPkt& q = sOut[sOutTail % UQ]; q.node = node; q.n = (uint16_t)n; memcpy(q.d, p, n); sOutTail = sOutTail + 1; }
    else sDropOut++;
    OSUnlockMutex(&sLock);
}
extern "C" uint32_t wiiu_uds_recv(void* p, uint32_t max, uint16_t* node) {
    uds_log_flush();
    if (!sRunning) return 0;
    OSLockMutex(&sLock);
    uint32_t n = 0;
    if (sInHead != sInTail) { const UPkt& q = sIn[sInHead % UQ]; n = q.n < max ? q.n : max; memcpy(p, q.d, n); *node = q.node; sInHead = sInHead + 1; }
    OSUnlockMutex(&sLock);
    return n;
}
extern "C" uint32_t wiiu_uds_nodes(void) { return sNodes; }
