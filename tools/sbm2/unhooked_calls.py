#!/usr/bin/env python3
"""List addresses the native code calls (CallLong/CallLongC/JumpLong/CO_CALL)
that have no hook table entry: each one drops back to the interpreter.
Usage: python3 -I tools/sbm2/unhooked_calls.py [bank-prefix ...]"""
import re, glob, sys, collections
src = ''.join(open(f).read() for f in sorted(glob.glob('port/game*.c') + glob.glob('port/game_*.inc')))
hooked = set(int(a, 16) for a in re.findall(r'\{\s*0x([0-9A-Fa-f]{6})\s*,\s*"', src))
calls = collections.Counter(int(a, 16) for a in re.findall(
    r'(?:CallLong|CallLongC|JumpLong|CO_CALL)\s*\(\s*0x([0-9A-Fa-f]{6})', src))
pre = [p.upper() for p in sys.argv[1:]]
miss = sorted(a for a in calls if a not in hooked and (not pre or any(('%06X' % a).startswith(p) for p in pre)))
for a in miss:
    print('%02X:%04X  %d call sites' % (a >> 16, a & 0xFFFF, calls[a]))
print('%d of %d call targets unhooked' % (len(miss), len(calls)), file=sys.stderr)
