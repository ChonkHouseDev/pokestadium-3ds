#!/bin/bash
# barrido.sh <salida> <primer movimiento> [cuadros de pelea]: pelea de copa con ataques.txt; A y C arriba cada 300 cuadros
o=$1; n=$2; len=${3:-60000}
D=/opt/emu/sys3ds/Azahar/sdmc/3ds/pokestadium
echo $n > $D/ataques.txt
AZ=$(python3 -c "print(' '.join('A@%d 6@%d'%(t,t+140) for t in range(14800,14800+$len,300)))")
SH=$(python3 -c "print(','.join(str(x) for x in range(14700,14800+$len,50)))")
cd /home/claude/f2
RTMO=${RTMO:-6900} TMO=7000 EXTRA="A@2500 A@3000 A@3500 A@3900 7@4300 A@4500 A@5200 A@5700 7@6100 A@6300 A@6800 7@7200 A@7400 A@7900 7@8300 A@8500 A@9000 7@9400 A@9600 A@10100 7@10500 A@10700 A@11200 A@11800 A@12300 Y@12900 B@13100 A@13300 A@13700 $AZ" SHOTS=$SH MAXF=$((14800+len)) ./hub.sh $o
rm -f /opt/emu/sys3ds/Azahar/sdmc/3ds/pokestadium/ataques.txt
grep -a "\[ataque\]" /opt/emu/$o.sdlog | tr '\n' ' '
