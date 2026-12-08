#!/usr/bin/env python3
"""hookgen.py  --  C hooks from the ROM's instruction stream.

Usage (the ROM is found as $SBM2_ROM or baserom.sfc in the repo root or any parent):

    python3 tools/sbm2/hookgen.py --c0a          write port/game_c0a_gen.inc (untracked; the
                                                 Makefile runs this) from the entry list
                                                 tools/sbm2/hookgen_c0a_entries.txt
    python3 tools/sbm2/hookgen.py --c0a --check  only report if that file would change
    python3 tools/sbm2/hookgen.py ENTRYLIST OUTC OUTTBL [OUTNAMES]
                                                 raw mode: functions to OUTC, table rows to OUTTBL

(The gx_* helpers the output calls are in port/game_c0a.inc, which includes
game_c0a_gen.inc and puts HOOKS_C0A_GEN in HOOKS_C0A.)

Reads instructions through the static opcode table (tools/sbm2/opcodes.py), follows
the control flow from each entry, tracks the M/X widths, and emits one C function
per entry that performs exactly the same register/flag/memory effects through the
gx_* helpers.  Cross-entry flow and flow into already-hooked addresses is a
JumpLong; jsl is CallLong.  The hooked addresses are read from the hook tables in
port/game*.[ci]* (generated *_gen.inc files are skipped, so the output depends on
neither itself nor gen_c1a.py's output).  Entry list lines: "ADDR [name]" (hex, 24-bit).
The output is a mechanical translation of ROM code: it is never committed."""
import re, sys, glob, os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT + '/tools/sbm2')
from opcodes import OPS, operand_size, BRANCHES
import opcodes as O
from trace import Rom


def find_rom():
    p = os.environ.get('SBM2_ROM')
    if p: return p
    d = ROOT
    while True:
        if os.path.exists(os.path.join(d, 'baserom.sfc')): return os.path.join(d, 'baserom.sfc')
        n = os.path.dirname(d)
        if n == d: raise SystemExit('baserom.sfc not found (set SBM2_ROM)')
        d = n


WT = ROOT
rom = Rom(find_rom())

C0A_MODE = len(sys.argv) > 1 and sys.argv[1] == '--c0a'
C0A_ENTRIES = ROOT + '/tools/sbm2/hookgen_c0a_entries.txt'
C0A_OUT = ROOT + '/port/game_c0a_gen.inc'

hooked = set()
for f in sorted(glob.glob(WT + '/port/game*.[ci]*')):
    if f.endswith('_gen.inc'):
        continue
    for a in re.findall(r'\{ 0x([0-9A-Fa-f]{6}),', open(f).read()):
        hooked.add(int(a, 16))

syms = {}
for line in open(ROOT + '/tools/sbm2/symbols.txt'):
    m = re.match(r'([0-9A-F]{2}):([0-9A-F]{4})\s+(\S+)', line)
    if m:
        syms[int(m[1] + m[2], 16)] = m[3]

# A `round` line in the entry list starts a new generation round: an entry's walk stops at
# the entries of its own and earlier rounds (and at hooked addresses), not at later ones.
entries, entround = [], {}
rnd = 0
for line in open(C0A_ENTRIES if C0A_MODE else sys.argv[1]):
    line = line.split('#')[0].strip()
    if line.startswith('round'):
        rnd += 1
    elif line:
        entries.append(int(line.split()[0], 16))
        entround[entries[-1]] = rnd
entset = set(entries)


class Bad(Exception):
    pass


def rdbytes(addr, n):
    off = rom.offset(addr)
    if off is None:
        raise Bad('not ROM %06X' % addr)
    return rom.data[off:off + n]


FLAGCOND = {'beq': '(c->p & FZ)', 'bne': '!(c->p & FZ)', 'bcs': '(c->p & FC)',
            'bcc': '!(c->p & FC)', 'bmi': '(c->p & FN)', 'bpl': '!(c->p & FN)',
            'bvs': '(c->p & FV)', 'bvc': '!(c->p & FV)'}


def walk(entry, m0, x0):
    """Decode every reachable instruction. Returns (insns, needs) where insns is
    {addr: (mn, mode, operand, size, m8, x8)} and needs = (needM, needX)."""
    insns = {}
    need = [False, False]
    bank = entry & 0xFF0000
    work = [(entry, m0, x0)]
    while work:
        pc, m8, x8 = work.pop()
        while True:
            if pc in insns:
                p = insns[pc]
                if (p[4], p[5]) != (m8, x8) and not (p[4] is None or m8 is None):
                    def post(mm, xx):
                        if p[0] == 'rep':
                            return (False if p[2] & 0x20 else mm, False if p[2] & 0x10 else xx)
                        if p[0] == 'sep':
                            return (True if p[2] & 0x20 else mm, True if p[2] & 0x10 else xx)
                        return (mm, xx)
                    if post(p[4], p[5]) != post(m8, x8):
                        raise Bad('width conflict at %06X' % pc)
                break
            if pc != entry and (pc in hooked or pc in entset):
                break      # flow goes on through the hook table
            op = rdbytes(pc, 1)[0]
            mn, mode = OPS[op]
            if mode == O.IMM_M:
                if m8 is None:
                    m8 = False; need[0] = True
                n = 1 if m8 else 2
            elif mode == O.IMM_X:
                if x8 is None:
                    x8 = False; need[1] = True
                n = 1 if x8 else 2
            else:
                n = O.MODE_SIZE[mode]
            raw = rdbytes(pc + 1, n) if n else b''
            opr = int.from_bytes(raw, 'little') if n else None
            # a width-dependent instruction fixes the entry width
            def need_m():
                nonlocal m8
                if m8 is None:
                    m8 = False; need[0] = True
            def need_x():
                nonlocal x8
                if x8 is None:
                    x8 = False; need[1] = True
            if mn in ('lda', 'sta', 'adc', 'sbc', 'and', 'ora', 'eor', 'cmp', 'bit', 'stz',
                      'pha', 'pla', 'tsb', 'trb', 'txa', 'tya') or \
               (mn in ('inc', 'dec', 'asl', 'lsr', 'rol', 'ror') ):
                need_m()
            if mn in ('ldx', 'ldy', 'stx', 'sty', 'cpx', 'cpy', 'inx', 'iny', 'dex', 'dey',
                      'phx', 'plx', 'phy', 'ply', 'tax', 'tay', 'txy', 'tyx', 'tsx', 'txs',
                      'txa', 'tya'):
                need_x()
            if mode in (O.ABS, O.DP) and opr == 0x36:
                raise Bad('NmiCount access (frame wait) at %06X' % pc)
            insns[pc] = (mn, mode, opr, 1 + n, m8, x8)
            nxt = bank | (pc + 1 + n) & 0xFFFF
            if mn == 'rep':
                if opr & 0x20: m8 = False
                if opr & 0x10: x8 = False
            elif mn == 'sep':
                if opr & 0x20: m8 = True
                if opr & 0x10: x8 = True
            elif mn in ('plp', 'rti', 'jsr', 'rts', 'brk', 'cop', 'wai', 'stp', 'xce', 'tcd',
                        'tdc', 'phd', 'pld', 'pea', 'pei', 'per', 'wdm', 'jmp', 'jml') and \
                    not (mn in ('jmp', 'jml') and mode in (O.ABS, O.LONG)):
                raise Bad('unsupported %s at %06X' % (mn, pc))
            if mn in ('mvn', 'mvp'):
                pass
            if mn in BRANCHES or mn in ('bra', 'brl'):
                disp = opr - (0x100 if mode == O.REL and opr >= 0x80 else 0)
                if mode == O.RELL and opr >= 0x8000:
                    disp = opr - 0x10000
                tgt = bank | (nxt + disp) & 0xFFFF
                work.append((tgt, m8, x8))
                if mn in ('bra', 'brl'):
                    break
            elif mn == 'jmp' or mn == 'jml':
                tgt = (bank | opr) if mn == 'jmp' else opr
                if tgt >> 16 == bank >> 16:
                    work.append((tgt, m8, x8))
                break
            elif mn in ('rtl', 'rts'):
                break
            pc = nxt
    return insns, need


def hx(v, n=4):
    return '0x%0*X' % (n, v)


def ea_expr(mn, mode, opr, c='c'):
    DB = '((uint32_t)c->db << 16)'
    if mode == O.DP: return 'GXDP(%s)' % hx(opr, 2)
    if mode == O.DPX: return 'GXDP(%s + c->x)' % hx(opr, 2)
    if mode == O.DPY: return 'GXDP(%s + c->y)' % hx(opr, 2)
    if mode == O.DPIND: return '(%s | gx_r16(GXDP(%s)))' % (DB, hx(opr, 2))
    if mode == O.DPINDX: return '(%s | gx_r16(GXDP(%s + c->x)))' % (DB, hx(opr, 2))
    if mode == O.DPINDY: return '((%s | gx_r16(GXDP(%s))) + c->y)' % (DB, hx(opr, 2))
    if mode == O.DPINDL: return 'gx_r24(GXDP(%s))' % hx(opr, 2)
    if mode == O.DPINDLY: return '(gx_r24(GXDP(%s)) + c->y)' % hx(opr, 2)
    if mode == O.SR: return '((uint16_t)(c->sp + %s))' % hx(opr, 2)
    if mode == O.SRINDY: return '((%s | gx_r16((uint16_t)(c->sp + %s))) + c->y)' % (DB, hx(opr, 2))
    if mode == O.ABS: return '(%s | %s)' % (DB, hx(opr))
    if mode == O.ABSX: return '((%s | %s) + c->x)' % (DB, hx(opr))
    if mode == O.ABSY: return '((%s | %s) + c->y)' % (DB, hx(opr))
    if mode == O.LONG: return hx(opr, 6)
    if mode == O.LONGX: return '(%s + c->x)' % hx(opr, 6)
    raise Bad('mode %s' % mode)


def gen_func(entry, name):
    for m0, x0 in ((None, None), (False, False)):
        try:
            insns, need = walk(entry, m0, x0)
            break
        except Bad as e:
            last = e
    else:
        raise last
    bank = entry & 0xFF0000
    targets = set()
    for pc, (mn, mode, opr, size, m8, x8) in insns.items():
        nxt = bank | (pc + size) & 0xFFFF
        if mn in BRANCHES or mn in ('bra', 'brl'):
            disp = opr - (0x100 if mode == O.REL and opr >= 0x80 else 0)
            if mode == O.RELL and opr >= 0x8000:
                disp = opr - 0x10000
            targets.add(bank | (nxt + disp) & 0xFFFF)
        elif mn in ('jmp',):
            targets.add(bank | opr)
        elif mn == 'jml':
            targets.add(opr)
    lines = []
    L = lines.append
    L('/* %06X */' % entry)
    L('static void %s(void)' % name)
    L('{')
    L('    Cpu *c = g_cpu; uint32_t e_; (void)e_;')
    usesadc = False
    order = sorted(insns, key=lambda a: a)
    pcs = order
    hascut = False

    def jump_to(tgt):
        if tgt in insns and tgt not in hooked and (tgt == entry or tgt not in entset):
            return 'goto L%06X;' % tgt
        return '{ JumpLong(%s); return; }' % hx(tgt, 6)

    def target_label_ok(tgt):
        return tgt in insns and tgt not in hooked and (tgt == entry or tgt not in entset)

    # entry must not be hooked itself; label for entry if it is a target
    if order[0] != entry:
        L('    goto L%06X;' % entry)
        targets.add(entry)
    for pc in order:
        mn, mode, opr, size, m8, x8 = insns[pc]
        if mn is None:
            continue
        if pc in targets and (pc == entry or (pc not in hooked and pc not in entset)):
            L('L%06X:' % pc)
        nxt = bank | (pc + size) & 0xFFFF
        txt = '%s %s' % (mn, ('#' + hx(opr) if mode in (O.IMM_M, O.IMM_X, O.IMM8) else
                              (hx(opr) if opr is not None else '')))
        cm = '/* %04X  %s */' % (pc & 0xFFFF, txt.strip())
        st = None
        W = 8 if m8 else 16
        XW = 8 if x8 else 16
        if mode in (O.IMM_M, O.IMM_X, O.IMM8):
            val = hx(opr, 2 if size == 2 else 4)
        if mn in ('lda', 'ora', 'and', 'eor', 'adc', 'sbc', 'cmp', 'bit'):
            if mode == O.IMM_M:
                src = val
            else:
                ea = ea_expr(mn, mode, opr)
                src = 'gx_r%d(%s)' % (W, ea)
            fn = {'lda': 'gx_lda', 'ora': 'gx_ora', 'and': 'gx_and', 'eor': 'gx_eor',
                  'adc': 'gx_adc', 'sbc': 'gx_sbc', 'cmp': 'gx_cmp', 'bit': 'gx_bit'}[mn]
            if mn == 'bit' and mode == O.IMM_M:
                fn = 'gx_bitimm'
            if mn in ('adc', 'sbc'): usesadc = True
            st = '%s%d(%s);' % (fn, W, src)
        elif mn == 'sta':
            st = 'gx_w%d(%s, c->a);' % (W, ea_expr(mn, mode, opr))
        elif mn == 'stz':
            st = 'gx_w%d(%s, 0);' % (W, ea_expr(mn, mode, opr))
        elif mn in ('ldx', 'ldy', 'cpx', 'cpy'):
            if mode == O.IMM_X:
                src = val
            else:
                src = 'gx_r%d(%s)' % (XW, ea_expr(mn, mode, opr))
            st = 'gx_%s%d(%s);' % (mn, XW, src)
        elif mn in ('stx', 'sty'):
            st = 'gx_w%d(%s, c->%s);' % (XW, ea_expr(mn, mode, opr), mn[2])
        elif mn in ('inc', 'dec', 'asl', 'lsr', 'rol', 'ror', 'tsb', 'trb'):
            if mode == O.ACC:
                st = 'gx_%sa%d();' % (mn, W)
            else:
                ea = ea_expr(mn, mode, opr)
                st = 'e_ = %s; gx_w%d(e_, gx_%s%d(gx_r%d(e_)));' % (ea, W, mn, W, W)
        elif mn in ('inx', 'iny', 'dex', 'dey'):
            r = mn[2]
            d = '+ 1' if mn[1] == 'n' else '- 1'
            st = 'c->%s = (uint16_t)(c->%s %s)%s; gx_nzx%d(c->%s);' % (
                r, r, d, ' & 0xFF' if x8 else '', XW, r)
        elif mn == 'tax': st = 'gx_tax%d();' % XW if True else ''
        elif mn == 'tay': st = 'gx_tay%d();' % XW
        elif mn == 'txa': st = 'gx_txa%d();' % W
        elif mn == 'tya': st = 'gx_tya%d();' % W
        elif mn == 'txy': st = 'c->y = c->x; gx_nzx%d(c->y);' % XW
        elif mn == 'tyx': st = 'c->x = c->y; gx_nzx%d(c->x);' % XW
        elif mn == 'tsx': st = 'c->x = c->sp%s; gx_nzx%d(c->x);' % (' & 0xFF' if x8 else '', XW)
        elif mn == 'txs': st = 'c->sp = c->x;'
        elif mn == 'tcs': st = 'c->sp = c->a;'
        elif mn == 'tsc': st = 'c->a = c->sp; SetNZ16(c->a);'
        elif mn == 'xba': st = 'gx_xba();'
        elif mn == 'pha': st = 'gx_push%d(c->a);' % W
        elif mn == 'pla': st = 'c->a = gx_pull%d(c->a);' % W
        elif mn == 'phx': st = 'gx_push%d(c->x);' % XW
        elif mn == 'phy': st = 'gx_push%d(c->y);' % XW
        elif mn == 'plx': st = 'c->x = gx_pull%dx(); gx_nzx%d(c->x);' % (XW, XW)
        elif mn == 'ply': st = 'c->y = gx_pull%dx(); gx_nzx%d(c->y);' % (XW, XW)
        elif mn == 'phb': st = 'Push8(c->db);'
        elif mn == 'plb': st = 'c->db = Pull8(); SetNZ8(c->db);'
        elif mn == 'phk': st = 'Push8(c->pb);'
        elif mn == 'php': st = 'Push8(c->p);'
        elif mn == 'clc': st = 'SetFlag(FC, 0);'
        elif mn == 'sec': st = 'SetFlag(FC, 1);'
        elif mn == 'cli': st = 'SetFlag(FI, 0);'
        elif mn == 'sei': st = 'SetFlag(FI, 1);'
        elif mn == 'clv': st = 'SetFlag(FV, 0);'
        elif mn == 'cld': st = 'SetFlag(FD, 0);'
        elif mn == 'sed': st = 'SetFlag(FD, 1);'
        elif mn == 'nop': st = ';'
        elif mn == 'rep':
            st = 'c->p &= (uint8_t)~%s;' % hx(opr, 2)
        elif mn == 'sep':
            st = 'c->p |= %s;%s' % (hx(opr, 2), ' c->x &= 0xFF; c->y &= 0xFF;' if opr & 0x10 else '')
        elif mn in ('mvn', 'mvp'):
            dstb, srcb = opr & 0xFF, opr >> 8      # operand bytes: dest, src
            st = 'gx_%s(%s, %s);' % (mn, hx(srcb, 2), hx(dstb, 2))
        elif mn == 'jsl':
            st = 'CallLong(%s);' % hx(opr, 6)
            nm = syms.get(opr)
            if nm: cm = cm[:-3] + ' ' + nm + ' */'
        elif mn == 'rtl':
            st = 'Ret_RTL(); return;'
        elif mn in BRANCHES:
            disp = opr - (0x100 if opr >= 0x80 else 0)
            tgt = bank | (nxt + disp) & 0xFFFF
            st = 'if (%s) %s' % (FLAGCOND[mn], jump_to(tgt))
        elif mn in ('bra', 'brl'):
            disp = opr - (0x100 if mode == O.REL and opr >= 0x80 else 0)
            if mode == O.RELL and opr >= 0x8000:
                disp = opr - 0x10000
            tgt = bank | (nxt + disp) & 0xFFFF
            st = jump_to(tgt)
            if st.startswith('goto'):
                pass
            else:
                st = st.replace('; return; }', '; return; }')
        elif mn == 'jmp':
            st = jump_to(bank | opr)
        elif mn == 'jml':
            st = jump_to(opr)
        else:
            raise Bad('no emitter for %s %s at %06X' % (mn, mode, pc))
        L('    %s %s' % (st, cm))
        # next instruction: not walked (hooked / other entry) -> flow into it
        if mn not in ('rtl', 'bra', 'brl', 'jmp', 'jml'):
            if nxt not in insns:
                L('    { JumpLong(%s); return; }' % hx(nxt, 6))
    L('}')
    pclear = (0x20 if need[0] else 0) | (0x10 if need[1] else 0) | (0x08 if usesadc else 0)
    return '\n'.join(lines) + '\n', pclear


GEN_HEAD = ('/* game_c0a_gen.inc  --  GENERATED by tools/sbm2/hookgen.py --c0a from the ROM and\n'
            ' * tools/sbm2/hookgen_c0a_entries.txt.  Do not edit, do not commit (.gitignore).\n'
            ' * Included by port/game_c0a.inc; HOOKS_C0A_GEN is part of HOOKS_C0A. */\n\n')


if __name__ == '__main__':
    code, tbl, names = [], [], []
    fails = []
    for a in entries:
        name = 'G_%06X' % a
        entset = {e for e in entries if entround[e] <= entround[a]}
        try:
            c, pc = gen_func(a, name)
        except Bad as e:
            fails.append((a, str(e)))
            continue
        code.append(c)
        fl = ' | '.join(f for f, b in (('FM', pc & 0x20), ('FX', pc & 0x10), ('FD', pc & 0x08)) if b) or '0'
        tbl.append('    { 0x%06X, "%s", %s, %s, 0, 0 }, \\' % (a, name, name, fl))
    for a, e in fails:
        print('FAIL %06X %s' % (a, e), file=sys.stderr)
    if C0A_MODE:
        if fails:
            sys.exit('hookgen: %d entries failed' % len(fails))
        tbl[-1] = tbl[-1][:-2]
        out = GEN_HEAD + '\n'.join(code) + '\n#define HOOKS_C0A_GEN \\\n' + '\n'.join(tbl) + '\n'
        old = open(C0A_OUT).read() if os.path.exists(C0A_OUT) else None
        if sys.argv[2:3] == ['--check']:
            print('up to date' if out == old else 'would change')
            sys.exit(0 if out == old else 1)
        if out != old:
            open(C0A_OUT, 'w').write(out)
        print('generated', len(code), file=sys.stderr)
    else:
        open(sys.argv[2], 'w').write('\n'.join(code))
        open(sys.argv[3], 'w').write('\n'.join(tbl) + '\n')
        print('generated', len(code), 'failed', len(fails))
