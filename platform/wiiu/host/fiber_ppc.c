/* Fibras para el juego en PowerPC (Wii U): cambio de contexto propio (fiber_ppc.S). */
#include "global.h"
#include "os/ps_os.h"

typedef struct { u32 sp, lr, cr; u32 r[18]; u32 pad; double f[18]; double fpscr; } PsPpcCtx;

struct PsFiber {
    PsPpcCtx ctx;
    void (*entry)(void*);
    void* arg;
    u8* stack;
};

void ps_ppc_ctx_switch(PsPpcCtx* save, PsPpcCtx* load);
void ps_ppc_fiber_trampoline(void);

#define MAX_FIBERS 32
// 256 KB como pide el juego (os_thread.c, PS_STACK_SIZE). Con 64 KB el GB Tower desbordaba la pila: cada entrada al
// codigo traducido del emulador (s2c.py) usa ~16.5 KB y se anida (C -> traducido -> C -> traducido)
#define STACK_SIZE (256 * 1024)
#define STACK_GUARD 0x5053474Bu // "PSGK": las ultimas palabras de abajo de cada pila; si cambian, se desbordo
static struct PsFiber sFibers[MAX_FIBERS] __attribute__((aligned(8)));
static u8 sStacks[MAX_FIBERS][STACK_SIZE] __attribute__((aligned(16)));
static u8 sUsed[MAX_FIBERS];
static struct PsFiber sBoot __attribute__((aligned(8)));

PsFiber* ps_fiber_current_boot(void) { return &sBoot; }

void ps_ppc_fiber_main(struct PsFiber* f) {
    f->entry(f->arg);
    for (;;) {}
}

PsFiber* ps_fiber_create(void (*entry)(void*), void* arg, u32 stackSize) {
    (void)stackSize;
    for (int i = 0; i < MAX_FIBERS; i++) {
        if (sUsed[i]) continue;
        sUsed[i] = 1;
        struct PsFiber* f = &sFibers[i];
        f->entry = entry;
        f->arg = arg;
        f->stack = sStacks[i];
        for (int k = 0; k < 16; k++) ((u32*)f->stack)[k] = STACK_GUARD;
        for (int k = 0; k < 18; k++) { f->ctx.r[k] = 0; f->ctx.f[k] = 0; }
        f->ctx.r[0] = (u32)f; /* r14 = fibra */
        f->ctx.cr = 0;
        f->ctx.fpscr = 0;
        /* pila alineada a 16 con el enlace de regreso en cero (fin de la cadena de marcos) */
        u32* top = (u32*)(f->stack + STACK_SIZE - 32);
        top[0] = 0;
        top[1] = 0;
        f->ctx.sp = (u32)top;
        f->ctx.lr = (u32)ps_ppc_fiber_trampoline;
        return f;
    }
    ps_printf("[fiber] sin fibras libres\n");
    return NULL;
}

static void fiber_check(struct PsFiber* f) {
    static u8 sTold[MAX_FIBERS];
    if (f == &sBoot) return;
    const int i = (int)(f - sFibers);
    if (sTold[i]) return;
    for (int k = 0; k < 16; k++)
        if (((u32*)f->stack)[k] != STACK_GUARD) { sTold[i] = 1; ps_printf("[fiber] la pila de la fibra %d se desbordo (%d KB)\n", i, STACK_SIZE / 1024); return; }
}
void ps_fiber_switch(PsFiber* from, PsFiber* to) { fiber_check(from); ps_ppc_ctx_switch(&from->ctx, &to->ctx); }

void ps_fiber_destroy(PsFiber* f) {
    if (f == NULL || f == &sBoot) return;
    sUsed[f - sFibers] = 0;
}
