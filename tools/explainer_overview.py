#!/usr/bin/env python3
"""A slow overview of the agent's architecture and GOAP, with three real examples (stage 1-1).

  overview.mp4   ~4 minutes, 1920x1080 30 fps, no audio, paced for a voice-over:
    title, the loop (game -> world view -> goals -> actions -> oracle -> commit),
    goals / tasks / the search, example 1 (the plan and A* for 1-1), example 2
    (the same board under two goals), example 3 (re-planning at three decisions),
    the oracle (the real look-ahead footage), and the numbers.

Needs the assets of tools/explainer_video.py (build/video/explainer/real/ and ex3_lookahead.mp4).
Usage: tools/explainer_overview.py
"""
import os, subprocess, sys
import numpy as np
from PIL import Image, ImageDraw
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import explainer_video as ev
from explainer_video import (W, H, FPS, F, BG, PANEL, INK, DIM, CYAN, RED, GREEN, AMBER, GOLD, ease, seg, mix, fade, tw, label, cell_ctr, REAL, OUT)

def ppm4(name, s=4):
    im = Image.open(f'{REAL}/{name}').convert('RGB'); return im.resize((im.width * s, im.height * s), Image.NEAREST)

def header(img, title, sub, step, t):
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, W, 145], fill=BG)
    tw(d, (40, 30), step, F['h2'], AMBER); tw(d, (92, 22), title, F['h1'], fade(INK, ease(seg(t, 0, .8))))
    tw(d, (42, 96), sub, F['body'], fade(DIM, ease(seg(t, .5, 1.5)))); return d

def read_plan(path):
    S, C = [], {}
    for ln in open(path):
        p = ln.split()
        if not p: continue
        if p[0] == 'S': S.append((p[2], int(p[3]), int(p[4]), int(p[5]), int(p[6])))
        elif p[0] == 'C': C[int(p[1])] = int(p[2])
    return S, [C[i] for i in range(len(S))]
def goal_line(path): return open(path).readline().strip()

# ------------------------------------------------------------ A. title
def sceneA(t):
    img = Image.new('RGB', (W, H), BG); d = ImageDraw.Draw(img)
    tw(d, (W // 2, 380), 'How the bot plays', F['big'], fade(INK, ease(seg(t, .3, 1.6))), 'mm')
    tw(d, (W // 2, 500), 'architecture and GOAP, with real examples from stage 1-1', F['h2'], fade(DIM, ease(seg(t, 1.5, 2.8))), 'mm')
    for i, s in enumerate(['reads the game\'s RAM, never pixels', 'plans with goals and A*', 'checks every move on a copy of the game first']):
        tw(d, (W // 2, 650 + i * 52), s, F['body'], fade(AMBER, ease(seg(t, 3 + i * .8, 4 + i * .8))), 'mm')
    return img

# ------------------------------------------------------------ B. architecture
BOXES = [  # name, sub, col, row
    ('GAME', 'the real ROM on a C port', 0, 0), ('WORLD VIEW', 'RAM as plain text', 1, 0), ('GOALS  (GOAP)', 'what to do next', 2, 0),
    ('ACTIONS', 'how: candidate moves', 2, 1), ('ORACLE', 'play each on a copy', 1, 1), ('COMMIT', 'press the exact pads', 0, 1)]
BX = [90, 700, 1310]; BY = [175, 470]; BW, BH = 520, 210
PLANPE0, _ = read_plan(REAL + '/planpe_000210.out')
DETAIL = [
    ('The game', ['The SNES ROM, run on a C port at 60 frames a second.', 'The bot never looks at pixels. It reads the console\'s RAM.'],
     ['tile map  $1C000      P1  $8000', 'objects  $8400-$8F00   bombs $12000']),
    ('World view', ['Every frame, RAM becomes a text snapshot: one class per map cell,', 'plus the player, bombs, enemies, items, the gate and panels.'],
     ['player x=136 y=151 hearts=0 bombs=1 fire=1', 'enemy slot=6 type=94 x=88 y=167 ...   gate 12 4 closed']),
    ('Goals (GOAP)', ['Decides WHAT to do next. A* over tasks (kill, bomb, item, panel, gate)', 'finds the cheapest order. Output: a task and where to stand.'],
     ['kill 5,10 from 6,10', 'item 5,8 from 5,8 via 5,8        (cost 2370 frames)']),
    ('Actions', ['Decides HOW to do that one task: a few candidate moves, e.g.', 'walk to a cell, or walk, drop a bomb, run to cover, wait it out.'],
     ['opt 1  bomb at (4,8), cover (4,6)', 'opt 2  bomb at (4,8), cover (6,12)']),
    ('Oracle', ['Plays each candidate ahead on a COPY of the live game.', 'It answers: does P1 live, and what changed (enemies, map)?'],
     ['opt 1  ->  dead 335        (P1 dies at frame 335)', 'opt 2  ->  dead -1         (lives)']),
    ('Commit', ['A candidate that lives and does the task is played: the exact pads', 'the copy used, one per frame. The game is deterministic. Then decide again.'],
     ['do clear the way to item 5,8: bomb at (4,8), cover (6,12)', '    (202 frames; option 2, 7 sims so far)'])]
THUMB = ppm4('f002139.ppm', 1).resize((192, 168), Image.NEAREST)
ARROWS = [(0, 1), (1, 2), (2, 3), (3, 4), (4, 5), (5, 0)]
def box_rect(i): n, s, c, r = BOXES[i]; return BX[c], BY[r], BX[c] + BW, BY[r] + BH
def edge_pt(i, j):
    a, b = box_rect(i), box_rect(j); ac = ((a[0] + a[2]) / 2, (a[1] + a[3]) / 2); bc = ((b[0] + b[2]) / 2, (b[1] + b[3]) / 2)
    if abs(ac[0] - bc[0]) > 10:   # horizontal
        sgn = 1 if bc[0] > ac[0] else -1
        return (ac[0] + sgn * BW / 2, ac[1]), (bc[0] - sgn * BW / 2, bc[1])
    sgn = 1 if bc[1] > ac[1] else -1
    return (ac[0], ac[1] + sgn * BH / 2), (bc[0], bc[1] - sgn * BH / 2)
def arrow(d, p, q, col, k=1.0, w=6):
    x = p[0] + (q[0] - p[0]) * k; y = p[1] + (q[1] - p[1]) * k; d.line([p, (x, y)], fill=col, width=w)
    if k >= 1:
        import math
        a = math.atan2(q[1] - p[1], q[0] - p[0]); L = 22
        d.polygon([q, (q[0] - L * math.cos(a - .4), q[1] - L * math.sin(a - .4)), (q[0] - L * math.cos(a + .4), q[1] - L * math.sin(a + .4))], fill=col)
PER = 7.0
def sceneB(t):
    img = Image.new('RGB', (W, H), BG); img = header(img, 'The architecture: one loop, six parts', 'The bot decides again after every move.', '1', t) and img
    d = ImageDraw.Draw(img)
    cur = int(max(0, t - 3) // PER) if t >= 3 else -1; cur = min(cur, 5)
    tt = (t - 3) - cur * PER if cur >= 0 else 0
    for i in range(6):
        x0, y0, x1, y1 = box_rect(i); on = (i == cur); done = cur > i or t > 3 + 6 * PER
        vis = i <= cur or t > 3 + 6 * PER
        col = AMBER if on else (GREEN if done else (60, 68, 86))
        d.rounded_rectangle([x0, y0, x1, y1], 20, fill=(30, 36, 48) if on else PANEL, outline=col, width=5 if on else 2)
        tw(d, ((x0 + x1) // 2, y0 + 44), BOXES[i][0], F['h2'], INK if vis else DIM, 'mm'); tw(d, ((x0 + x1) // 2, y0 + 88), BOXES[i][1], F['small'], DIM, 'mm')
        if i == 0: img.paste(THUMB, (x0 + 164, y0 + 20 + 0)) if False else None
    d = ImageDraw.Draw(img)
    for k, (i, j) in enumerate(ARROWS):
        p, q = edge_pt(i, j); a = 3 + (k) * PER - 1.2
        kk = ease(seg(t, a, a + 1.2)) if k < 5 else ease(seg(t, 3 + 6 * PER - 3, 3 + 6 * PER - 1.8))
        if k < 5 or t > 3 + 6 * PER - 3: arrow(d, p, q, AMBER if (cur == j or cur == i) else (110, 120, 140), kk)
    # thumbnail inside GAME box
    x0, y0, x1, y1 = box_rect(0); img.paste(THUMB.resize((112, 98)), (x0 + 204, y0 + 104)) if (cur >= 0 or t > 3) else None
    d = ImageDraw.Draw(img)
    if cur >= 0 and t < 3 + 6 * PER:
        ttl, lines, snip = DETAIL[cur]; k = ease(seg(tt, .4, 1.4))
        d.rounded_rectangle([90, 735, 1830, 1040], 18, fill=PANEL)
        tw(d, (125, 760), ttl, F['h2'], fade(AMBER, k, PANEL))
        for n, s in enumerate(lines): tw(d, (125, 815 + n * 40), s, F['body'], fade(INK, ease(seg(tt, .8 + n * .6, 1.8 + n * .6)), PANEL))
        for n, s in enumerate(snip): tw(d, (125, 925 + n * 34), s, F['mono'], fade((150, 215, 170), ease(seg(tt, 3 + n * .6, 4 + n * .6)), PANEL))
        tw(d, (1800, 1010), 'real output from stage 1-1', F['tiny'], DIM, 'rd')
    elif t >= 3 + 6 * PER:
        d.rounded_rectangle([90, 735, 1830, 1040], 18, fill=PANEL)
        tw(d, (W // 2, 840), 'GOALS say what.  ACTIONS say how.  The ORACLE checks it.  Only then the pads go in.', F['h2'], INK, 'mm')
        tw(d, (W // 2, 910), 'The planner itself takes about 2 to 50 ms a decision; the simulations run on copies of the game.', F['body'], DIM, 'mm')
    return img
DUR_B = 3 + 6 * PER + 5

# ------------------------------------------------------------ C. GOAP concepts
def sceneC1(t):
    img = ev.board(dim=0.45); header(img, 'GOAP 1: goals', 'A goal is a condition. It never names a path.', '2', t); d = ImageDraw.Draw(img); ev.panel(d)
    chips = [('exit', 'P1 stands on the open gate'), ('blocks', 'no soft blocks left'), ('enemies', 'no killable enemy left'), ('items', 'no item left'), ('powerups', 'no wanted item left: bomb up, fire up, heart')]
    for i, (g, desc) in enumerate(chips):
        k = ease(seg(t, 1.5 + i * 1.6, 2.3 + i * 1.6)); y = 190 + i * 100
        d.rounded_rectangle([1126, y, 1400, y + 60], 14, fill=fade((30, 60, 40), k, PANEL), outline=fade(GREEN, k, PANEL), width=3); tw(d, (1263, y + 30), g, F['monob'], fade(GREEN, k, PANEL), 'mm')
        tw(d, (1126, y + 68), desc, F['tiny'], fade(DIM, k, PANEL))
    k = ease(seg(t, 11, 12.5))
    if k > 0:
        tw(d, (1126, 700), 'Joined with  +', F['small'], fade(DIM, k, PANEL))
        d.rounded_rectangle([1126, 745, 1620, 805], 14, fill=fade((50, 50, 20), k, PANEL), outline=fade(AMBER, k, PANEL), width=3); tw(d, (1373, 775), 'powerups+exit', F['monob'], fade(AMBER, k, PANEL), 'mm')
        tw(d, (1126, 830), 'the goal the bot runs in every stage', F['small'], fade(INK, k, PANEL))
    gx, gy = cell_ctr(*ev.GATE); d.ellipse([gx - 30, gy - 30, gx + 30, gy + 30], outline=GREEN, width=5)
    return img

KINDS = ['KillEnemy', 'BombSoft', 'TogglePanel', 'LightCrystal', 'PickItem', 'EnterGate', 'HurtBoss', 'PushBlock', 'PressButton', 'SpawnPlatform', 'FlipSwitch']
def sceneC2(t):
    img = ev.board(dim=0.55); header(img, 'GOAP 2: tasks', 'The world view gives a list of tasks. Nothing stage-specific.', '2', t); d = ImageDraw.Draw(img); ev.panel(d)
    tw(d, (1126, 172), 'every kind of task the planner knows', F['tiny'], DIM)
    for i, k in enumerate(KINDS):
        kk = ease(seg(t, 1 + i * .35, 1.6 + i * .35)); tw(d, (1126 + (i // 6) * 340, 205 + (i % 6) * 36), k, F['mono'], fade(INK, kk, PANEL))
    tw(d, (1126, 450), 'on this map (36 tasks):', F['small'], AMBER)
    groups = [('kill', 'KillEnemy', RED), ('soft', 'BombSoft', (255, 170, 60)), ('item', 'PickItem', GREEN), ('panel', 'TogglePanel', GOLD), ('gate', 'EnterGate', CYAN)]
    n = 0
    for j, (kind, nm, col) in enumerate(groups):
        cells = [v for v in ev.TASKS.values() if v[0] == kind]; a = 6 + j * 1.8; kk = ease(seg(t, a, a + .8))
        tw(d, (1126, 495 + j * 44), f'{nm:12} x {len(cells)}', F['mono'], fade(col, kk, PANEL))
        for (_, c, r) in cells:
            x, y = cell_ctr(c, r); rr = 12 if kind == 'soft' else 18
            if kk > 0: d.ellipse([x - rr, y - rr, x + rr, y + rr], outline=fade(col, kk, (30, 30, 30)), width=4)
    tw(d, (1126, 740), 'Soft blocks are tasks too, but only used', F['small'], DIM); tw(d, (1126, 776), 'when bombing one opens the way to something.', F['small'], DIM)
    return img

def sceneC3(t):
    img = Image.new('RGB', (W, H), BG); header(img, 'GOAP 3: the search', 'State = where P1 stands + which tasks are done. A* finds the cheapest path through those states.', '2', t); d = ImageDraw.Draw(img)
    kids = sorted([x for x in ev.TRACE if x[1] == 0], key=lambda x: x[3] + x[4])
    root = ev.TRACE[0]
    k0 = ease(seg(t, 1, 2))
    rx, ry = 260, 560
    d.rounded_rectangle([rx - 150, ry - 60, rx + 150, ry + 60], 16, fill=PANEL, outline=fade(AMBER, k0), width=3)
    tw(d, (rx, ry - 20), 'start', F['small'], fade(INK, k0), 'mm'); tw(d, (rx, ry + 18), f'g={root[3]}  h={root[4]}', F['mono'], fade(AMBER, k0), 'mm')
    NM = {0: 'kill', 1: 'kill', 2: 'kill', 31: 'panel', 32: 'item', 33: 'item', 34: 'item'}
    for i, x in enumerate(kids):
        k = ease(seg(t, 3 + i * .8, 3.8 + i * .8)); y = 230 + i * 100; tid = x[2]; kind, c, r = ev.TASKS[tid]
        d.line([(rx + 150, ry), (900, y + 40)], fill=fade((90, 100, 120), k), width=3)
        d.rounded_rectangle([900, y, 1500, y + 80], 14, fill=fade(PANEL, k), outline=fade(GREEN if i == 0 else (90, 100, 120), k), width=3 if i == 0 else 2)
        tw(d, (925, y + 22), f'{kind} ({c},{r})   from ({x[5]},{x[6]})', F['mono'], fade(INK, k), 'lm')
        tw(d, (925, y + 56), f'g={x[3]:>3}  h={x[4]}', F['mono'], fade(DIM, k), 'lm'); tw(d, (1480, y + 40), f'f = {x[3] + x[4]}', F['monob'], fade(GREEN if i == 0 else AMBER, k), 'rm')
    kk = ease(seg(t, 9.5, 10.5))
    tw(d, (1540, 250), 'g  frames spent so far', F['small'], fade(INK, kk), 'la'); tw(d, (1540, 290), '    (walking, from this map)', F['tiny'], fade(DIM, kk), 'la')
    tw(d, (1540, 350), 'h  estimate of frames left', F['small'], fade(INK, kk), 'la')
    tw(d, (1540, 420), 'f = g + h', F['h2'], fade(AMBER, kk), 'la'); tw(d, (1540, 475), 'A* expands the lowest f next.', F['small'], fade(INK, kk), 'la')
    tw(d, (1540, 515), 'These are the real first moves', F['tiny'], fade(DIM, kk), 'la'); tw(d, (1540, 540), 'from the 1-1 search.', F['tiny'], fade(DIM, kk), 'la')
    tw(d, (150, 940), 'Costs are walking frames on the current map. A soft block already bombed in the plan counts as floor.', F['small'], fade(INK, ease(seg(t, 11, 12.5))), 'la')
    return img

# ------------------------------------------------------------ D. example 1 (the plan and A*, slowed 2x)
def sceneD(t):
    img = ev.scene2(t / 2)
    d = ImageDraw.Draw(img); d.rectangle([0, 0, 1100, 148], fill=BG); header(img, 'Example 1: the plan for stage 1-1', 'Goal powerups+exit. The search is real: 795 nodes.', '3', t)
    return img

# ------------------------------------------------------------ E. example 2 (two goals, same board)
EXS, EXC = read_plan(REAL + '/planexit_000210.out'); PES, PEC = read_plan(REAL + '/planpe_000210.out')
def sceneE(t):
    img = ev.board(dim=0.5); header(img, 'Example 2: same board, different goal', 'The goal decides what counts as done, so it decides the plan.', '4', t); d = ImageDraw.Draw(img); ev.panel(d)
    def col(x0, title, S, C, color, a, nodes):
        k = ease(seg(t, a, a + 1))
        tw(d, (x0, 172), title, F['monob'], fade(color, k, PANEL)); tw(d, (x0, 210), f'{len(S)} steps · {sum(C)} frames · {nodes} nodes', F['tiny'], fade(DIM, k, PANEL))
        for j, s in enumerate(S):
            kk = ease(seg(t, a + 1 + j * .9, a + 1.6 + j * .9)); tw(d, (x0, 260 + j * 36), f'{j + 1}. {s[0]} ({s[1]},{s[2]})', F['monos'], fade(INK, kk, PANEL)); tw(d, (x0 + 335, 260 + j * 36), f'{C[j]}', F['monos'], fade(AMBER, kk, PANEL), 'ra')
    col(1126, 'exit', EXS, EXC, GREEN, 1.5, 39); col(1496, 'powerups+exit', PES, PEC, CYAN, 12, 795)
    # routes on the board
    P = ev.PCELL
    if t > 1.5: ev.line_cells(d, [P] + [(s[3], s[4]) for s in EXS], GREEN, 8, ease(seg(t, 2.5, 11)))
    if t > 12: ev.line_cells(d, [P] + [(s[3], s[4]) for s in PES], CYAN, 6, ease(seg(t, 13, 22)))
    k = ease(seg(t, 24, 25.5))
    tw(d, (1126, 620), 'powerups+exit also picks up the items,', F['small'], fade(INK, k, PANEL)); tw(d, (1126, 656), f'and costs {sum(PEC) - sum(EXC)} more frames: {sum(PEC)} vs {sum(EXC)}.', F['small'], fade(INK, k, PANEL))
    tw(d, (1126, 720), 'The bot runs powerups+exit.', F['small'], fade(AMBER, k, PANEL))
    tw(d, (1126, 790), 'Both plans use the same map, same tasks,', F['tiny'], fade(DIM, k, PANEL)); tw(d, (1126, 816), 'same search. Only the condition changed.', F['tiny'], fade(DIM, k, PANEL))
    return img

# ------------------------------------------------------------ F. example 3 (re-planning)
DEC = [('0', 'f001948.ppm', 'planpe_000000.out', 'clear the way to item 5,8: bomb at (7,10), cover (8,9)'),
       ('210', 'f002139.ppm', 'planpe_000210.out', 'kill 5,10: bomb at (6,10), cover (4,8)'),
       ('449', 'f002378.ppm', 'planpe_000449.out', 'clear the way to item 5,8: bomb at (4,8), cover (6,12)')]
THUMBS = [ppm4(f, 1).resize((384, 336), Image.NEAREST) for _, f, _, _ in DEC]
PLANS3 = [read_plan(REAL + '/' + p) for _, _, p, _ in DEC]
def sceneF(t):
    img = Image.new('RGB', (W, H), BG); header(img, 'Example 3: it plans again after every move', 'Enemies move, blocks break. Only the first step is played, then the plan is rebuilt.', '5', t); d = ImageDraw.Draw(img)
    for i, (fr, pic, pf, do) in enumerate(DEC):
        a = 2 + i * 9; k = ease(seg(t, a, a + 1.2)); x0 = 60 + i * 620
        if k <= 0: continue
        S, C = PLANS3[i]
        d.rounded_rectangle([x0, 165, x0 + 580, 1040], 16, fill=PANEL)
        img.paste(Image.blend(Image.new('RGB', (384, 336), PANEL), THUMBS[i], k), (x0 + 98, 185)); d = ImageDraw.Draw(img)
        tw(d, (x0 + 20, 540), f'stage frame {fr}', F['h2'], fade(AMBER, k, PANEL)); tw(d, (x0 + 560, 548), f'{sum(C)} f', F['h2'], fade(INK, k, PANEL), 'ra')
        for j, s in enumerate(S[:5]):
            kk = ease(seg(t, a + 1.5 + j * .5, a + 2 + j * .5)); colr = GREEN if j == 0 else INK
            tw(d, (x0 + 20, 600 + j * 36), f'{j + 1}. {s[0]} ({s[1]},{s[2]})', F['mono'], fade(colr, kk, PANEL)); tw(d, (x0 + 560, 600 + j * 36), f'{C[j]}', F['mono'], fade(AMBER, kk, PANEL), 'ra')
        tw(d, (x0 + 20, 790), f'+ {len(S) - 5} more steps', F['tiny'], fade(DIM, k, PANEL))
        kd = ease(seg(t, a + 5, a + 6))
        tw(d, (x0 + 20, 850), 'then it plays:', F['tiny'], fade(DIM, kd, PANEL))
        words = do.split(); lines, cur = [], ''
        for w_ in words:
            if len(cur) + len(w_) > 40: lines.append(cur); cur = ''
            cur += w_ + ' '
        lines.append(cur)
        for n, s in enumerate(lines): tw(d, (x0 + 20, 880 + n * 32), s, F['mono'], fade(GREEN, kd, PANEL))
    k = ease(seg(t, 30, 31.5)); tw(d, (W // 2, 1058), 'The plan was 2540, then 2370, then 2340 frames: it follows the world, it does not stick to a script.', F['small'], fade(INK, k), 'mm')
    return img

# ------------------------------------------------------------ G. the oracle card, then the real footage
def sceneG(t):
    img = Image.new('RGB', (W, H), BG); header(img, 'From a task to button presses', 'Real decision at stage frame 449: "clear the way to item 5,8"', '6', t); d = ImageDraw.Draw(img)
    # live game -> copies -> results
    d.rounded_rectangle([80, 400, 480, 640], 18, fill=PANEL, outline=GREEN, width=3); tw(d, (280, 435), 'the live game', F['h2'], INK, 'mm'); tw(d, (280, 480), 'frame 449', F['small'], DIM, 'mm')
    img.paste(ppm4('f002378.ppm', 1).resize((140, 122)), (210, 520)); d = ImageDraw.Draw(img)
    cands = [('opt 1', 'bomb at (4,8), cover (4,6)', 'P1 dies at frame 335', RED), ('opt 2', 'bomb at (4,8), cover (6,12)', 'lives, 202 frames', GREEN)]
    for i, (n, mv, res, col) in enumerate(cands):
        a = 2 + i * 4; k = ease(seg(t, a, a + 1)); y = 330 + i * 250
        d.line([(480, 520), (700, y + 80)], fill=fade((90, 100, 120), k), width=3)
        d.rounded_rectangle([700, y, 1180, y + 160], 18, fill=fade(PANEL, k), outline=fade((90, 100, 120), k), width=2)
        tw(d, (725, y + 25), 'a COPY of the game', F['tiny'], fade(DIM, k), 'la'); tw(d, (725, y + 62), f'{n}: {mv}', F['mono'], fade(INK, k), 'la')
        kr = ease(seg(t, a + 2, a + 3)); d.line([(1180, y + 80), (1320, y + 80)], fill=fade(col, kr), width=4)
        d.rounded_rectangle([1320, y + 20, 1840, y + 140], 18, fill=fade(PANEL, kr), outline=fade(col, kr), width=4); tw(d, (1580, y + 80), res, F['h2'], fade(col, kr), 'mm')
    k = ease(seg(t, 11, 12.5)); tw(d, (W // 2, 1000), 'The copy runs the move to the end. The live game is never at risk.', F['body'], fade(INK, k), 'mm')
    return img
def sceneH(t):
    img = Image.new('RGB', (W, H), BG); d = ImageDraw.Draw(img)
    tw(d, (W // 2, 160), 'What it adds up to', F['h1'], fade(INK, ease(seg(t, .3, 1.5))), 'mm')
    items = [('1-1', 'cleared in 4,168 frames (about 70 s)'), ('40 stages', 'one run, 178,770 frames (49:40), 0 deaths'), ('11,816', 'futures simulated over the run (9,305 ended in a death: none were played)')]
    for i, (a, b) in enumerate(items):
        k = ease(seg(t, 2 + i * 2.5, 3 + i * 2.5)); y = 330 + i * 150
        tw(d, (560, y), a, F['big'] if i < 2 else F['h1'], fade(AMBER, k), 'rm'); tw(d, (600, y), b, F['body'], fade(INK, k), 'lm')
    k = ease(seg(t, 10, 11.5)); tw(d, (W // 2, 880), 'read RAM  →  goals (A*)  →  candidate moves  →  simulate on copies  →  play the safe one  →  repeat', F['body'], fade(CYAN, k), 'mm')
    return img

PARTS1 = [(8, sceneA), (DUR_B, sceneB), (14, sceneC1), (14, sceneC2), (13, sceneC3), (44, sceneD), (28, sceneE), (36, sceneF), (14, sceneG)]
PARTS2 = [(15, sceneH)]

def render(path, parts):
    p = subprocess.Popen(['ffmpeg', '-y', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{W}x{H}', '-r', str(FPS), '-i', '-',
                          '-c:v', 'libx264', '-crf', '18', '-pix_fmt', 'yuv420p', path], stdin=subprocess.PIPE)
    for dur, fn in parts:
        for i in range(int(dur * FPS)): p.stdin.write(np.asarray(fn(i / FPS), dtype=np.uint8).tobytes())
        print('scene', fn.__name__, dur, flush=True)
    p.stdin.close(); p.wait()

if __name__ == '__main__':
    only = sys.argv[1:]
    p1, p2 = OUT + '/_ov1.mp4', OUT + '/_ov2.mp4'
    if not only or 'p1' in only: render(p1, PARTS1)
    if not only or 'p2' in only: render(p2, PARTS2)
    if not only or 'cat' in only:
        sub = OUT + '/_ov_ex3.mp4'
        subprocess.run(['ffmpeg', '-y', '-v', 'error', '-i', OUT + '/ex3_lookahead.mp4', '-vf', 'fps=30,scale=1920:1080', '-c:v', 'libx264', '-crf', '18', '-pix_fmt', 'yuv420p', sub], check=True)
        lst = OUT + '/_ov.txt'; open(lst, 'w').write(''.join(f"file '{x}'\n" for x in (p1, sub, p2)))
        subprocess.run(['ffmpeg', '-y', '-v', 'error', '-f', 'concat', '-safe', '0', '-i', lst, '-c', 'copy', OUT + '/overview.mp4'], check=True)
        print('wrote overview.mp4')
