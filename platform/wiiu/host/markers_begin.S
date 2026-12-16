# Primer objeto del enlace: marca el inicio del codigo y de los datos del juego (ver ps_platform_is_native)
    .text
    .global ps_wiiu_text_begin
ps_wiiu_text_begin:
    blr
    .section .rodata
    .global gPsWiiuDataBegin
    .balign 4
gPsWiiuDataBegin:
    .long 0
