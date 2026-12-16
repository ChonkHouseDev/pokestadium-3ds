#!/bin/bash
# ritmo.sh <salida> [bandera=valor ...]: batalla de dos turnos al 33 % de reloj con la compilacion normal; resumen de ritmo y sonido
o=$1; shift
D=/opt/emu/sys3ds/Azahar/sdmc/3ds/pokestadium
for kv in "$@"; do echo "${kv#*=}" > "$D/${kv%%=*}.txt"; done
cd /opt/emu && RS_OPTS="citra_cpu_clock_percentage=${PCT:-33}" GAME=${GAME:-/opt/w/out3ds_rel/pokestadium.3dsx} COLS=8 timeout 1700 ./run3ds.sh $o 7300,9600,11000,13100 13300 S@1560 A@1850 l@2200 A@2240 A@2650 B@3500 A@3600 7@3700 A@3850 A@7500 X@7800 A@9700 X@10000 s@13200 S@13200 > /dev/null 2>&1
for kv in "$@"; do f="${kv%%=*}"; rm -f "${D:?}/${f:?}.txt"; done
grep -a "\[rend\] \(audio\|sincronia\|retraso\|velocidad\|rafagas\|acelerones\|FPS\)" /opt/emu/$o.sdlog | cut -c1-210
