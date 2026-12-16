# Lee lo que la captura version 2 trae despues de los dibujos: eventos del GPU, la cola de citro3d y la lista anterior
import struct,sys
sys.path.insert(0,'/home/claude/f2/tools')
from cap_parse import load
d=open(sys.argv[1],'rb').read()
print('version',struct.unpack_from('<I',d,4)[0])
lst,shadow,draws,o,n=load(sys.argv[1])
u=lambda k: struct.unpack_from('<I',d,k)[0]
if u(o)!=0x53545645: print('sin EVTS en',o); sys.exit()
cnt,sz=u(o+4),u(o+8); o+=12
kinds={1:'lista',2:'transf',3:'copia',4:'relleno'}
for k in range(cnt):
    seq,frame,tick=struct.unpack_from('<3I',d,o); kind,bad=d[o+12],d[o+13]; a,b,c,dd,br,bv=struct.unpack_from('<6I',d,o+16)
    print(' ev %6d cuadro %6d t %8d %-7s a %08x b %08x c %08x d %08x malo %d reg %x val %08x'%(seq,frame,tick,kinds.get(kind,kind),a,b,c,dd,bad,br,bv))
    o+=sz
assert u(o)==0x55455551; o+=4
mx,num,cur,last,ne=struct.unpack_from('<5I',d,o); o+=20
print('cola: capacidad %d en cola %d primero sin mandar %d terminados por el GPU %d'%(mx,num,cur,last))
for k in range(ne):
    e=struct.unpack_from('<8I',d,o); o+=32
    print('  entrada %d: tipo %02x %s'%(k,e[0]&0xFF,' '.join('%08x'%x for x in e[1:])))
assert u(o)==0x56455250; pw=u(o+4)
print('lista anterior: %d palabras'%pw)
