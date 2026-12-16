#!/usr/bin/env python3
"""s2c.py: traduce a C, instruccion por instruccion, codigo MIPS del juego que el decomp dejo en ensamblador (.s de
spimdisasm, con sus simbolos). Para el GB Tower en la Wii U: el nucleo del emulador de Game Boy esta escrito a mano en
ensamblador (fragment1_code_asm.s), una funcion grande no se ha pasado a C (func_8120572C) y los canales de sonido del
Game Boy (4A3E0) tambien siguen en ensamblador.

Como m2c.py, los registros van en variables y la memoria se lee y escribe igual que en el N64 (la Wii U es big-endian y
de 32 bits). Diferencias:
  - Las direcciones de los datos salen de sus simbolos (%hi/%lo): en el port son las nativas.
  - Las direcciones del codigo traducido se quedan como las del N64 (se guardan en memoria y en tablas de saltos);
    un switch las convierte en etiquetas (toda instruccion puede ser destino: el emulador salta a direcciones
    calculadas). Saltar a una direccion que no es de este codigo llama a la funcion nativa.
  - Los registros del RCP (SP_STATUS_REG) se leen y escriben con funciones del port.
Uso: s2c.py <nombre> <archivo.s>... > salida.c
"""
import sys, re

name = sys.argv[1]
files = sys.argv[2:]

ins = []          # (dir, mnemonico, [operandos])
codelab = {}      # etiqueta de codigo -> dir
entries = []      # funciones (glabel) -> dir
data = []         # (etiqueta, [palabras]) de .late_rodata/.rodata dentro de los .s
pending = []

for fn in files:
    sec = '.text'
    cur = None
    for raw in open(fn):
        s = raw.strip()
        if not s or s.startswith('.include') or s.startswith('.set') or s.startswith('/* Generated'):
            continue
        if s.startswith('/*') and s.endswith('*/') and not re.match(r'/\* [0-9A-F]+ [0-9A-F]+ [0-9A-F]+ \*/', s):
            continue
        m = re.match(r'^\.section\s+([.\w]+)', s)
        if m:
            sec = m.group(1); continue
        m = re.match(r'^(glabel|dlabel|jlabel|alabel)\s+(\S+)', s)
        if m:
            lab = m.group(2)
            if sec == '.text':
                pending.append(lab)
                if m.group(1) == 'glabel' and not lab.startswith('.L'): pending.append('@' + lab)
            else:
                cur = [lab, []]; data.append(cur)
            continue
        m = re.match(r'^(\.L[0-9A-Fa-f]+):$', s)
        if m:
            pending.append(m.group(1)); continue
        m = re.match(r'^/\* ([0-9A-F]+) ([0-9A-F]+) ([0-9A-F]+) \*/\s+(\S+)\s*(.*)$', s)
        if not m:
            if re.match(r'^\.(size|end|align|balign)\b', s) or re.match(r'^(enddlabel|endlabel)\b', s):
                continue
            raise SystemExit('no entiendo: %s: %r' % (fn, s))
        ad = int(m.group(2), 16); word = int(m.group(3), 16); mn = m.group(4); ops = m.group(5)
        if sec != '.text':
            assert cur is not None, s
            cur[1].append(word); continue
        for p in pending:
            if p.startswith('@'): entries.append((p[1:], ad))
            else: codelab[p] = ad
        pending = []
        ops = re.sub(r'\s*#.*$', '', ops).strip()
        parts = []
        depth = 0; tok = ''
        for ch in ops:
            if ch == '(': depth += 1
            if ch == ')': depth -= 1
            if ch == ',' and depth == 0: parts.append(tok.strip()); tok = ''; continue
            tok += ch
        if tok.strip(): parts.append(tok.strip())
        ins.append((ad, mn, parts))

lo = min(a for a, _, _ in ins); hi = max(a for a, _, _ in ins) + 4
A = {a: i for i, (a, _, _) in enumerate(ins)}

GPR = 'zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp s8 ra'.split()
FPRN = {'fv0': 0, 'fv0f': 1, 'fv1': 2, 'fv1f': 3, 'ft0': 4, 'ft0f': 5, 'ft1': 6, 'ft1f': 7, 'ft2': 8, 'ft2f': 9,
        'ft3': 10, 'ft3f': 11, 'fa0': 12, 'fa0f': 13, 'fa1': 14, 'fa1f': 15, 'ft4': 16, 'ft4f': 17, 'ft5': 18,
        'ft5f': 19, 'fs0': 20, 'fs0f': 21, 'fs1': 22, 'fs1f': 23, 'fs2': 24, 'fs2f': 25, 'fs3': 26, 'fs3f': 27,
        'fs4': 28, 'fs4f': 29, 'fs5': 30, 'fs5f': 31}
HW = {'SP_STATUS_REG': 0xA4040010}
externs = set()
dataSyms = set(d[0] for d in data)


def reg(r):
    r = r.lstrip('$')
    if r == 'fp': r = 's8'
    assert r in GPR, r
    return r


def R(r): return 'r_' + reg(r)


def F(r):
    r = r.lstrip('$')
    if r in FPRN: return 'f_%d' % FPRN[r]
    m = re.match(r'f(\d+)$', r)
    assert m, r
    return 'f_' + m.group(1)


def symaddr(sym, add=0):
    if sym in codelab: return '%#xu' % (codelab[sym] + add)
    if sym in HW: return '%#xu' % (HW[sym] + add)   # la direccion del N64: PS_LW/PS_SW la atrapan
    externs.add(sym)
    return '((u32)%s + %d)' % (sym, add)


def val(e):
    e = e.strip()
    m = re.match(r'^%(hi|lo)\(([\w.]+)\s*(?:\+\s*(0x[0-9A-Fa-f]+|\d+))?\)$', e)
    if m:
        a = symaddr(m.group(2), int(m.group(3), 0) if m.group(3) else 0)
        if m.group(1) == 'hi': return '((%s + 0x8000u) >> 16)' % a
        return '((u32)(s32)(s16)(%s & 0xFFFFu))' % a
    m = re.match(r'^%gp_rel\((?:D|jtbl)_([0-9A-Fa-f]+)\w*\s*(?:\+\s*(0x[0-9A-Fa-f]+|\d+))?\)$', e)   # desplazamiento dentro del estado (gp)
    if m: return '%#x' % (int(m.group(1), 16) + (int(m.group(2), 0) if m.group(2) else 0))
    if re.match(r'^[-+()0-9A-Fa-fx\s<>&|]+$', e):
        return '%d' % eval(e)
    raise SystemExit('inmediato raro: %r' % e)


def mem(op):
    m = re.match(r'^(.*)\((\$\w+)\)$', op)
    assert m, op
    off = m.group(1).strip() or '0'
    return val(off), m.group(2)


SDREGS = set()  # registros que se guardan con sd: llevan su mitad alta (h_) para que ld/sd copien los 64 bits


def W(r, expr):
    r = reg(r)
    if r == 'zero': return '(void)(%s);' % expr
    if r in SDREGS: return 'r_%s = %s; h_%s = (u32)((s32)r_%s >> 31);' % (r, expr, r, r)
    return 'r_%s = %s;' % (r, expr)


def target(t):
    t = t.strip()
    if t in codelab: return codelab[t]
    if re.match(r'^0x[0-9A-Fa-f]+$', t): return int(t, 16)
    raise SystemExit('salto a %r' % t)


usesHw = any(h in ' '.join(o) for _, _, o in ins for h in HW)
labels = set(a for a, _, _ in ins) | set(codelab.values()) | set(a for _, a in entries)
BR = {'beq': '%s == %s', 'bne': '%s != %s', 'beql': '%s == %s', 'bnel': '%s != %s'}
BZ = {'blez': '(s32)%s <= 0', 'bgtz': '(s32)%s > 0', 'bltz': '(s32)%s < 0', 'bgez': '(s32)%s >= 0',
      'blezl': '(s32)%s <= 0', 'bgtzl': '(s32)%s > 0', 'bltzl': '(s32)%s < 0', 'bgezl': '(s32)%s >= 0',
      'beqz': '%s == 0', 'bnez': '%s != 0', 'beqzl': '%s == 0', 'bnezl': '%s != 0'}
LIKELY = ('bnel', 'beql', 'beqzl', 'bnezl', 'blezl', 'bgtzl', 'bltzl', 'bgezl')


def stmt(a, m, o):
    if m == 'nop': return ';'
    if m == 'break': return ';'  # trampa del N64 (division entre cero)
    if m in ('addiu', 'addi'): return W(o[0], '%s + %s' % (R(o[1]), val(o[2])))
    if m in ('addu', 'add'): return W(o[0], '%s + %s' % (R(o[1]), R(o[2])))
    if m in ('subu', 'sub'): return W(o[0], '%s - %s' % (R(o[1]), R(o[2])))
    if m == 'and': return W(o[0], '%s & %s' % (R(o[1]), R(o[2])))
    if m == 'or': return W(o[0], '%s | %s' % (R(o[1]), R(o[2])))
    if m == 'xor': return W(o[0], '%s ^ %s' % (R(o[1]), R(o[2])))
    if m == 'nor': return W(o[0], '~(%s | %s)' % (R(o[1]), R(o[2])))
    if m == 'andi': return W(o[0], '%s & (u32)(%s & 0xFFFF)' % (R(o[1]), val(o[2])))
    if m == 'ori': return W(o[0], '%s | (u32)(%s & 0xFFFF)' % (R(o[1]), val(o[2])))
    if m == 'xori': return W(o[0], '%s ^ (u32)(%s & 0xFFFF)' % (R(o[1]), val(o[2])))
    if m in ('negu', 'neg'): return W(o[0], '0u - %s' % R(o[1]))
    if m == 'move': return W(o[0], R(o[1]))
    if m == 'li': return W(o[0], '(u32)(%s)' % val(o[1]))
    if m == 'lui': return W(o[0], '(u32)(%s) << 16' % val(o[1]))
    if m == 'slt': return W(o[0], '((s32)%s < (s32)%s)' % (R(o[1]), R(o[2])))
    if m == 'sltu': return W(o[0], '(%s < %s)' % (R(o[1]), R(o[2])))
    if m == 'slti': return W(o[0], '((s32)%s < (s32)(%s))' % (R(o[1]), val(o[2])))
    if m == 'sltiu': return W(o[0], '(%s < (u32)(s32)(%s))' % (R(o[1]), val(o[2])))
    if m == 'sll': return W(o[0], '%s << %s' % (R(o[1]), val(o[2])))
    if m == 'srl': return W(o[0], '%s >> %s' % (R(o[1]), val(o[2])))
    if m == 'sra': return W(o[0], '(u32)((s32)%s >> %s)' % (R(o[1]), val(o[2])))
    if m == 'sllv': return W(o[0], '%s << (%s & 31)' % (R(o[1]), R(o[2])))
    if m == 'srlv': return W(o[0], '%s >> (%s & 31)' % (R(o[1]), R(o[2])))
    if m == 'srav': return W(o[0], '(u32)((s32)%s >> (%s & 31))' % (R(o[1]), R(o[2])))
    if m == 'mult': return 'PS_MULT(%s, %s);' % (R(o[0]), R(o[1]))
    if m == 'multu': return 'PS_MULTU(%s, %s);' % (R(o[0]), R(o[1]))
    if m in ('div', 'divu'):
        if len(o) == 3: o = o[1:]
        if m == 'div': return 'if (%s) { r_lo = (u32)((s32)%s / (s32)%s); r_hi = (u32)((s32)%s %% (s32)%s); }' % (R(o[1]), R(o[0]), R(o[1]), R(o[0]), R(o[1]))
        return 'if (%s) { r_lo = %s / %s; r_hi = %s %% %s; }' % (R(o[1]), R(o[0]), R(o[1]), R(o[0]), R(o[1]))
    if m == 'mfhi': return W(o[0], 'r_hi')
    if m == 'mflo': return W(o[0], 'r_lo')
    if m == 'mthi': return 'r_hi = %s;' % R(o[0])
    if m == 'mtlo': return 'r_lo = %s;' % R(o[0])
    if m == 'lw' and usesHw:
        off, b = mem(o[1]); return W(o[0], 'PS_LW(%s + %s, %#x)' % (R(b), off, a))
    if m == 'sw' and usesHw:
        off, b = mem(o[1]); return 'PS_SW(%s + %s, %s, %#x);' % (R(b), off, R(o[0]), a)
    if m in ('lw', 'lh', 'lhu', 'lb', 'lbu'):
        off, b = mem(o[1]); t = {'lw': 's32', 'lh': 's16', 'lhu': 'u16', 'lb': 's8', 'lbu': 'u8'}[m]
        return W(o[0], '(u32)(s32)*(volatile %s*)PS_AD(%s + %s, %#x)' % (t, R(b), off, a))
    if m in ('sw', 'sh', 'sb'):
        off, b = mem(o[1]); t = {'sw': 'u32', 'sh': 'u16', 'sb': 'u8'}[m]
        return '*(volatile %s*)PS_AD(%s + %s, %#x) = (%s)%s;' % (t, R(b), off, a, t, R(o[0]))
    if m == 'sd':
        off, b = mem(o[1])
        hi = ('h_' + reg(o[0])) if reg(o[0]) in SDREGS else '(u32)((s32)%s >> 31)' % R(o[0])
        return '*(u32*)(%s + %s) = %s; *(u32*)(%s + %s + 4) = %s;' % (R(b), off, hi, R(b), off, R(o[0]))
    if m == 'ld':
        off, b = mem(o[1])
        if reg(o[0]) in SDREGS:  # los 64 bits (el nucleo copia memoria de 8 en 8 bytes: OAM, paletas, tiles)
            return '{ const u32 a_ = %s + %s; h_%s = *(u32*)a_; %s = *(u32*)(a_ + 4); }' % (R(b), off, reg(o[0]), R(o[0]))
        return W(o[0], '*(u32*)(%s + %s + 4)' % (R(b), off))
    if m == 'lwc1': off, b = mem(o[1]); return '%s.u = *(u32*)(%s + %s);' % (F(o[0]), R(b), off)
    if m == 'swc1': off, b = mem(o[1]); return '*(u32*)(%s + %s) = %s.u;' % (R(b), off, F(o[0]))
    if m == 'mtc1': return '%s.u = %s;' % (F(o[1]), R(o[0]))
    if m == 'mfc1': return W(o[0], '%s.u' % F(o[1]))
    if m in ('add.s', 'sub.s', 'mul.s', 'div.s'):
        return '%s.f = %s.f %s %s.f;' % (F(o[0]), F(o[1]), {'add.s': '+', 'sub.s': '-', 'mul.s': '*', 'div.s': '/'}[m], F(o[2]))
    if m == 'cvt.s.w': return '%s.f = (f32)(s32)%s.u;' % (F(o[0]), F(o[1]))
    if m == 'trunc.w.s': return '%s.u = (u32)(s32)%s.f;' % (F(o[0]), F(o[1]))
    if m == 'mov.s': return '%s.u = %s.u;' % (F(o[0]), F(o[1]))
    if m == 'neg.s': return '%s.f = -%s.f;' % (F(o[0]), F(o[1]))
    if m in ('c.lt.s', 'c.le.s', 'c.eq.s'):
        return 'fcc = (%s.f %s %s.f);' % (F(o[0]), {'c.lt.s': '<', 'c.le.s': '<=', 'c.eq.s': '=='}[m], F(o[1]))
    if m in ('sdc1', 'ldc1'):
        off, b = mem(o[1]); k = int(F(o[0])[2:])
        if m == 'sdc1': return '*(u32*)(%s + %s) = f_%d.u; *(u32*)(%s + %s + 4) = f_%d.u;' % (R(b), off, k + 1, R(b), off, k)
        return 'f_%d.u = *(u32*)(%s + %s); f_%d.u = *(u32*)(%s + %s + 4);' % (k + 1, R(b), off, k, R(b), off)
    raise SystemExit('sin traducir: %x %s %s' % (a, m, o))


FLOATARG = {'osViSetXScale', 'osViSetYScale'}
out = []


def L(a): return 'L_%08X' % a


CUR = [0]  # direccion de la instruccion que se traduce (para saber si un salto va hacia atras)


def jump(t):
    if lo <= t < hi and t in A:
        if t <= CUR[0]:  # ciclo: revisar eventos de vez en cuando (en el N64 las interrupciones cortan cualquier ciclo)
            return 'PS_POLL(%#xu); goto %s;' % (t, L(t))
        return 'goto %s;' % L(t)
    return 'pc = %#xu; nret_ = r_ra; goto despacho;' % t


def call_ext(fn):
    if fn in FLOATARG:
        return 'r_v0 = 0; %s(%s.f);' % (fn, F('fa0'))
    externs.add('@' + fn)
    return ('' +
            '{ u64 rr_ = ((u64 (*)(u32, u32, u32, u32, u32, u32, u32, u32))%s)(r_a0, r_a1, r_a2, r_a3, *(u32*)(r_sp + 16), '
            '*(u32*)(r_sp + 20), *(u32*)(r_sp + 24), *(u32*)(r_sp + 28)); r_v0 = (u32)(rr_ >> 32); r_v1 = (u32)rr_; }' % fn + ''.join(' h_%s = (u32)((s32)r_%s >> 31);' % (r, r) for r in ('v0', 'v1') if r in SDREGS))


SDREGS.update(reg(o[0]) for (a_, m_, o) in ins if m_ == 'sd')
i = 0
while i < len(ins):
    a, m, o = ins[i]
    CUR[0] = a
    out.append(('LAB', a))
    isbr = m in BR or m in BZ or m in ('b', 'j', 'jr', 'jal', 'jalr', 'bgezal', 'bltzal', 'bc1f', 'bc1t', 'bc1fl', 'bc1tl')
    if not isbr:
        out.append('    ' + stmt(a, m, o) + '  /* %x %s %s */' % (a, m, ','.join(o))); i += 1; continue
    da, dm, do = ins[i + 1]
    d = stmt(da, dm, do)
    cm = '  /* %x %s %s ; %s %s */' % (a, m, ','.join(o), dm, ','.join(do))
    if m in BR or m in BZ:
        cond = (BR[m] % (R(o[0]), R(o[1]))) if m in BR else (BZ[m] % R(o[0]))
        t = target(o[-1])
        if m in LIKELY: out.append('    if (%s) { %s %s }%s' % (cond, d, jump(t), cm))
        else: out.append('    br = (%s); %s if (br) { %s }%s' % (cond, d, jump(t), cm))
    elif m in ('bc1f', 'bc1t', 'bc1fl', 'bc1tl'):
        cond = 'fcc' if m in ('bc1t', 'bc1tl') else '!fcc'
        t = target(o[-1])
        if m.endswith('l'): out.append('    if (%s) { %s %s }%s' % (cond, d, jump(t), cm))
        else: out.append('    br = (%s); %s if (br) { %s }%s' % (cond, d, jump(t), cm))
    elif m in ('b', 'j'):
        out.append('    %s %s%s' % (d, jump(target(o[0])), cm))
    elif m == 'jr':
        out.append('    pc = %s; nret_ = r_ra; %s goto despacho;%s' % (R(o[0]), d, cm))
    elif m == 'jal':
        fn = o[0]
        if fn in codelab:
            out.append('    r_ra = %#xu; %s %s%s' % (a + 8, d, jump(codelab[fn]), cm))
        else:
            out.append('    %s %s%s' % (d, call_ext(fn), cm))
            out.append('    ' + jump(a + 8))
    elif m == 'jalr':
        rd, rs = (o[0], o[1]) if len(o) == 2 else ('$ra', o[0])
        out.append('    pc = %s; nret_ = %#xu; %s %s goto despacho;%s' % (R(rs), a + 8, d, W(rd, '%#xu' % (a + 8)), cm))
    elif m in ('bgezal', 'bltzal'):
        cond = ('(s32)%s >= 0' if m == 'bgezal' else '(s32)%s < 0') % R(o[0])
        t = target(o[-1])
        out.append('    br = (%s); r_ra = %#xu; %s if (br) { %s }%s' % (cond, a + 8, d, jump(t), cm))
    else:
        raise SystemExit('salto sin traducir %s' % m)
    # alguien puede saltar al hueco de retardo: ahi se hace esa instruccion y se sigue
    out.append('    ' + jump(a + 8))
    out.append(('LAB', a + 4)); out.append('    ' + d); out.append('    ' + jump(a + 8))
    i += 2

import os
codeLabs = set(codelab.values())
body = []
for x in out:
    if isinstance(x, tuple):
        if x[1] in labels and x[1] in A:
            body.append('%s:' % L(x[1]))
    else:
        body.append(x)

P = print
P('/* Generado por tools/port/s2c.py a partir del ensamblador del juego (%#x-%#x). No editar a mano. */' % (lo, hi))
P('typedef unsigned int u32; typedef int s32; typedef unsigned short u16; typedef short s16; typedef unsigned char u8; typedef signed char s8; typedef float f32; typedef unsigned long long u64;')
P('typedef union { f32 f; u32 u; } PsF;')
P('extern void osViSetXScale(f32); extern void osViSetYScale(f32);')
P('extern void ps_s2c_fallo(const char* donde, u32 pc);')
P('extern u32 ps_s2c_hw_read(u32 a); extern void ps_s2c_hw_write(u32 a, u32 v);')
P('extern void ps_s2c_poll(u32 pc, u32 s6); static u32 ps_s2c_n_;')
P('/* En el port los hilos no se interrumpen: el codigo traducido revisa los eventos (VI, controles, mensajes) cada tanto */')
P('#define PS_POLL(pc) do { if (++ps_s2c_n_ >= 2048) { ps_s2c_n_ = 0; ps_s2c_poll(pc, r_s6); } } while (0)')
P('/* Direcciones validas en la Wii U: 0x01000000-0x7FFFFFFF. Otra (una del N64, un puntero nulo) se anota con la instruccion')
P('   del N64 que la uso y se cambia por un area de descarte, para que no truene ni pise memoria */')
P('extern u32 ps_s2c_bad(u32 a, u32 pc);')
P('#define PS_AD(a, pc) ((u32)(a) - 0x01000000u < 0x7F000000u ? (u32)(a) : ps_s2c_bad((u32)(a), (pc)))')
P('#define PS_LW(a, pc) (((u32)(a) >> 24) == 0xA4u ? ps_s2c_hw_read((u32)(a)) : *(volatile u32*)PS_AD(a, pc))')
P('#define PS_SW(a, v, pc) do { if (((u32)(a) >> 24) == 0xA4u) ps_s2c_hw_write((u32)(a), (v)); else *(volatile u32*)PS_AD(a, pc) = (v); } while (0)')
for e in sorted(externs):
    if e.startswith('@'): P('extern char %s[];' % e[1:])
    elif e not in dataSyms: P('extern u8 %s[];' % e)
for lab, words in data:
    P('u32 %s[%d] = { %s };' % (lab, len(words), ', '.join('%#xu' % w for w in words)))
P('''#define PS_MULTU(a, b) do { u64 m_ = (u64)(u32)(a) * (u64)(u32)(b); r_lo = (u32)m_; r_hi = (u32)(m_ >> 32); } while (0)
#define PS_MULT(a, b) do { long long m_ = (long long)(s32)(a) * (long long)(s32)(b); r_lo = (u32)m_; r_hi = (u32)((u64)m_ >> 32); } while (0)''')
P('static u32 %s_corre(u32 pc, u32 r_a0, u32 r_a1, u32 r_a2, u32 r_a3) {' % name)
P('    u32 r_at = 0, r_v0 = 0, r_v1 = 0, r_t0 = 0, r_t1 = 0, r_t2 = 0, r_t3 = 0, r_t4 = 0, r_t5 = 0, r_t6 = 0, r_t7 = 0, r_t8 = 0, r_t9 = 0;')
P('    u32 r_s0 = 0, r_s1 = 0, r_s2 = 0, r_s3 = 0, r_s4 = 0, r_s5 = 0, r_s6 = 0, r_s7 = 0, r_s8 = 0, r_k0 = 0, r_k1 = 0, r_gp = 0, r_ra = 0xDEAD0000u, r_hi = 0, r_lo = 0, r_sp, br = 0, nret_ = 0xDEAD0000u;')
P('    const u32 r_zero = 0; int fcc = 0;')
if SDREGS: P('    u32 ' + ', '.join('h_%s = (u32)((s32)r_%s >> 31)' % (r, r) for r in sorted(SDREGS)) + ';')
P('    PsF ' + ', '.join('f_%d' % k for k in range(32)) + ';')
P('    u32 pila[4096];')
P('    r_sp = (u32)&pila[4096 - 64];')
P('    ' + ' '.join('f_%d.u = 0;' % k for k in range(32)))
P('despacho:')
P('    PS_POLL(pc);')
P('    switch (pc) {')
for a in sorted(labels):
    if a in A: P('        case %#xu: goto %s;' % (a, L(a)))
P('        case 0xDEAD0000u: return r_v0;')
P('        default:')
P('            if (pc >= %#xu && pc < %#xu) { ps_s2c_fallo("%s", pc); return r_v0; }' % (lo, hi, name))
P('            if (pc - 0x01000000u >= 0x0F000000u) { ps_s2c_fallo("%s (no es codigo nativo)", pc); return r_v0; }' % name)
P('            { u64 rr_ = ((u64 (*)(u32, u32, u32, u32, u32, u32, u32, u32))pc)(r_a0, r_a1, r_a2, r_a3, *(u32*)(r_sp + 16), *(u32*)(r_sp + 20), *(u32*)(r_sp + 24), *(u32*)(r_sp + 28));')
P('              r_v0 = (u32)(rr_ >> 32); r_v1 = (u32)rr_;' + ''.join(' h_%s = (u32)((s32)r_%s >> 31);' % (r, r) for r in ('v0', 'v1') if r in SDREGS) + ' }')
P('            pc = nret_; goto despacho;')
P('    }')
for x in body: P(x)
P('    ps_s2c_fallo("%s fin", pc);' % name)
P('    return r_v0;')
P('}')
for fn, a in entries:
    P('u32 %s(u32 a0, u32 a1, u32 a2, u32 a3) { return %s_corre(%#xu, a0, a1, a2, a3); }' % (fn, name, a))
