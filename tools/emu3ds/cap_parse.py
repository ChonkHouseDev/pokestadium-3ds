import struct,sys
def load(path):
    d=open(path,'rb').read()
    magic,ver,words=struct.unpack_from('<4sII',d,0); assert magic==b'PSGH'
    lst=struct.unpack_from('<%dI'%words,d,12)
    o=12+words*4; shadow=list(struct.unpack_from('<768I',d,o)); o+=768*4
    nd,=struct.unpack_from('<I',d,o); o+=4
    draws=[]
    for i in range(nd):
        f=struct.unpack_from('<14I',d,o); o+=56
        st=[]
        for s in range(3):
            pa,lo,nb=struct.unpack_from('<III',d,o); o+=12; st.append((pa,lo,d[o:o+nb])); o+=(nb+3)&~3
        draws.append(dict(id=f[0],base=f[1],fmtLo=f[2],fmtHi=f[3],off=f[4:6],cfg1=f[6:8],cfg2=f[8:10],idxCfg=f[10],num=f[11],first=f[12],boolU=f[13],idx=st[0],buf=st[1:]))
    return lst,shadow,draws,o,len(d)
if __name__=='__main__':
    lst,shadow,draws,o,n=load(sys.argv[1])
    print('lista',len(lst),'palabras; dibujos',len(draws),'; leido',o,'de',n)
    for i,dr in enumerate(draws):
        print(i,hex(dr['id']),'num',dr['num'],'first',dr['first'],'bool %04x'%dr['boolU'],'fmt %08x %08x'%(dr['fmtLo'],dr['fmtHi']),
              'b0 cfg %08x %08x bytes %d'%(dr['cfg1'][0],dr['cfg2'][0],len(dr['buf'][0][2])),'b1 cfg2 %08x bytes %d'%(dr['cfg2'][1],len(dr['buf'][1][2])),'idx',len(dr['idx'][2]))
