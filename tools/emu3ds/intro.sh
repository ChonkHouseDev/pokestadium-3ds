#!/bin/bash
# intro.sh <salida> [bandera=valor ...]: deja correr el intro completo (sin tocar nada) al PCT % de reloj (33) y saca
# las lineas del intro, rafagas, acelerones y sonido. GAME=otra compilacion. Capturas cada 300 cuadros para la hoja.
o=$1; shift
D=/opt/emu/sys3ds/Azahar/sdmc/3ds/pokestadium
for kv in "$@"; do echo "${kv#*=}" > "$D/${kv%%=*}.txt"; done
E=${FIN:-5400}
cd /opt/emu && RS_OPTS="citra_cpu_clock_percentage=${PCT:-33}" GAME=${GAME:-/opt/w/out3ds_rel/pokestadium.3dsx} COLS=8 timeout 1500 ./run3ds.sh $o $(seq -s, 600 300 $((E-200))) $((E+100)) s@$E S@$E > /dev/null 2>&1
for kv in "$@"; do f="${kv%%=*}"; rm -f "${D:?}/${f:?}.txt"; done
grep -a "\[intro\]\|\[rend\] \(audio\|sincronia\|retraso\|velocidad\|rafagas\|acelerones\|FPS\)" /opt/emu/$o.sdlog | cut -c1-230
echo "rafagas: $(grep -a -c '^\[rafaga\]' /opt/emu/$o.sdlog)  acelerones: $(grep -a -c '^\[aceleron\]' /opt/emu/$o.sdlog)"
