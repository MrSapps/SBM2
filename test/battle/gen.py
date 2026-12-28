#!/usr/bin/env python3
"""Writes a replay for `sbm2 --replay`: from power-on through the title to BATTLE GAME, then pad 1 plays
with pseudo-random moves and bombs. (arenaN.txt: gen.py 7N N --style bomber --level 7)

usage: gen.py SEED STAGE [options] > script.txt
  --tag            TAG MATCH instead of SINGLE MATCH
  --men N          players 2..N are MAN (not driven, they stand still) instead of COM
  --level L        COM level 1-9 (default 5)
  --rounds R       BATTLE count 1-9 (default 3)
  --time T         TIME: this many 'right' presses from 2:00
  --gbomber off    G-BOMBER off
  --frames F       gameplay length in video frames (default 12000)
  --style S        random | bomber (bomb-heavy) | walker (moves, rare bombs)
"""
import argparse, random

ap = argparse.ArgumentParser()
ap.add_argument('seed', type=int)
ap.add_argument('stage', type=int)
ap.add_argument('--tag', action='store_true')
ap.add_argument('--men', type=int, default=1)
ap.add_argument('--level', type=int, default=5)
ap.add_argument('--rounds', type=int, default=3)
ap.add_argument('--time', type=int, default=0)
ap.add_argument('--gbomber', default='on')
ap.add_argument('--frames', type=int, default=12000)
ap.add_argument('--style', default='random')
a = ap.parse_args()
rnd = random.Random(a.seed)
out = []
t = 0


def press(btn, hold=5, gap=25):
    global t
    out.append((t, btn))
    out.append((t + hold, '-'))
    t += hold + gap


out.append((0, '-'))
t = 1000
press('start', 5, 295)             # title -> menu
press('down', 5, 95)               # BATTLE GAME
press('a', 10, 190)                # -> SINGLE / TAG
if a.tag:
    press('down', 5, 25)
press('a', 10, 190)                # -> players
for row in range(2, 5):
    press('down', 5, 15)
    if row <= a.men:
        press('right', 5, 15)
press('a', 10, 190)                # -> rules
for _ in range(max(0, a.level - 5)):
    press('right', 5, 12)
for _ in range(max(0, 5 - a.level)):
    press('left', 5, 12)
press('down', 5, 15)
for _ in range(max(0, a.rounds - 3)):
    press('right', 5, 12)
for _ in range(max(0, 3 - a.rounds)):
    press('left', 5, 12)
press('down', 5, 15)
for _ in range(a.time):
    press('right', 5, 12)
if a.gbomber == 'off':
    press('down', 5, 15)
    press('right', 5, 12)
press('a', 10, 290)                # -> stage select
for _ in range(a.stage - 1):
    press('right', 5, 95)          # (the picture has to turn; battle1 to 3 were made with 12, too few to get there)
press('a', 10, 400)                # start
end = t + a.frames
dirs = ['up', 'down', 'left', 'right']
bomb = {'random': 0.12, 'bomber': 0.35, 'walker': 0.03}[a.style]
while t < end:
    n = rnd.randint(4, 24)
    d = rnd.choice(dirs) if rnd.random() < 0.8 else ''
    r2 = rnd.random()
    b = 'a' if r2 < bomb else ('b' if r2 < bomb + 0.05 else '')
    btn = '+'.join(x for x in (d, b) if x) or '-'
    out.append((t, btn))
    t += n
    if rnd.random() < 0.02:                      # skip result screens / confirm
        out.append((t, 'a'))
        t += 6
for f, b in out:
    print(f, b)
print(t, 'end')
