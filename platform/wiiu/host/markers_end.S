# Ultimo objeto del enlace: marca el final del codigo y de los datos del juego
    .text
    .global ps_wiiu_text_end
ps_wiiu_text_end:
    blr
    .data
    .global gPsWiiuDataEnd
    .balign 4
gPsWiiuDataEnd:
    .long 0
