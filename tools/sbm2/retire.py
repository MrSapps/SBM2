#!/usr/bin/env python3
"""retire.py ADDR [ADDR...]: takes replaced routines out of the hand-written port files.

For each 24-bit ROM address: deletes its hook rows in port/game_*.inc and port/game.c, then every
static C function those rows named that nothing refers to any more (with the comment right above it,
and again until nothing changes: helpers only it used go too), and its line in
hookgen_c0a_entries.txt. A row in port/game.c that names a port/game adapter (Name_Xxx declared
extern) is kept. Prints what it did; review with git diff.
"""
import glob, os, re, sys

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
FILES = [f for f in sorted(glob.glob('port/game_*.inc')) if not f.endswith('_gen.inc')] + ['port/game.c']
text = {f: open(f).read() for f in FILES}
orig = dict(text)
FN = re.compile(r'((?:/\*(?:(?!\*/).)*\*/[ \t]*\n)?)^(static (?:inline )?[\w \*]+?\**(\w+)\([^;{]*\)\s*\{)', re.S | re.M)


def functions(f):
    s = text[f]
    for m in FN.finditer(s):
        i, depth = m.end(), 1
        while depth:
            t = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*'|[{}]", re.S).search(s, i)
            depth += {'{': 1, '}': -1}.get(t.group(0), 0)
            i = t.end()
        yield m.group(3), m.start(), i


def used(name, f, a, b):
    pat = re.compile(r'\b%s\b' % name)
    for g in FILES:
        s = text[g] if g != f else text[g][:a] + text[g][b:]
        s = re.sub(r'/\*.*?\*/|//[^\n]*', '', s, flags=re.S)
        s = re.sub(r'^static [\w \*]+\([^;{]*\);', '', s, flags=re.M)      # (declarations do not count)
        s = re.sub(r'"[^"\n]*"', '', s)
        if pat.search(s): return True
    return False


names = set()
for a in sys.argv[1:]:
    a = a.upper().replace('0X', '')
    for f in FILES:
        for m in list(re.finditer(r'^[ \t]*\{ 0x%s, "([^"]*)",\s*(\w+),[^\n]*\n' % a, text[f], re.M)):
            if not re.search(r'^static [^\n]*\b%s\(' % m.group(2), ''.join(text.values()), re.M): continue
            text[f] = text[f].replace(m.group(0), '', 1)
            names.add(m.group(2)); print(f'row  {f}: {a} {m.group(2)}')
    p = 'tools/sbm2/hookgen_c0a_entries.txt'
    s = open(p).read(); t = re.sub(r'^%s\n' % a, '', s, flags=re.M)
    if t != s: open(p, 'w').write(t); print(f'gen  {a}')

candidates = set(names)      # what the rows named, then the helpers of what was deleted
changed = True
while changed:
    changed = False
    for f in FILES:
        for n, a, b in list(functions(f)):
            body = text[f][a:b]
            if n in candidates and not used(n, f, a, b):
                candidates |= set(re.findall(r'\b(\w+)\s*\(', body))
                end = b + (1 if text[f][b:b + 1] == '\n' else 0)
                end += 1 if text[f][end:end + 1] == '\n' else 0
                text[f] = text[f][:a] + text[f][end:]
                text[f] = re.sub(r'^static [\w \*]+\b%s\([^;{]*\);[^\n]*\n' % n, '', text[f], flags=re.M)
                print(f'code {f}: {n} ({body.count(chr(10)) + 1} lines)')
                changed = True
                break
for f in FILES:
    if text[f] != orig[f]: open(f, 'w').write(text[f])
