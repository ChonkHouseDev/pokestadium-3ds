#!/usr/bin/env bash
# Arma pokestadium.wuhb para Wii U (Aroma): el juego y el host en un solo ejecutable PowerPC big-endian.
#
# Requiere:
#   DEVKITPRO   devkitPro con devkitPPC y wut (dkp-pacman -S wiiu-dev)
#   LUS_WIIU    checkout de utsnik/libultraship, rama wiiu-release (interprete Fast3D + backend GX2)
# Uso: platform/wiiu/build_wiiu.sh <DECOMP_DIR con asm/us extraido y build/ del decomp> <SALIDA>
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
DECOMP=$(cd "$1" && pwd)
OUT=$(mkdir -p "$2" && cd "$2" && pwd)
DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
WUT=$DEVKITPRO/wut
LUS_WIIU=${LUS_WIIU:-/opt/lus-wiiu}
export PATH=$DEVKITPRO/devkitPPC/bin:$DEVKITPRO/tools/bin:$PATH
JOBS=${JOBS:-$(nproc)}
MACHDEP="-DESPRESSO -mcpu=750 -meabi -mhard-float"
CC="powerpc-eabi-gcc $MACHDEP"
# -G0: sin datos chicos (.sdata) en el juego: todo queda en .rodata/.data, dentro del rango que se traduce
GAMEFLAGS="${OPT:--O2} -g -G0 -msdata=none -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -nostdinc -fno-pic -fno-strict-aliasing -fwrapv -fno-aggressive-loop-optimizations -funsigned-char -fno-zero-initialized-in-bss -fno-toplevel-reorder \
 -std=gnu89 -w -DNON_MATCHING -DAVOID_UB -DVERSION_US=1 -DN_MICRO -D_MIPS_SZPTR=32 -DF3DEX_GBI_2 -DLANGUAGE_C -D_LANGUAGE_C \
 -D_MIPS_SZLONG=32 -D_MIPS_SZINT=32 -DNDEBUG -D_FINALROM -DBUILD_VERSION=VERSION_J -DPORT -DPS_WIIU -isystem $($CC -print-file-name=include) \
 -Wno-error=implicit-function-declaration -Wno-error=implicit-int -Wno-error=int-conversion -Wno-error=incompatible-pointer-types"
GAMEINC="-I$ROOT/include -I$ROOT/src -I$ROOT/src/libnaudio -I$ROOT -I$ROOT/lib/ultralib/include -I$ROOT/lib/ultralib/include/PR \
 -I$ROOT/lib/ultralib/include/ido -I$ROOT/lib/ultralib/src -I$ROOT/port"
HOSTFLAGS="-O2 -g -std=gnu11 -Wall -Wno-unused -ffunction-sections -fdata-sections -D__WIIU__ -D__WUT__ -I$WUT/include -I$DEVKITPRO/portlibs/wiiu/include -I$DEVKITPRO/portlibs/ppc/include"
mkdir -p $OUT/obj $OUT/data $OUT/port $OUT/gen $OUT/static

# 1) Codigo del juego (sin 64DD) y la parte en C de libultra (gu, audio, libc)
list() {
  (cd $ROOT && find src -name '*.c' ! -path 'src/libleo/*' | sort
   cd $ROOT && find lib/ultralib/src/gu lib/ultralib/src/audio lib/ultralib/src/libc -name '*.c' \
       ! -name loadtextureblockmipmap.c ! -name string.c ! -name us2dex_emu.c | sort)
}
compile_game() {
  local f=$1 o=$OUT/obj/$(echo $1 | tr / _).o
  if [ ! -f $o ] || [ $ROOT/$f -nt $o ]; then
    # Las variables static sin referencias por nombre se conservan (los datos las apuntan con direcciones del N64)
    (cd $ROOT && { echo "#line 1 \"$f\""; sed 's/^static /__attribute__((used)) static /' $f; } | $CC $GAMEFLAGS $GAMEINC -iquote $(dirname $ROOT/$f) -x c -c - -o $o) || { echo "FALLO $f"; return 1; }
  fi
}
export -f compile_game; export ROOT OUT CC GAMEFLAGS GAMEINC
list | xargs -P $JOBS -I{} bash -c 'compile_game {}'

# 2) Datos que el decomp aun tiene en ensamblador (extraidos de tu ROM)
# GB Tower: el nucleo del emulador y otras funciones siguen en ensamblador del N64: se traducen a C (paso 4b). Sus
# tablas de saltos guardan las direcciones del N64 (s2c_datos.py).
GBASM="$DECOMP/asm/us/fragments/1/fragment1_code_asm.s $DECOMP/asm/us/nonmatchings/fragments/1/fragment1_7F9A0/func_8120572C.s"
for s in $(cd $DECOMP && find asm/us/data -name '*.s'); do
  o=$OUT/data/$(echo $s | tr / _).o
  [ -f $o ] && continue
  src=$DECOMP/$s
  case $s in */fragments/1/*) python3 $ROOT/tools/port/s2c_datos.py $src $OUT/data/tmp1.s $GBASM; src=$OUT/data/tmp1.s;; esac
  # en PowerPC .word es de 2 bytes: .4byte
  sed -E -e 's/\.section \.late_rodata/.section .rodata/' -e 's/^(\s*(\/\*[^*]*\*\/)?\s*)\.word\b/\1.4byte/' -e 's/^(\s*(\/\*[^*]*\*\/)?\s*)\.half\b/\1.2byte/' $src > $OUT/data/tmp.s
  powerpc-eabi-as --fatal-warnings -mregnames -I $ROOT/port/asminc -I $DECOMP $OUT/data/tmp.s -o $o
done

# 3) Tablas de fragments: id -> entrada nativa y direccion del N64 -> simbolo nativo
powerpc-eabi-nm --defined-only $OUT/obj/*.o $OUT/data/*.o 2>/dev/null | awk 'NF==3{print $3}' | sort -u > $OUT/defined.txt
python3 $ROOT/tools/port/gen_frag_table.py $DECOMP/build/pokestadium-us.map $OUT/defined.txt $ROOT/port/generated/ps_frag_table.h > /dev/null

# 3b) Datos iniciales por fragment (port/ps_frag.c, PS_FRAG_DATA): en el N64 cada carga de un fragment trae de nuevo
# sus datos de la ROM. Aqui viven en el ejecutable: al arrancar se copian y cada carga los devuelve (si no, al volver
# al mapa del Stadium su animacion seguia donde se quedo y la pantalla se quedaba en negro). Como el 3DS (blob.ld),
# pero sin script de enlace: los objetos de cada fragment se juntan con ld -r entre dos marcas (.data y .bss).
FD=$OUT/fragdata; mkdir -p $FD $OUT/gen
echo "/* Generado por build_wiiu.sh */" > $OUT/gen/ps_frag_data.h
FRAGIN="$FD/m_all_start.o"; FRAGN=""
printf '.section .data\n.global __ps_fdata_start\n__ps_fdata_start:\n' | powerpc-eabi-as -o $FD/m_all_start.o
for n in $(cd $ROOT/src/fragments && ls | sort -n); do
  ls $OUT/obj/src_fragments_${n}_*.o >/dev/null 2>&1 || continue
  printf '.section .data\n.balign 8\n.global __ps_fd_%s_start\n__ps_fd_%s_start:\n.section .bss\n.balign 8\n.global __ps_fb_%s_start\n__ps_fb_%s_start:\n' $n $n $n $n | powerpc-eabi-as -o $FD/m_${n}_s.o
  printf '.section .data\n.global __ps_fd_%s_end\n__ps_fd_%s_end:\n.section .bss\n.global __ps_fb_%s_end\n__ps_fb_%s_end:\n' $n $n $n $n | powerpc-eabi-as -o $FD/m_${n}_e.o
  FRAGIN="$FRAGIN $FD/m_${n}_s.o $(ls $OUT/obj/src_fragments_${n}_*.o | tr '\n' ' ') $FD/m_${n}_e.o"
  echo "extern u8 __ps_fd_${n}_start[], __ps_fd_${n}_end[], __ps_fb_${n}_start[], __ps_fb_${n}_end[];" >> $OUT/gen/ps_frag_data.h
  FRAGN="$FRAGN $n"
done
printf '.section .data\n.global __ps_fdata_end\n__ps_fdata_end:\n' | powerpc-eabi-as -o $FD/m_all_end.o
powerpc-eabi-ld -r -o $FD/fragments.o $FRAGIN $FD/m_all_end.o
{ echo "static const struct { int dir; u8* a; u8* b; u8* za; u8* zb; } gPsFragData[] = {"
  for n in $FRAGN; do echo "    { $n, __ps_fd_${n}_start, __ps_fd_${n}_end, __ps_fb_${n}_start, __ps_fb_${n}_end },"; done
  echo "};"; } >> $OUT/gen/ps_frag_data.h
# copia de los datos iniciales (tamano: de __ps_fdata_start a __ps_fdata_end)
FDA=$(powerpc-eabi-nm $FD/fragments.o | awk '$3=="__ps_fdata_start"{print $1}')
FDB=$(powerpc-eabi-nm $FD/fragments.o | awk '$3=="__ps_fdata_end"{print $1}')
FDSIZE=$(( 0x$FDB - 0x$FDA ))
echo "unsigned char __ps_fsnap[$FDSIZE] __attribute__((aligned(8)));" > $FD/fsnap.c
$CC -O2 -c $FD/fsnap.c -o $FD/fsnap.o
GAMEOBJ="$FD/fragments.o $FD/fsnap.o $(ls $OUT/obj/*.o | grep -v '/src_fragments_')"

# 4) Capa del port (lado del juego)
for f in port/ps_assets.c port/ps_jp.c port/ps_frag.c port/ps_core.c port/ps_linkbat.c port/ps_gbtower.c port/ps_mips_stub.c port/generated/ps_asset_index.c port/generated/ps_frag_syms.c \
         port/os/os_thread.c port/os/os_events.c port/os/os_misc.c platform/wiiu/host/fiber_ppc.c platform/wiiu/host/host_glue.c; do
  $CC $GAMEFLAGS -std=gnu99 $GAMEINC -I$ROOT/port/os -I$OUT/gen -DPS_FRAG_DATA -c $ROOT/$f -o $OUT/port/$(basename $f).o
done
# Decodificador de las voces (GSM): traducido a C del ELF del decomp
PS_ELF=$DECOMP/build/pokestadium-us.elf python3 $ROOT/tools/port/m2c.py ps46680 0x80045FF0 0x80046EF0 0x80045FF0=func_80045FF0 > $OUT/gen/ps_gsm_46680.c
PS_ELF=$DECOMP/build/pokestadium-us.elf python3 $ROOT/tools/port/m2c.py ps49190 0x80048590 0x80048B90 0x80048590=func_80048590 0x80048684=func_80048684 \
  0x80048904=func_80048904 --datos=0x8004867C:0x80048684 --datos=0x80048738:0x80048740 > $OUT/gen/ps_gsm_49190.c
for f in ps_gsm_46680 ps_gsm_49190; do $CC $GAMEFLAGS -std=gnu99 -c $OUT/gen/$f.c -o $OUT/port/$f.c.o; done
# GB Tower: nucleo del emulador de Game Boy, func_8120572C y los canales de sonido del Game Boy, del ensamblador a C
N1=$DECOMP/asm/us/nonmatchings
# el nucleo y func_8120572C juntos: se saltan entre si con direcciones guardadas en tablas
python3 $ROOT/tools/port/s2c.py ps_gbcore $DECOMP/asm/us/fragments/1/fragment1_code_asm.s $N1/fragments/1/fragment1_7F9A0/func_8120572C.s > $OUT/gen/ps_gbcore.c
python3 $ROOT/tools/port/s2c.py ps_gbsnd $N1/4A3E0/func_80049DF0.s $N1/4A3E0/func_8004A474.s $N1/4A3E0/func_8004A89C.s > $OUT/gen/ps_gbsnd.c
rm -f $OUT/port/ps_gb572c.c.o
for f in ps_gbcore ps_gbsnd; do
  $CC -O2 -g -G0 -msdata=none -ffreestanding -fno-builtin -fno-strict-aliasing -fwrapv -w -c $OUT/gen/$f.c -o $OUT/port/$f.c.o
done
# HLE del RSP (audio naudio y JPEG), de mupen64plus-rsp-hle, en big-endian
HLE=$ROOT/third_party/mupen64plus-rsp-hle
for f in alist.c alist_naudio.c audio.c jpeg.c memory.c; do
  $CC -O2 -g -G0 -ffreestanding -fno-pic -DM64P_BIG_ENDIAN -DNDEBUG -DPS_WIIU -w -I$HLE -c $HLE/$f -o $OUT/port/hle_$f.o
done
$CC $GAMEFLAGS -std=gnu99 $GAMEINC -I$ROOT/port/os -I$HLE -c $ROOT/port/ps_rsp_hle.c -o $OUT/port/ps_rsp_hle.c.o
$CC -c $ROOT/platform/wiiu/host/fiber_ppc.S -o $OUT/port/fiber_ppc_asm.o

# 5) Host (lado de wut)
HOSTOBJ="$OUT/host_wiiu.o"
$CC $HOSTFLAGS -c $ROOT/platform/wiiu/host/host_wiiu.c -o $OUT/host_wiiu.o
$CC $HOSTFLAGS -c $ROOT/platform/wiiu/host/audio_wiiu.c -o $OUT/audio_wiiu.o
HOSTOBJ="$HOSTOBJ $OUT/audio_wiiu.o"
$CC -c $ROOT/platform/wiiu/host/markers_begin.S -o $OUT/markers_begin.o

# 5b) Graficos: interprete Fast3D de libultraship + backend GX2 (utsnik/libultraship wiiu-release), sin ImGui ni
# la GUI de Ship (stubs en platform/wiiu/gfx/stubs). Parches: platform/wiiu/gfx/patch_*.py
GFX=$ROOT/platform/wiiu/gfx
mkdir -p $OUT/gfx
# __builtin_trap -> abort: GCC 16 pone verificaciones de shared_ptr como "tw" condicional (trampa); en la consola no
# hacen nada, pero Cemu se detiene en ellas y no arranca. Con abort() el resultado en la consola es el mismo
CXX="powerpc-eabi-g++ $MACHDEP -D__builtin_trap()=__builtin_abort()"
GFXFLAGS="-O2 -g -std=gnu++20 -include array -w -ffunction-sections -fdata-sections -D__WIIU__ -D__WUT__ -DENABLE_GX2 -DWIIU_DIAGNOSTICS=0 -DNDEBUG \
 -DF3DEX_GBI_2 -I$ROOT/platform/3ds/host -I$GFX/stubs -I$LUS_WIIU/include -I$LUS_WIIU/include/libultraship -I$WUT/include -I$DEVKITPRO/portlibs/wiiu/include"
patched() { python3 $1 $2 $3.new && { cmp -s $3.new $3 && rm $3.new || mv $3.new $3; }; }
patched $GFX/patch_interp_wiiu.py $LUS_WIIU/src/fast/interpreter.cpp $OUT/gfx/interpreter_ps.cpp
patched $GFX/patch_gfx_wiiu.py $LUS_WIIU/src/fast/backends/gfx_wiiu.cpp $OUT/gfx/gfx_wiiu_ps.cpp
patched $GFX/patch_gx2_wiiu.py $LUS_WIIU/src/fast/backends/gfx_gx2.cpp $OUT/gfx/gfx_gx2_ps.cpp
patched $GFX/patch_gx2gen_wiiu.py $LUS_WIIU/src/fast/backends/gx2_shader_gen.cpp $OUT/gfx/gx2_shader_gen_ps.cpp
rm -f $OUT/gfx/gx2_shader_gen.o
for f in $OUT/gfx/interpreter_ps.cpp $OUT/gfx/gfx_wiiu_ps.cpp $OUT/gfx/gfx_gx2_ps.cpp \
         $OUT/gfx/gx2_shader_gen_ps.cpp $LUS_WIIU/src/fast/debug/GfxDebugger.cpp $ROOT/platform/wiiu/host/gfx_wiiu_host.cpp $GFX/stubs_wiiu.cpp \
         $ROOT/platform/wiiu/host/gfx_soft_wiiu.cpp $ROOT/platform/3ds/host/soft_rdp.cpp; do
  o=$OUT/gfx/$(basename $f .cpp).o
  if [ ! -f $o ] || [ $f -nt $o ] || [ -n "$(find $GFX/stubs -newer $o)" ]; then { $CXX $GFXFLAGS -c $f -o $o || { rm -f $o; touch $OUT/gfx/.fallo; }; } & fi
done
wait
# un error de compilacion no debe dejar enlazar el .o viejo
if [ -f $OUT/gfx/.fallo ]; then rm -f $OUT/gfx/.fallo; echo "error compilando graficos" >&2; exit 1; fi
HOSTOBJ="$HOSTOBJ $OUT/gfx/*.o"
# 5c) GamePad: la pantalla de abajo del 3DS (platform/3ds/host/gb_*.inc) con platform/wiiu/gamepad/ctru_wiiu.h
GP=$ROOT/platform/wiiu/gamepad
if [ ! -f $OUT/gb_wiiu.o ] || [ -n "$(find $GP $ROOT/platform/3ds/host -name '*.inc' -newer $OUT/gb_wiiu.o -o -name 'gb_wiiu.cpp' -newer $OUT/gb_wiiu.o -o -name '*.h' -newer $OUT/gb_wiiu.o)" ]; then
  $CXX -O2 -g -std=gnu++20 -w -ffunction-sections -fdata-sections -D__WIIU__ -D__WUT__ -I$GP -I$ROOT/platform/3ds/host -I$WUT/include \
    -c $GP/gb_wiiu.cpp -o $OUT/gb_wiiu.o || { rm -f $OUT/gb_wiiu.o; echo "error compilando el GamePad" >&2; exit 1; }
fi
HOSTOBJ="$HOSTOBJ $OUT/gb_wiiu.o"
$CXX -O2 -g -std=gnu++20 -w -D__WIIU__ -D__WUT__ -I$WUT/include -c $GP/swkbd_wiiu.cpp -o $OUT/swkbd_wiiu.o || { echo "error compilando el teclado" >&2; exit 1; }
HOSTOBJ="$HOSTOBJ $OUT/swkbd_wiiu.o"
# conexion directa con el 3DS (UDS, nn_uds.rpl)
$CXX -O2 -g -std=gnu++20 -w -D__WIIU__ -D__WUT__ -I$WUT/include -c $ROOT/platform/wiiu/host/uds_wiiu.cpp -o $OUT/uds_wiiu.o || { echo "error compilando la conexion directa" >&2; exit 1; }
HOSTOBJ="$HOSTOBJ $OUT/uds_wiiu.o"
$CC -c $ROOT/platform/wiiu/host/markers_end.S -o $OUT/markers_end.o

# 6) Enlazar. Statics: primero la tabla en ceros, luego con las direcciones del enlace (mismo tamano: nada se
# mueve); el host corrige esas direcciones si el cargador mueve el ejecutable (ps_platform_reloc)
statics() {
  python3 $ROOT/tools/port/gen_static_syms.py $1 $OUT/static/ps_static_syms.c $2 > /dev/null
  printf 'const unsigned int gPsLinkText = 0x%08Xu;\nconst unsigned int gPsLinkData = 0x%08Xu;\n' $3 $4 >> $OUT/static/ps_static_syms.c
  $CC $GAMEFLAGS -std=gnu99 -c $OUT/static/ps_static_syms.c -o $OUT/static/ps_static_syms.o
}
link() {
  $CXX -specs=$WUT/share/wut.specs -L$WUT/lib -L$DEVKITPRO/portlibs/wiiu/lib -L$DEVKITPRO/portlibs/ppc/lib \
    -Wl,-Map,$OUT/pokestadium.map -o $OUT/pokestadium.elf \
    $OUT/markers_begin.o $GAMEOBJ $OUT/data/*.o $OUT/port/*.o $OUT/static/ps_static_syms.o $HOSTOBJ \
    -Wl,--start-group -lwut -lstdc++ -lm -lc -lgcc -Wl,--end-group $OUT/markers_end.o \
    $ROOT/port/generated/syms.ld 2> $OUT/link.err || { grep -m40 "undefined\|multiple\|error" $OUT/link.err; exit 1; }
}
powerpc-eabi-nm $OUT/obj/*.o > $OUT/static/nm_obj.txt
statics $OUT/static/nm_obj.txt --placeholder 0 0
link
powerpc-eabi-nm $OUT/pokestadium.elf > $OUT/static/nm_exe.txt
addr() { awk -v s="$1" '$3==s{print "0x"$1}' $OUT/static/nm_exe.txt; }
# La tabla salida de los objetos puede traer otro numero de entradas que la del ejecutable: si cambia de
# tamano, los datos se recorren. Se vuelve a generar desde el ejecutable hasta que ya no cambie.
for pass in 1 2 3 4; do
  statics $OUT/static/nm_exe.txt "" $(addr ps_call_fragment_func) $(addr gPsStaticSyms)
  link
  powerpc-eabi-nm $OUT/pokestadium.elf > $OUT/static/nm_exe2.txt
  if cmp -s $OUT/static/nm_exe.txt $OUT/static/nm_exe2.txt; then break; fi
  mv $OUT/static/nm_exe2.txt $OUT/static/nm_exe.txt
  [ $pass = 4 ] && { echo "la tabla de statics no se estabiliza"; exit 1; }
done

# 7) .rpx y .wuhb
elf2rpl $OUT/pokestadium.elf $OUT/pokestadium.rpx
ICON=$ROOT/platform/wiiu/icon.png
WUHB_OPTS=(--name "Pokemon Stadium" --short-name "Pokemon Stadium" --author "Pokethrasher")
[ -f "$ICON" ] && WUHB_OPTS+=(--icon="$ICON")
[ -n "${PS_CONTENT:-}" ] && WUHB_OPTS+=(--content="$PS_CONTENT")
wuhbtool $OUT/pokestadium.rpx $OUT/pokestadium.wuhb "${WUHB_OPTS[@]}"
ls -la $OUT/pokestadium.wuhb
