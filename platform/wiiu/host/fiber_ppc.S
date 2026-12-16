# Fibras del juego en PowerPC (Wii U, ABI EABI): cambio de contexto propio y regreso del interprete MIPS.
# PsPpcCtx: r1 (0), lr (4), cr (8), r14-r31 (12..83), f14-f31 (88..231), fpscr (232)
    .text
    .align 2

    .global ps_ppc_ctx_switch
    .type ps_ppc_ctx_switch, @function
# void ps_ppc_ctx_switch(PsPpcCtx* save, PsPpcCtx* load)
ps_ppc_ctx_switch:
    mflr    %r0
    stw     %r1, 0(%r3)
    stw     %r0, 4(%r3)
    mfcr    %r5
    stw     %r5, 8(%r3)
    stmw    %r14, 12(%r3)
    stfd    %f14, 88(%r3)
    stfd    %f15, 96(%r3)
    stfd    %f16, 104(%r3)
    stfd    %f17, 112(%r3)
    stfd    %f18, 120(%r3)
    stfd    %f19, 128(%r3)
    stfd    %f20, 136(%r3)
    stfd    %f21, 144(%r3)
    stfd    %f22, 152(%r3)
    stfd    %f23, 160(%r3)
    stfd    %f24, 168(%r3)
    stfd    %f25, 176(%r3)
    stfd    %f26, 184(%r3)
    stfd    %f27, 192(%r3)
    stfd    %f28, 200(%r3)
    stfd    %f29, 208(%r3)
    stfd    %f30, 216(%r3)
    stfd    %f31, 224(%r3)
    mffs    %f0
    stfd    %f0, 232(%r3)

    lwz     %r1, 0(%r4)
    lwz     %r0, 4(%r4)
    mtlr    %r0
    lwz     %r5, 8(%r4)
    mtcrf   0xFF, %r5
    lmw     %r14, 12(%r4)
    lfd     %f14, 88(%r4)
    lfd     %f15, 96(%r4)
    lfd     %f16, 104(%r4)
    lfd     %f17, 112(%r4)
    lfd     %f18, 120(%r4)
    lfd     %f19, 128(%r4)
    lfd     %f20, 136(%r4)
    lfd     %f21, 144(%r4)
    lfd     %f22, 152(%r4)
    lfd     %f23, 160(%r4)
    lfd     %f24, 168(%r4)
    lfd     %f25, 176(%r4)
    lfd     %f26, 184(%r4)
    lfd     %f27, 192(%r4)
    lfd     %f28, 200(%r4)
    lfd     %f29, 208(%r4)
    lfd     %f30, 216(%r4)
    lfd     %f31, 224(%r4)
    lfd     %f0, 232(%r4)
    mtfsf   0xFF, %f0
    blr
    .size ps_ppc_ctx_switch, .-ps_ppc_ctx_switch

    .global ps_ppc_fiber_trampoline
    .type ps_ppc_fiber_trampoline, @function
# Primer "regreso" de una fibra nueva: r14 = PsFiber*
ps_ppc_fiber_trampoline:
    mr      %r3, %r14
    bl      ps_ppc_fiber_main
1:  b       1b
    .size ps_ppc_fiber_trampoline, .-ps_ppc_fiber_trampoline

    .global ps_ppc_mips_shim
    .type ps_ppc_mips_shim, @function
# El juego llamo a codigo MIPS dentro de un asset (el pool no se puede ejecutar). El manejador de ISI del host
# reanuda aqui con r11 = direccion llamada; r3/r4 = argumentos y lr intacto (regreso al llamador).
ps_ppc_mips_shim:
    stwu    %r1, -16(%r1)
    mflr    %r0
    stw     %r0, 20(%r1)
    mr      %r5, %r4
    mr      %r4, %r3
    mr      %r3, %r11
    bl      ps_call_fragment_func
    lwz     %r0, 20(%r1)
    mtlr    %r0
    addi    %r1, %r1, 16
    blr
    .size ps_ppc_mips_shim, .-ps_ppc_mips_shim
