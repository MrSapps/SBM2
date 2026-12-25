#!/usr/bin/env python3
"""gen_c1a.py  --  exact C hooks for banks C1/CC/C3, translated from the ROM.

Usage (from the repo root; the ROM is found as $SBM2_ROM or baserom.sfc in this
directory or any parent):

    python3 tools/sbm2/gen_c1a.py              write port/game_c1a_gen.inc (untracked; the
                                               Makefile runs this before game.c compiles)
    python3 tools/sbm2/gen_c1a.py --check      same, but only report if the file would change
    python3 tools/sbm2/gen_c1a.py --closure    also add every call target that
                                               tools/sbm2/unhooked_calls.py still lists
                                               to the lists file (repeat until stable)
    python3 tools/sbm2/gen_c1a.py --show ADDR [m8] [x8]   print the C body of one routine

Inputs: docs/port-round4/c1cc.txt (entry points), tools/sbm2/gen_c1a_lists.txt
(`extra ADDR [m8] [x8]` more entries, with the M/X state the entry is reached
in; `nsd ADDR` NO_SHADOW; `bl ADDR` leave interpreted, `native ADDR [LAST]` owned by a port/game module) and the ROM, which is read
at run time: no ROM bytes are kept in the repo.  Every hook of the hand-written port
files is skipped (their addresses are read from port/*.c, port/*.inc; the generated
game_c1a_gen.inc and game_c0a_gen.inc are not read).

What it emits (the whole of port/game_c1a_gen.inc, which port/game_c1a.inc includes; it is
a mechanical translation of ROM code and is never committed): one C function
per entry, instruction by instruction with exact 65816 semantics (A, X, Y, P and
memory), code duplicated per M/X state so there are no state conflicts; every
`jsl` is a continuation call (CO_CALL), every wait loop on a variable (NMI wait)
is left to the interpreter and its exit address becomes a continuation entry;
polls of the APU ports ($2140-$2143) are native loops (with a spin guard);
anything unsupported (php/plp/jmp (abs)/..) hands the machine back to the
interpreter at that instruction with JumpLong.  Routines that contain a wait are
NO_SHADOW (the shadow check cannot cover a frame).  The table rows are the macro
HOOKS_C1A_GEN, which HOOKS_C1A in port/game_c1a.inc expands."""
import sys, re, glob, os, collections

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT + '/tools/sbm2')
from opcodes import OPS, operand_size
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


rom = Rom(find_rom())
W = ROOT + '/'

LIMIT = 1400
M_OPS = {'adc', 'sbc', 'cmp', 'and', 'ora', 'eor', 'lda', 'sta', 'bit', 'stz', 'inc', 'dec',
         'asl', 'lsr', 'rol', 'ror', 'pha', 'pla'}
X_OPS = {'ldx', 'ldy', 'stx', 'sty', 'cpx', 'cpy', 'inx', 'iny', 'dex', 'dey', 'phx', 'phy',
         'plx', 'ply', 'txy', 'tyx'}
BRC = {'bpl', 'bmi', 'bvc', 'bvs', 'bcc', 'bcs', 'bne', 'beq', 'bra'}
BAIL = {'jmp', 'jsr', 'php', 'plp', 'xce', 'mvn', 'mvp', 'tcs', 'txs', 'tsx', 'tcd', 'tdc',
        'tsc', 'phd', 'pld', 'phk', 'pei', 'pea', 'per', 'rti', 'tsb', 'trb',
        'sed', 'cld', 'wdm'}


def ea(mode, v):
    if mode == 'dp': return '0x%02X' % v
    if mode == 'dpx': return '(uint16_t)(0x%02X + c->x)' % v
    if mode == 'dpy': return '(uint16_t)(0x%02X + c->y)' % v
    if mode == 'abs': return '((uint32_t)c->db << 16 | 0x%04X)' % v
    if mode == 'absx': return '(((uint32_t)c->db << 16) + 0x%04X + c->x)' % v
    if mode == 'absy': return '(((uint32_t)c->db << 16) + 0x%04X + c->y)' % v
    if mode == 'long': return '0x%06X' % v
    if mode == 'longx': return '(0x%06X + c->x)' % v
    if mode == 'dpindl': return 'gptr3(0x%02X)' % v
    if mode == 'dpindly': return '(gptr3(0x%02X) + c->y)' % v
    if mode == 'dpind': return '((uint32_t)c->db << 16 | gptr2(0x%02X))' % v
    if mode == 'dpindy': return '(((uint32_t)c->db << 16 | gptr2(0x%02X)) + c->y)' % v
    if mode == 'dpindx': return '((uint32_t)c->db << 16 | gptr2((uint16_t)(0x%02X + c->x)))' % v
    return None


class Fail(Exception):
    pass


def K(a, m8, x8):
    return a | (int(m8) << 24) | (int(x8) << 25)


def LB(a, m8, x8):
    return 'L%06X_%d%d' % (a, int(m8), int(x8))


def trace(entry, em8=False, ex8=False, follow_hooked=False):
    need = {'m': False, 'x': False}
    seen = {}
    targets = set()
    work = [(entry, em8, ex8, True, True)]   # addr, m8, x8, m is entry's, x is entry's
    while work:
        a, m8, x8, mE, xE = work.pop()
        while True:
            if K(a, m8, x8) in seen:
                break
            if len(seen) > LIMIT:
                raise Fail('too long')
            off = rom.offset(a)
            if off is None:
                raise Fail('not rom')
            op = rom.data[off]
            mn, mode = OPS[op]
            n = operand_size(op, m8, x8)
            raw = rom.data[off + 1:off + 1 + n]
            v = int.from_bytes(raw, 'little') if n else None
            seen[K(a, m8, x8)] = (m8, x8, mn, mode, v, n)
            nxt = a + 1 + n
            if mode == 'imm_m' or mn in M_OPS or mn in ('tax', 'tay', 'txa', 'tya', 'xba'):
                if mE: need['m'] = True
            if mode == 'imm_x' or mn in X_OPS or mn in ('tax', 'tay', 'txa', 'tya'):
                if xE: need['x'] = True
            bank = a & 0xFF0000
            if mn == 'rep':
                if v & 0x20: m8 = False; mE = False
                if v & 0x10: x8 = False; xE = False
                a = nxt; continue
            if mn == 'sep':
                if v & 0x20: m8 = True; mE = False
                if v & 0x10: x8 = True; xE = False
                a = nxt; continue
            if mn in ('rtl', 'rts', 'stp', 'wai', 'brk', 'cop'):
                break
            if mn in BRC:
                d = v - 0x100 if v >= 0x80 else v
                t = nxt + d
                targets.add((t, m8, x8))
                work.append((t, m8, x8, mE, xE))
                if mn == 'bra': break
                a = nxt; continue
            if mn == 'brl':
                d = v - 0x10000 if v >= 0x8000 else v
                t = ((nxt + d) & 0xFFFF) | bank
                targets.add((t, m8, x8)); work.append((t, m8, x8, mE, xE)); break
            if mn == 'jml':
                if rom.offset(v) is not None and (follow_hooked or v not in HOOKED):
                    targets.add((v, m8, x8)); work.append((v, m8, x8, mE, xE))
                break
            if mn == 'jmp' and mode == 'abs':
                t = v | bank
                targets.add((t, m8, x8)); work.append((t, m8, x8, mE, xE)); break
            if mn in BAIL or mode in ('sr', 'srindy', 'absind', 'absindx', 'absindl'):
                break
            if mn == 'jsl' and v != 0xCC73ED and rom.offset(v) is not None:
                # a callee may leave M/X changed (ScreenOff: sep #$20 ... rtl): follow its exit state
                S = exit_state(v, m8, x8)
                if S is not None and len(S) == 1 and next(iter(S)) != (m8, x8):
                    es = next(iter(S))
                    CALLX[K(a, m8, x8)] = es
                    if es[0] != m8: mE = False
                    if es[1] != x8: xE = False
                    m8, x8 = es
                elif S is not None and len(S) > 1:
                    # several exit states: the continuation dispatches on the real M/X
                    CALLX[K(a, m8, x8)] = tuple(sorted(S))
                    for (sm, sx) in sorted(S):
                        targets.add((nxt, sm, sx))
                        work.append((nxt, sm, sx, mE and sm == m8, xE and sx == x8))
                    break
            a = nxt
    return seen, targets, need


CALLX = {}
HOOKED = set()     # the hand-written hooks: a jml to one ends the generated routine there
_EXIT = {}


def exit_state(v, m8, x8):
    """The set of (M8, X8) at the rtl's of the routine at v entered with m8/x8, or None if unknown."""
    k = K(v, m8, x8)
    if k in _EXIT: return _EXIT[k]
    _EXIT[k] = None          # recursion: assume unknown
    try:
        seen, targets, need = trace(v, m8, x8, follow_hooked=True)
    except Fail:
        return None
    st = {(q[0], q[1]) for q in seen.values() if q[2] == 'rtl'}
    if any(q[2] in BAIL or q[3] in ('sr', 'srindy', 'absind', 'absindx', 'absindl') for q in seen.values()):
        st = set()
    r = frozenset(st) if st else None
    _EXIT[k] = r
    return r


def emit(entry, seen, targets, wx=None, em8=False, ex8=False, wx_bail=()):
    L = []
    wcol = set()
    wbail = set()

    def w(s):
        L.append('    ' + s)
    keys = sorted(seen, key=lambda k: (k & 0xFFFFFF, k >> 24))
    ent = [k for k in keys if (k & 0xFFFFFF) == entry and not (k >> 24)]
    ent_key = None
    for k in keys:
        if (k & 0xFFFFFF) == entry and seen[k][0] == False and seen[k][1] == False:
            ent_key = k
    # entry state: first traced instance; recover from need-state (always 16/16 at start for generator)
    ent_key = K(entry, em8, ex8)
    if ent_key not in seen:
        ent_key = [k for k in keys if (k & 0xFFFFFF) == entry][0]
    w('goto %s;' % LB(entry, seen[ent_key][0], seen[ent_key][1]))
    used_ret = set()
    for ki, key in enumerate(keys):
        a = key & 0xFFFFFF
        m8, x8, mn, mode, v, n = seen[key]
        nxt = a + 1 + n
        if wx and key in wx and a not in used_ret:
            used_ret.add(a)
            L.append(' case 0x%06X:' % a)
            RETS.append((a, m8, x8))
            L.append('    gl_ = 0;')
        L.append(' %s: __attribute__((unused));' % LB(a, m8, x8))
        m = m8
        x = x8
        _nl = len(L)

        def bail():
            BAILS.append((mn, mode))
            w('JumpLong(0x%06X); return;' % a)

        def E():
            return ea(mode, v)

        def rd(width8):
            return ('g_rd8(%s)' if width8 else 'g_rd16(%s)') % E()
        if mn == 'lda' and wx is not None and key in wx_bail:
            bail(); continue
        if mn == 'lda':
            if mode == 'imm_m': src = '0x%X' % v
            elif E() is None: bail(); continue
            else: src = rd(m)
            if m: w('c->a = (c->a & 0xFF00) | (uint8_t)(%s); gnz8(c, (uint8_t)c->a);' % src)
            else: w('c->a = %s; gnz16(c, c->a);' % src)
        elif mn == 'sta':
            if E() is None: bail(); continue
            w(('g_wr8(%s, (uint8_t)c->a);' if m else 'g_wr16(%s, c->a);') % E())
        elif mn == 'stz':
            if mode not in ('dp', 'dpx', 'abs', 'absx'): bail(); continue
            w(('g_wr8(%s, 0);' if m else 'g_wr16(%s, 0);') % E())
        elif mn in ('and', 'ora', 'eor'):
            if mode == 'imm_m': src = '0x%X' % v
            elif E() is None: bail(); continue
            else: src = rd(m)
            op = {'and': '&', 'ora': '|', 'eor': '^'}[mn]
            if m: w('c->a = (c->a & 0xFF00) | (uint8_t)((uint8_t)c->a %s (%s)); gnz8(c, (uint8_t)c->a);' % (op, src))
            else: w('c->a = (uint16_t)(c->a %s (%s)); gnz16(c, c->a);' % (op, src))
        elif mn in ('adc', 'sbc', 'cmp'):
            if mode == 'imm_m': src = '0x%X' % v
            elif E() is None: bail(); continue
            else: src = rd(m)
            if mn == 'cmp': w('gcmp%d(c, c->a, %s);' % (8 if m else 16, src))
            else: w('g%s%d(c, %s);' % (mn, 8 if m else 16, src))
        elif mn == 'bit':
            if mode == 'imm_m': w('gbit%d(c, 0x%X, 0);' % (8 if m else 16, v))
            elif E() is None: bail(); continue
            else: w('gbit%d(c, %s, 1);' % (8 if m else 16, rd(m)))
        elif mn in ('ldx', 'ldy'):
            r = 'c->x' if mn == 'ldx' else 'c->y'
            if mode == 'imm_x': src = '0x%X' % v
            elif E() is None: bail(); continue
            else: src = rd(x)
            w('%s = %s; gnz%d(c, %s);' % (r, src, 8 if x else 16, r))
        elif mn in ('stx', 'sty'):
            r = 'c->x' if mn == 'stx' else 'c->y'
            if E() is None: bail(); continue
            w(('g_wr8(%s, (uint8_t)%s);' if x else 'g_wr16(%s, %s);') % (E(), r))
        elif mn in ('cpx', 'cpy'):
            r = 'c->x' if mn == 'cpx' else 'c->y'
            if mode == 'imm_x': src = '0x%X' % v
            elif E() is None: bail(); continue
            else: src = rd(x)
            w('gcmp%d(c, %s, %s);' % (8 if x else 16, r, src))
        elif mn in ('inx', 'iny', 'dex', 'dey'):
            r = 'c->' + mn[2]
            d = '+ 1' if mn[:2] == 'in' else '- 1'
            if x: w('%s = (uint8_t)(%s %s); gnz8(c, (uint8_t)%s);' % (r, r, d, r))
            else: w('%s = (uint16_t)(%s %s); gnz16(c, %s);' % (r, r, d, r))
        elif mn in ('inc', 'dec') and mode == 'acc':
            d = '+ 1' if mn == 'inc' else '- 1'
            if m: w('c->a = (c->a & 0xFF00) | (uint8_t)((uint8_t)c->a %s); gnz8(c, (uint8_t)c->a);' % d)
            else: w('c->a = (uint16_t)(c->a %s); gnz16(c, c->a);' % d)
        elif mn in ('inc', 'dec'):
            if E() is None: bail(); continue
            d = '+ 1' if mn == 'inc' else '- 1'
            if m: w('{ uint8_t t_ = (uint8_t)(g_rd8(%s) %s); g_wr8(%s, t_); gnz8(c, t_); }' % (E(), d, E()))
            else: w('{ uint16_t t_ = (uint16_t)(g_rd16(%s) %s); g_wr16(%s, t_); gnz16(c, t_); }' % (E(), d, E()))
        elif mn in ('asl', 'lsr', 'rol', 'ror') and mode == 'acc':
            if m: w('c->a = (c->a & 0xFF00) | g%s8(c, (uint8_t)c->a);' % mn)
            else: w('c->a = g%s16(c, c->a);' % mn)
        elif mn in ('asl', 'lsr', 'rol', 'ror'):
            if E() is None: bail(); continue
            if m: w('{ uint8_t t_ = g%s8(c, g_rd8(%s)); g_wr8(%s, t_); }' % (mn, E(), E()))
            else: w('{ uint16_t t_ = g%s16(c, g_rd16(%s)); g_wr16(%s, t_); }' % (mn, E(), E()))
        elif mn in ('tax', 'tay'):
            r = 'c->x' if mn == 'tax' else 'c->y'
            if x: w('%s = (uint8_t)c->a; gnz8(c, (uint8_t)%s);' % (r, r))
            else: w('%s = c->a; gnz16(c, %s);' % (r, r))
        elif mn in ('txa', 'tya'):
            r = 'c->x' if mn == 'txa' else 'c->y'
            if m: w('c->a = (c->a & 0xFF00) | (uint8_t)%s; gnz8(c, (uint8_t)c->a);' % r)
            else: w('c->a = %s; gnz16(c, c->a);' % r)
        elif mn in ('txy', 'tyx'):
            s_, d_ = ('c->x', 'c->y') if mn == 'txy' else ('c->y', 'c->x')
            w('%s = %s; gnz%d(c, %s);' % (d_, s_, 8 if x else 16, d_))
        elif mn == 'xba':
            w('c->a = (uint16_t)(c->a << 8 | c->a >> 8); gnz8(c, (uint8_t)c->a);')
        elif mn == 'clc': w('c->p &= ~FC;')
        elif mn == 'sec': w('c->p |= FC;')
        elif mn == 'clv': w('c->p &= ~FV;')
        elif mn == 'phb': w('Push8((uint8_t)c->db);')
        elif mn == 'plb': w('c->db = Pull8(); gnz8(c, (uint8_t)c->db);')
        elif mn == 'sei': w('c->p |= 0x04;')
        elif mn == 'cli': w('c->p &= ~0x04;')
        elif mn == 'nop': pass
        elif mn == 'rep':
            w('c->p &= ~0x%02X;' % v)
        elif mn == 'sep':
            w('c->p |= 0x%02X;' % v)
            if v & 0x10: w('c->x &= 0xFF; c->y &= 0xFF;')
        elif mn in ('pha', 'pla', 'phx', 'plx', 'phy', 'ply'):
            r = {'a': 'c->a', 'x': 'c->x', 'y': 'c->y'}[mn[2]]
            wide = not (m if mn[2] == 'a' else x)
            if mn[1] == 'h':
                if wide: w('Push8(%s >> 8); Push8((uint8_t)%s);' % (r, r))
                else: w('Push8((uint8_t)%s);' % r)
            else:
                if wide: w('%s = Pull8(); %s |= (uint16_t)Pull8() << 8; gnz16(c, %s);' % (r, r, r))
                elif mn[2] == 'a': w('c->a = (c->a & 0xFF00) | Pull8(); gnz8(c, (uint8_t)c->a);')
                else: w('%s = Pull8(); gnz8(c, (uint8_t)%s);' % (r, r))
        elif mn == 'jsl':
            if v == 0xCC73ED:
                w('anim_draw();')
            else:
                if nxt in used_ret:
                    bail(); continue
                used_ret.add(nxt)
                w('CO_CALL(0x%06X, 0x%06X); gl_ = 0;' % (v, nxt))
                cx = CALLX.get(key, (m8, x8))
                if cx and isinstance(cx[0], tuple):
                    RETS.append((nxt, cx[0][0] if len({q[0] for q in cx}) == 1 else None,
                                 cx[0][1] if len({q[1] for q in cx}) == 1 else None))
                else:
                    RETS.append((nxt,) + cx)
            cx = CALLX.get(key, (m8, x8))
            if cx and isinstance(cx[0], tuple):
                w('g_gen_tr2(0x%06X);' % nxt)
                w('switch (c->p & (FM | FX)) {')
                for (sm, sx) in cx:
                    w(' case %s: goto %s;' % (('FM' if sm else '0') + (' | FX' if sx else ''), LB(nxt, sm, sx)))
                w(' default: fprintf(stderr, "gen: unexpected M/X after call at %06X\\n"); abort();' % nxt)
                w('}')
                continue
            pm_, px_ = cx
            es = ('FM' if pm_ else '0') + (' | FX' if px_ else '')
            w('if ((c->p & (FM | FX)) != (%s)) { JumpLong(0x%06X); return; }' % (es, nxt))
            w('g_gen_tr2(0x%06X);' % nxt)
            import os
            if os.environ.get('GENCUT') == '%06X' % nxt: w('JumpLong(0x%06X); return;' % nxt)
        elif mn == 'rtl':
            w('Ret_RTL(); return;')
        elif mn in BRC:
            d = v - 0x100 if v >= 0x80 else v
            t = nxt + d
            _skip = False
            cond = {'bpl': '!(c->p & FN)', 'bmi': '(c->p & FN)', 'bvc': '!(c->p & FV)', 'bvs': '(c->p & FV)',
                    'bcc': '!(c->p & FC)', 'bcs': '(c->p & FC)', 'bne': '!(c->p & FZ)', 'beq': '(c->p & FZ)',
                    'bra': '1'}[mn]
            if t <= a:
                body = [q for q in sorted(seen) if t <= (q & 0xFFFFFF) <= a and (q >> 24) == (key >> 24)]
                if all(seen[q][2] in ('lda', 'cmp', 'bit', 'and', 'cpx', 'cpy', 'nop', 'beq', 'bne', 'bpl', 'bmi', 'bcc', 'bcs', 'bvc', 'bvs', 'bra') and seen[q][3] != 'acc'
                       for q in body):
                    if any(seen[q][3] == 'long' and 0x2140 <= (seen[q][4] & 0xFFFFFF) <= 0x2143 for q in body):
                        w('if (%s) { if (++gl_ > 200000) { JumpLong(0x%06X); return; } goto %s; }   /* APU port poll */' % (cond, t, LB(t, m8, x8)))
                        _skip = True
                        if mn == 'bra': continue
                    else:
                        w('if (%s) { JumpLong(0x%06X); return; }   /* wait loop: left to the interpreter */' % (cond, t))
                        if mn == 'bra': continue
                        wcol.add(K(nxt, m8, x8))
                        # the idiom's lda must run in the interpreter (frame-step NMIs are raised
                        # when the interpreter reaches it): bail there, not at the loop head
                        kh = K(t, m8, x8)
                        if kh in seen and seen[kh][2] == 'lda': wbail.add(kh)
                        else:
                            for q in seen:
                                if (q >> 24) == (key >> 24) and seen[q][2] == 'lda' and (q & 0xFFFFFF) + 1 + seen[q][5] == t:
                                    wbail.add(q)
                        _skip = True
            if not (t <= a and _skip):
                if t <= a:
                    w('if (%s) { if (++gl_ > 200000) { JumpLong(0x%06X); return; } goto %s; }' % (cond, t, LB(t, m8, x8)))
                elif mn == 'bra': w('goto %s;' % LB(t, m8, x8))
                else: w('if (%s) goto %s;' % (cond, LB(t, m8, x8)))
        elif mn == 'brl':
            d = v - 0x10000 if v >= 0x8000 else v
            w('goto %s;' % LB(((nxt + d) & 0xFFFF) | (a & 0xFF0000), m8, x8))
        elif mn == 'jmp' and mode == 'abs':
            w('goto %s;' % LB(v | (a & 0xFF0000), m8, x8))
        elif mn == 'jml':
            if K(v, m8, x8) in seen: w('goto %s;' % LB(v, m8, x8))
            else: w('JumpLong(0x%06X); return;' % v)
        else:
            bail()
            continue
        if mn in ('rtl', 'bra', 'brl', 'jmp', 'jml', 'rts', 'stp', 'wai', 'brk', 'cop'):
            continue
        pm, px = (m8, x8)
        if mn == 'jsl' and isinstance(CALLX.get(key, (0, 0))[0], bool): pm, px = CALLX[key]
        if mn == 'rep':
            if v & 0x20: pm = False
            if v & 0x10: px = False
        if mn == 'sep':
            if v & 0x20: pm = True
            if v & 0x10: px = True
        sk = K(nxt, pm, px)
        if sk in seen:
            if ki + 1 >= len(keys) or keys[ki + 1] != sk:
                w('goto %s;' % LB(nxt, pm, px))
        else:
            w('JumpLong(0x%06X); return;' % nxt)
    emit.wcol = wcol
    emit.wbail = wbail
    return L


RETS = []
BAILS = []


def full(entry, em8=False, ex8=False):
    del RETS[:]
    seen, targets, need = trace(entry, em8, ex8)
    emit(entry, seen, targets, None, em8, ex8)
    wx = set(emit.wcol)
    wb = set(emit.wbail)
    del RETS[:]
    return seen, need, emit(entry, seen, targets, wx, em8, ex8, wb), targets




PRELUDE = r"""/* ---- Round 4: routines translated mechanically from the ROM by
 * tools-free script (instruction by instruction, exact 65816 semantics for
 * the subset below; anything else, and every wait loop, hands the machine
 * back to the interpreter at that instruction with JumpLong). ---- */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
static volatile uint32_t g_gen_last, g_gen_n;
static int g_gen_trace;
static void g_gen_tr(uint32_t a) { if (g_gen_trace) fprintf(stderr, "G %06X pc=%06X\n", (unsigned)a, (unsigned)g_entry_pc); }
static void g_gen_tr2(uint32_t a) { if (g_gen_trace) fprintf(stderr, "R %06X A=%04X X=%04X Y=%04X P=%02X\n", (unsigned)a, g_cpu->a, g_cpu->x, g_cpu->y, g_cpu->p); }
__attribute__((constructor)) static void g_gen_init(void) { g_gen_trace = getenv("GENTRACE") != NULL; }
static inline uint8_t g_rd8(uint32_t a) { return ReadLong8(a & 0xFFFFFF); }
static inline uint16_t g_rd16(uint32_t a) { return g_rd8(a) | (uint16_t)g_rd8(a + 1) << 8; }
static inline void g_wr8(uint32_t a, uint8_t v) { WriteLong8(a & 0xFFFFFF, v); }
static inline void g_wr16(uint32_t a, uint16_t v) { g_wr8(a, (uint8_t)v); g_wr8(a + 1, v >> 8); }
static inline uint32_t gptr2(uint16_t dp) { return g_rd16(dp); }
static inline uint32_t gptr3(uint16_t dp) { return g_rd16(dp) | (uint32_t)g_rd8(dp + 2) << 16; }
static inline void gnz8(Cpu *c, uint8_t v) { c->p = (c->p & ~(FN | FZ)) | (v & 0x80 ? FN : 0) | (v ? 0 : FZ); }
static inline void gnz16(Cpu *c, uint16_t v) { c->p = (c->p & ~(FN | FZ)) | (v & 0x8000 ? FN : 0) | (v ? 0 : FZ); }
static inline void gadc8(Cpu *c, uint8_t v)
{
    unsigned a = c->a & 0xFF, r = a + v + (c->p & FC ? 1 : 0);
    c->p = (c->p & ~(FC | FV)) | (r > 0xFF ? FC : 0) | ((~(a ^ v) & (a ^ r) & 0x80) ? FV : 0);
    c->a = (c->a & 0xFF00) | (r & 0xFF);
    gnz8(c, (uint8_t)r);
}
static inline void gadc16(Cpu *c, uint16_t v)
{
    uint32_t a = c->a, r = a + v + (c->p & FC ? 1 : 0);
    c->p = (c->p & ~(FC | FV)) | (r > 0xFFFF ? FC : 0) | ((~(a ^ v) & (a ^ r) & 0x8000) ? FV : 0);
    c->a = (uint16_t)r;
    gnz16(c, (uint16_t)r);
}
static inline void gsbc8(Cpu *c, uint8_t v) { gadc8(c, (uint8_t)~v); }
static inline void gsbc16(Cpu *c, uint16_t v) { gadc16(c, (uint16_t)~v); }
static inline void gcmp8(Cpu *c, uint16_t r, uint8_t v)
{
    uint8_t a = (uint8_t)r;
    c->p = (c->p & ~FC) | (a >= v ? FC : 0);
    gnz8(c, (uint8_t)(a - v));
}
static inline void gcmp16(Cpu *c, uint16_t a, uint16_t v)
{
    c->p = (c->p & ~FC) | (a >= v ? FC : 0);
    gnz16(c, (uint16_t)(a - v));
}
static inline void gbit8(Cpu *c, uint8_t v, int mem)
{
    c->p = (c->p & ~FZ) | (((uint8_t)c->a & v) ? 0 : FZ);
    if (mem) c->p = (c->p & ~(FN | FV)) | (v & 0x80 ? FN : 0) | (v & 0x40 ? FV : 0);
}
static inline void gbit16(Cpu *c, uint16_t v, int mem)
{
    c->p = (c->p & ~FZ) | ((c->a & v) ? 0 : FZ);
    if (mem) c->p = (c->p & ~(FN | FV)) | (v & 0x8000 ? FN : 0) | (v & 0x4000 ? FV : 0);
}
static inline uint8_t gasl8(Cpu *c, uint8_t v) { c->p = (c->p & ~FC) | (v >> 7 ? FC : 0); v <<= 1; gnz8(c, v); return v; }
static inline uint16_t gasl16(Cpu *c, uint16_t v) { c->p = (c->p & ~FC) | (v >> 15 ? FC : 0); v <<= 1; gnz16(c, v); return v; }
static inline uint8_t glsr8(Cpu *c, uint8_t v) { c->p = (c->p & ~FC) | (v & 1 ? FC : 0); v >>= 1; gnz8(c, v); return v; }
static inline uint16_t glsr16(Cpu *c, uint16_t v) { c->p = (c->p & ~FC) | (v & 1 ? FC : 0); v >>= 1; gnz16(c, v); return v; }
static inline uint8_t grol8(Cpu *c, uint8_t v) { int k = c->p & FC ? 1 : 0; c->p = (c->p & ~FC) | (v >> 7 ? FC : 0); v = (uint8_t)(v << 1 | k); gnz8(c, v); return v; }
static inline uint16_t grol16(Cpu *c, uint16_t v) { int k = c->p & FC ? 1 : 0; c->p = (c->p & ~FC) | (v >> 15 ? FC : 0); v = (uint16_t)(v << 1 | k); gnz16(c, v); return v; }
static inline uint8_t gror8(Cpu *c, uint8_t v) { int k = c->p & FC ? 0x80 : 0; c->p = (c->p & ~FC) | (v & 1 ? FC : 0); v = (uint8_t)(v >> 1 | k); gnz8(c, v); return v; }
static inline uint16_t gror16(Cpu *c, uint16_t v) { int k = c->p & FC ? 0x8000 : 0; c->p = (c->p & ~FC) | (v & 1 ? FC : 0); v = (uint16_t)(v >> 1 | k); gnz16(c, v); return v; }

"""


LISTS = ROOT + '/tools/sbm2/gen_c1a_lists.txt'
OUT = ROOT + '/port/game_c1a_gen.inc'
GEN_FILES = ('game_c1a_gen.inc', 'game_c0a_gen.inc')
HEAD = ('/* game_c1a_gen.inc  --  GENERATED by tools/sbm2/gen_c1a.py from the ROM.  Do not edit,\n'
        ' * do not commit (.gitignore).  Included by port/game_c1a.inc. */\n')


def read_lists():
    extra, nsd, bl = [], set(), set()
    for line in open(LISTS):
        t = line.split('#')[0].split()
        if not t: continue
        if t[0] == 'extra':
            extra.append((int(t[1], 16), 'm8' in t[2:], 'x8' in t[2:]))
        elif t[0] == 'nsd': nsd.add(int(t[1], 16))
        elif t[0] == 'bl': bl.add(int(t[1], 16))
        elif t[0] == 'native':      # a port/game module owns it; `native LO HI` is an address range
            bl.update(range(int(t[1], 16), int(t[-1], 16) + 1))
        else: raise SystemExit('bad lists line: ' + line)
    return extra, nsd, bl


def entries():
    ents = []
    for line in open(W + 'docs/port-round4/c1cc.txt'):
        if line.startswith('#') or not line.strip(): continue
        bank, off = line.split()[0].split(':')
        ents.append((int(bank + off, 16), False, False))
    return ents


def hooked_elsewhere():
    """Every address in a hook table of the hand-written port files."""
    hooked = set()
    for f in glob.glob(W + 'port/*.c') + glob.glob(W + 'port/*.inc'):
        if os.path.basename(f) in GEN_FILES: continue
        for m in re.finditer(r'\{\s*0x([0-9A-Fa-f]{6}),', open(f).read()):
            hooked.add(int(m.group(1), 16))
    return hooked


def sname(addr, em8, ex8):
    return 'gen_%06X%s%s' % (addr, '_m8' if em8 else '', '_x8' if ex8 else '')


def generate():
    extra, nsd, bl = read_lists()
    skip = hooked_elsewhere()
    HOOKED.update(skip)
    out_fn, out_tab, done, skipped = [], [], set(), []
    info = {}
    for (addr, em8, ex8) in entries() + extra:
        if addr in skip or addr in bl or (addr, em8, ex8) in done: continue
        try:
            seen, need, body, targets = full(addr, em8, ex8)
        except Fail as e:
            skipped.append((addr, str(e))); continue
        first = [l for l in body if l.strip() and not l.strip().startswith('goto')
                 and not l.strip().endswith('unused));') and not l.strip().startswith('case ')
                 and not l.strip().startswith('gl_')]
        lab = ' L%06X_%d%d:' % (addr, em8, ex8)
        selfwait = any(('JumpLong(0x%06X); return;' % addr) in l and 'wait loop' in l for l in body)
        for i_, l_ in enumerate(body):
            if l_.startswith(lab):
                if 'JumpLong(0x%06X); return;' % addr in body[i_ + 1]: selfwait = True
                break
        if not body or (first and ('JumpLong(0x%06X); return;' % addr) in first[0] and 'wait loop' not in first[0]):
            skipped.append((addr, 'first insn bails')); continue
        name = sname(addr, em8, ex8)
        pcl, pst = [], []
        if need['m']: (pst if em8 else pcl).append('FM')
        if need['x']: (pst if ex8 else pcl).append('FX')
        pc_, ps_ = ' | '.join(pcl) or '0', ' | '.join(pst) or '0'
        out_fn.append('static void %s(void)\n{\n    Cpu *c = g_cpu;\n    unsigned gl_;\n'
                      '    g_gen_last = 0x%06X; g_gen_n++; g_gen_tr(0x%06X);\n    (void)c; (void)gl_;\n'
                      '    CO_BEGIN;\n    gl_ = 0;\n%s\n    CO_END;\n}\n' % (name, addr, addr, '\n'.join(body)))
        info[addr] = (addr in nsd or any('wait loop' in l for l in body),
                      {int(m_, 16) for l in body for m_ in re.findall(r'CO_CALL\(0x([0-9A-F]+),', l)})
        ns = '@NS@%06X@' % addr
        if not selfwait:
            out_tab.append((addr, name, name, pc_, ps_, ns))
        for (r_, rm, rx) in sorted(set(RETS), key=lambda t: (t[0], str(t[1:]))):
            pc_ = '|'.join(([] if rm is not False else ['FM']) + ([] if rx is not False else ['FX'])) or '0'
            ps_ = '|'.join((['FM'] if rm else []) + (['FX'] if rx else [])) or '0'
            out_tab.append((r_, '%s@%06X' % (name, r_), name, pc_, ps_, ns))
        done.add((addr, em8, ex8))
    # NO_SHADOW for every routine that has a frame wait itself or calls (transitively) one that
    # does: the shadow check cannot run a frame boundary and would spin.
    nsw = {a for a, (w_, c_) in info.items() if w_}
    while True:
        more = {a for a, (w_, c_) in info.items() if a not in nsw and c_ & nsw}
        if not more: break
        nsw |= more
    out_tab = [t[:5] + ('NO_SHADOW' if int(t[5][4:10], 16) in nsw else '0',) for t in out_tab]
    out_fn = out_fn
    # The hook table keeps one entry per address (the first wins, there is no fall-through on a
    # state mismatch), and every entry at one address runs the same code from there on: keep the
    # one that is least picky about M/X (fewest p_clear/p_set bits), the first among equals.
    best = {}
    for t in out_tab:
        nb = (t[3] + t[4]).count('F')
        if t[0] not in best or nb < best[t[0]][0]: best[t[0]] = (nb, t)
    out_tab = ['    { 0x%06X, "%s", %s, %s, %s, %s },' % best[a][1]
               for a in sorted({t[0] for t in out_tab}, key=lambda a: [t[0] for t in out_tab].index(a))]
    block = (HEAD + PRELUDE + '\n'.join(out_fn) + '\n#define HOOKS_C1A_GEN \\\n' + ' \\\n'.join(out_tab) + '\n')
    return block, skipped, done


def unhooked():
    import subprocess
    r = subprocess.run([sys.executable, '-I', ROOT + '/tools/sbm2/unhooked_calls.py', 'C1', 'CC', 'C3'],
                       capture_output=True, text=True, cwd=ROOT).stdout
    return [int(m.group(1) + m.group(2), 16) for m in re.finditer(r'^(C[13C]):([0-9A-F]{4})\s', r, re.M)]


def main():
    args = sys.argv[1:]
    if args and args[0] == '--show':
        a = int(args[1], 16)
        seen, need, body, targets = full(a, 'm8' in args[2:], 'x8' in args[2:])
        print(need, len(seen)); print('\n'.join(body)); return
    path = OUT
    text = open(path).read() if os.path.exists(path) else None
    if args and args[0] == '--closure':
        for rnd in range(10):
            block, skipped, done = generate()
            open(path, 'w').write(block)
            have = {a for (a, _, _) in read_lists()[0]} | {a for (a, _, _) in entries()}
            new = [a for a in unhooked() if a not in have and a not in {s[0] for s in skipped}]
            print('closure round %d: %d new targets' % (rnd, len(new)))
            if not new: break
            with open(LISTS, 'a') as f:
                for a in sorted(new): f.write('extra %06X\n' % a)
        return
    new, skipped, done = generate()
    for a, why in skipped: print('skip %06X: %s' % (a, why), file=sys.stderr)
    if args and args[0] == '--check':
        print('up to date' if new == text else 'would change'); sys.exit(0 if new == text else 1)
    if new != text:
        open(path, 'w').write(new)
    print('%d routines' % len(done), file=sys.stderr)


if __name__ == '__main__':
    main()
