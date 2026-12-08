#!/usr/bin/env python3
"""Explainer clips for the agent video, from the real game and the real agent.

Everything on screen comes from a real run of stage 1-1 (planner/agent.cpp,
goal "powerups+exit"): the game's own frames (build/port/play), the world view
the agent read (wv_*.txt), the plan and A* expansions from build/planner/plan
(SBM2_PLAN_TRACE / SBM2_PLAN_STEPS), the look-ahead from the agent's overlay
file, and the finished run's video for the time-lapse.

  ex1_worldview.mp4   a real frame, its raw tile codes, classes, and the world view text
  ex2_goap.mp4        the real plan and the real A* search (795 nodes, 2370 frames)
  ex3_lookahead.mp4   the overlay renderer's footage of the real decision, captioned
  ex4_run.mp4         time-lapse of the real run, stage by stage, then the ending

Assets (build/video/explainer/real/), made like this:
  scenario run:  SBM2_AGWORLD=0 SBM2_AGVERBOSE=1 SBM2_OVERLAY=ov11.txt SBM2_AGCACHE= bot/scenario.py run agent_1-1 -j 1
                 -> build/scen_agent_1-1_*/ (wv_000210.txt, run.inputs)
  frame:         play baserom.sfc -r run.inputs -t build/lib/stage_10.inputs -s 212 -o real -n 220
  plan:          SBM2_PLAN_TRACE=1 SBM2_PLAN_STEPS=1 build/planner/plan wv_000210.txt powerups+exit > plan210.out 2> plan210.err
  look-ahead:    play ... -O ov11.txt -V real_lookahead_1-1.mp4 -F 2330 -T 2900 -k 1
Usage: tools/explainer_video.py [1 2 3 4]   (needs PIL, numpy, ffmpeg)
"""
import glob, os, subprocess, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont

W, H, FPS = 1920, 1080, 30
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'build/video/explainer'); REAL = OUT + '/real'

FD = '/usr/share/fonts/truetype/dejavu/'
def fnt(sz, bold=False, mono=False):
    return ImageFont.truetype(FD + ('DejaVuSansMono' if mono else 'DejaVuSans') + ('-Bold' if bold else '') + '.ttf', sz)
F = dict(h1=fnt(54, True), h2=fnt(34, True), body=fnt(30), small=fnt(24), tiny=fnt(19), mono=fnt(22, mono=True),
         monob=fnt(26, True, True), monos=fnt(17, mono=True), cell=fnt(20, True, True), cellh=fnt(19, mono=True), big=fnt(96, True))
BG = (13, 16, 22); PANEL = (22, 27, 36); INK = (232, 236, 244); DIM = (130, 140, 160)
CYAN = (70, 200, 255); RED = (255, 90, 90); GREEN = (90, 230, 140); AMBER = (255, 190, 70); GOLD = (240, 200, 60)

# ---- the real world view (the agent's snapshot at decision frame 210) ----
WVTXT = open(REAL + '/wv_000210.txt').read().split('\n')
def section(name):
    i = WVTXT.index(name); out = []
    for ln in WVTXT[i + 1:]:
        if ln in ('map', 'under', 'raw', 'rawunder'): break
        if ln.strip(): out.append(ln)
    return out
MAP = [list(r) for r in section('map')]; RAW = [r.split() for r in section('raw')]
ROWS, COLS = len(MAP), len(MAP[0])
HEAD = [ln for ln in WVTXT[:WVTXT.index('map')]]
def kv(line):
    return dict(p.split('=', 1) for p in line.split()[1:] if '=' in p)
PLAYER = [kv(l) for l in HEAD if l.startswith('player')][0]
ENEMIES = [(int(kv(l)['x']), int(kv(l)['y']), kv(l)['type']) for l in HEAD if l.startswith('enemy')]
ORG = [int(v) for v in [l for l in HEAD if l.startswith('origin')][0].split()[1:3]]
def cell_of(x, y): return ((x + ORG[0]) // 16, (y + ORG[1]) // 16)
PCELL = cell_of(int(PLAYER['x']), int(PLAYER['y']))
GATE = tuple(int(v) for v in [l for l in HEAD if l.startswith('gate')][0].split()[1:3])
PANELC = tuple(int(v) for v in [l for l in HEAD if l.startswith('panel')][0].split()[1:3])

# ---- the real game frame, 4x, and where cells fall on it (calibrated on the frame: x = 64c - 30, y = 64r) ----
PPM = REAL + '/f002139.ppm'
GAME = Image.open(PPM).convert('RGB').resize((1024, 896), Image.NEAREST)
GX, GY = 40, 150
def cell_xy(c, r): return GX + 64 * c - 30, GY + 64 * r
def cell_ctr(c, r): x, y = cell_xy(c, r); return x + 32, y + 32

CLS = {'#': None, '.': None, 'n': None, 'i': None, '%': (255, 170, 60, 95), '^': (90, 140, 255, 110), 'g': (60, 160, 255, 150),
       'P': (255, 220, 60, 130), 'm': (200, 100, 255, 110), 'b': (255, 255, 255, 80)}
def ease(t): t = max(0., min(1., t)); return t * t * (3 - 2 * t)
def seg(t, a, b): return max(0., min(1., (t - a) / (b - a))) if b > a else float(t >= a)
def mix(a, b, k): return tuple(int(a[i] + (b[i] - a[i]) * k) for i in range(3))
def fade(c, k, bg=BG): return mix(bg, c, max(0., min(1., k)))
def tw(d, xy, s, f, fill=INK, anchor='la'): d.text(xy, s, font=f, fill=fill, anchor=anchor)

def board(dim=1.0):
    """the real frame on the canvas (dim<1 darkens it)"""
    img = Image.new('RGB', (W, H), BG)
    g = GAME if dim >= 1 else Image.blend(Image.new('RGB', GAME.size, BG), GAME, dim)
    img.paste(g, (GX, GY)); return img

def overlay_cells(img, mode, a=1.0, rows=1.0):
    """mode hex | char | tint over the board (RGBA layer, alpha scaled by a)"""
    ov = Image.new('RGBA', (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(ov)
    for r in range(ROWS):
        if r >= rows * ROWS: break
        for c in range(COLS):
            x, y = cell_xy(c, r)
            if x < GX - 10 or x + 64 > GX + 1030: continue
            ch = MAP[r][c]
            if mode == 'hex':
                d.rectangle([x + 1, y + 1, x + 62, y + 62], fill=(8, 12, 20, int(190 * a)), outline=(90, 200, 140, int(150 * a)))
                d.text((x + 32, y + 32), RAW[r][c], font=F['cellh'], fill=(150, 255, 190, int(255 * a)), anchor='mm')
            elif mode == 'char':
                d.rectangle([x + 1, y + 1, x + 62, y + 62], fill=(8, 12, 20, int(170 * a)), outline=(120, 170, 255, int(120 * a)))
                d.text((x + 32, y + 32), ch, font=F['cell'], fill=((130, 180, 255) if ch != '.' else (95, 105, 130)) + (int(255 * a),), anchor='mm')
            else:
                col = CLS.get(ch)
                if col: d.rectangle([x + 1, y + 1, x + 62, y + 62], fill=col[:3] + (int(col[3] * a),), outline=col[:3] + (int(230 * a),))
                elif ch == '#': d.rectangle([x + 1, y + 1, x + 62, y + 62], fill=(20, 24, 40, int(70 * a)))
                else: d.rectangle([x + 1, y + 1, x + 62, y + 62], outline=(255, 255, 255, int(40 * a)))
    return Image.alpha_composite(img.convert('RGBA'), ov).convert('RGB')

def frame_head(img, title, sub, step, t):
    d = ImageDraw.Draw(img)
    tw(d, (40, 30), step, F['h2'], AMBER); tw(d, (92, 22), title, F['h1'], fade(INK, ease(seg(t, 0, .6))))
    tw(d, (42, 96), sub, F['body'], fade(DIM, ease(seg(t, .3, .9)))); return d

def panel(d, x0=1100, y0=150, x1=1880, y1=1046): d.rounded_rectangle([x0, y0, x1, y1], 18, fill=PANEL)

def label(d, xy, s, col=INK, f=None, bg=(0, 0, 0)):
    f = f or F['tiny']; bb = d.textbbox(xy, s, font=f, anchor='mm')
    d.rounded_rectangle([bb[0] - 8, bb[1] - 5, bb[2] + 8, bb[3] + 5], 8, fill=bg, outline=col, width=2); d.text(xy, s, font=f, fill=col, anchor='mm')

def caption(d, s, t, a, b, y=1062):
    k = ease(seg(t, a, a + .5)) * (1 - ease(seg(t, b - .4, b)))
    if k > .01: tw(d, (W // 2, y), s, F['small'], fade(INK, k), 'mm')

def write(name, secs, fn):
    p = subprocess.Popen(['ffmpeg', '-y', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{W}x{H}', '-r', str(FPS), '-i', '-',
                          '-c:v', 'libx264', '-crf', '17', '-pix_fmt', 'yuv420p', os.path.join(OUT, name)], stdin=subprocess.PIPE)
    for i in range(int(secs * FPS)): p.stdin.write(np.asarray(fn(i / FPS), dtype=np.uint8).tobytes())
    p.stdin.close(); p.wait(); print('wrote', name, secs, 's')

# =============================================================  1. the world view
SNAP = HEAD[:7] + [HEAD[7][:46] + ' ...'] + [l[:50] + ' ...' for l in HEAD[8:12]] + [l for l in HEAD[12:14]] + ['map'] + [''.join(r) for r in MAP[:5]] + ['...']
def scene1(t):
    img = board()
    k_hex, k_chr, k_tnt = seg(t, 3.0, 6.0), seg(t, 6.5, 8.0), seg(t, 9.5, 11.0)
    if t >= 3.0 and k_chr < 1: img = overlay_cells(img, 'hex', 1 - ease(k_chr), rows=k_hex)
    if k_chr > 0 and k_tnt < 1: img = overlay_cells(img, 'char', ease(k_chr) * (1 - ease(k_tnt)))
    if k_tnt > 0: img = overlay_cells(img, 'tint', ease(k_tnt))
    d = frame_head(img, 'Reading the game', 'Every frame the agent turns RAM into a plain-text world view', '1', t)
    panel(d)
    heads = [(0, 'a real frame · stage 1-1'), (3.0, 'RAM: one tile code per cell ($C2 = soft block)'), (6.5, 'a class per cell, one character'), (9.5, 'plus the objects: this is the world view')]
    tw(d, (1126, 172), [h for a, h in heads if t >= a][-1], F['small'], AMBER)
    n = int(max(0, t - 9.8) * 160); y = 225; used = 0
    for ln in SNAP:
        if used >= n: break
        s = ln[:max(0, n - used)]; used += len(ln) + 1
        col = (150, 215, 170) if not ln.startswith(('map', '#', '...')) else (120, 170, 255)
        tw(d, (1126, y), s[:52], F['monos'], col); y += 27
    if t > 12.5:
        ka = ease(seg(t, 12.5, 13.3)); d = ImageDraw.Draw(img)
        x, y = cell_ctr(*PCELL); label(d, (x, y + 52), f'player  x={PLAYER["x"]} y={PLAYER["y"]}', fade(INK, ka), F['tiny'], (6, 8, 14))
        for (ex, ey, ty) in ENEMIES:
            if ty == 'C0': continue
            x, y = cell_ctr(*cell_of(ex, ey)); label(d, (x, y - 44), f'enemy {ty}', fade(INK, ka), F['tiny'], (6, 8, 14))
        x, y = cell_ctr(*GATE); label(d, (x, y - 44), 'exit (closed)', fade(INK, ka), F['tiny'], (6, 8, 14))
        x, y = cell_ctr(*PANELC); label(d, (x, y - 44), 'panel', fade(INK, ka), F['tiny'], (6, 8, 14))
    d = ImageDraw.Draw(img)
    caption(d, 'No pixels, no stage names: the same text format in all 40 stages.', t, 12.5, 16)
    return img

# =============================================================  2. GOAP (the real plan and A* trace)
def parse_plan():
    T, S, C, X = {}, [], {}, []
    for ln in open(REAL + '/plan210.out'):
        p = ln.split()
        if not p: continue
        if p[0] == 'T': T[int(p[1])] = (p[2], int(p[3]), int(p[4]))
        elif p[0] == 'S': S.append((p[2], int(p[3]), int(p[4]), int(p[5]), int(p[6])))
        elif p[0] == 'C': C[int(p[1])] = int(p[2])
    for ln in open(REAL + '/plan210.err'):
        p = ln.split()
        if p and p[0] == 'X': X.append(tuple(int(v) for v in p[1:]))   # id parent task g h standC standR
    return T, S, C, X
TASKS, STEPS, COSTS, TRACE = parse_plan()
TOTAL = sum(COSTS.values()); NNODES = len(TRACE)
NODE = {x[0]: x for x in TRACE}
def chain(nid):
    out = []
    while nid in NODE and NODE[nid][2] >= 0:
        out.append(NODE[nid]); nid = NODE[nid][1]
    return out[::-1]
def stand_path(ch): return [PCELL] + [(n[5], n[6]) for n in ch]
def line_cells(d, pts, col, w, upto=1.0):
    P = [cell_ctr(*c) for c in pts]; n = upto * (len(P) - 1); out = P[:int(n) + 1]
    if int(n) < len(P) - 1:
        a, b = P[int(n)], P[int(n) + 1]; f = n - int(n); out.append((a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f))
    if len(out) > 1: d.line(out, fill=col, width=w, joint='curve')
    return out[-1]

def scene2(t):
    img = board(dim=0.55)
    frame_head(img, 'Deciding what to do: GOAP', 'A goal is a condition. A* finds the cheapest order of tasks that makes it true.', '2', t)
    d = ImageDraw.Draw(img); panel(d)
    tw(d, (1126, 172), 'GOAL', F['tiny'], DIM)
    d.rounded_rectangle([1126, 200, 1500, 252], 12, fill=(30, 60, 40), outline=GREEN, width=3); tw(d, (1313, 226), 'powerups + exit', F['monob'], GREEN, 'mm')
    tw(d, (1126, 275), f'TASKS  ({len(TASKS)} from the map)', F['tiny'], DIM)
    key = [(i, v) for i, v in TASKS.items() if v[0] != 'soft']
    nsoft = sum(1 for v in TASKS.values() if v[0] == 'soft')
    for j, (i, (kind, c, r)) in enumerate(key):
        a = 1.6 + j * .35; kk = ease(seg(t, a, a + .3))
        if kk <= 0: continue
        x, y = cell_ctr(c, r)
        d.ellipse([x - 14, y - 14, x + 14, y + 14], outline=AMBER, width=4)
        tw(d, (1126 + (j // 4) * 250, 305 + (j % 4) * 28), f'{kind:5} ({c},{r})', F['mono'], fade(INK, kk, PANEL))
    tw(d, (1126, 425), f'+ {nsoft} soft blocks: bombed only when that helps', F['tiny'], DIM)
    n = int(ease(seg(t, 5, 15)) * NNODES) if t < 15 else NNODES
    if 4.5 <= t < 15.3:
        tw(d, (1126, 470), f'A* SEARCH   (real: {NNODES} nodes)', F['small'], AMBER)
        px0, py0, pw, ph = 1170, 520, 680, 250
        d.rectangle([px0, py0, px0 + pw, py0 + ph], outline=(60, 68, 86), width=2)
        for yy in (400, 1000, 1500, 2000, 2370):
            y = py0 + ph - ph * (yy - 300) / 2200; d.line([px0, y, px0 + pw, y], fill=(40, 46, 60)); tw(d, (px0 - 8, y), str(yy), F['monos'], DIM, 'rm')
        for i, x in enumerate(TRACE[:max(n, 1)]):
            px, py = px0 + pw * i / NNODES, py0 + ph - ph * ((x[3] + x[4]) - 300) / 2200
            d.ellipse([px - 2, py - 2, px + 2, py + 2], fill=CYAN)
        tw(d, (px0, py0 + ph + 8), 'nodes expanded →', F['tiny'], DIM); tw(d, (px0 + pw, py0 + ph + 8), 'f = frames so far + estimate to go', F['tiny'], DIM, 'ra')
        cur = TRACE[max(n, 1) - 1]
        tw(d, (1126, 820), f'expanded {n:>3}/{NNODES}   f = {cur[3]}+{cur[4]} = {cur[3] + cur[4]}', F['mono'], INK)
        ch = chain(cur[0])
        if ch: line_cells(d, stand_path(ch), (255, 255, 255), 5)
        tw(d, (1126, 860), ' > '.join(f'{TASKS[x[2]][0]}{TASKS[x[2]][1]},{TASKS[x[2]][2]}' for x in ch[:5]) or 'start', F['monos'], DIM)
    if t >= 15.3:
        tw(d, (1126, 470), f'CHEAPEST PLAN   {TOTAL} frames  (about {TOTAL / 60:.0f} s)', F['small'], GREEN)
        u = ease(seg(t, 15.5, 20))
        pts = [PCELL] + [(s[3], s[4]) for s in STEPS]
        line_cells(d, pts, GREEN, 7, u)
        for j, s in enumerate(STEPS):
            a = 15.8 + j * .5; kk = ease(seg(t, a, a + .3)); x, y = cell_ctr(s[3], s[4])
            if kk > 0:
                d.ellipse([x - 16, y - 16, x + 16, y + 16], fill=GREEN); tw(d, (x, y), str(j + 1), F['small'], (8, 12, 8), 'mm')
                tw(d, (1126, 520 + j * 40), f'{j + 1}.  {s[0]:5} ({s[1]},{s[2]})', F['mono'], fade(INK, kk, PANEL))
                tw(d, (1640, 520 + j * 40), f'{COSTS[j]:>4} f', F['mono'], fade(AMBER, kk, PANEL), 'ra')
        tw(d, (1126, 880), 'Cost = walking frames on this map; a block already', F['tiny'], DIM); tw(d, (1126, 906), 'bombed in the plan counts as floor.', F['tiny'], DIM)
        tw(d, (1126, 960), 'The plan says WHAT and WHERE. Not which button.', F['small'], AMBER)
    d = ImageDraw.Draw(img)
    caption(d, 'Tasks: kill an enemy · bomb a soft block · toggle a panel · pick up an item · enter the gate', t, 2.2, 5.5)
    return img

# =============================================================  3 / 4: ffmpeg on the real footage
FONT = FD + 'DejaVuSans-Bold.ttf'
def dt(text, t0, t1, y, size=34, col='white', x='(w-text_w)/2'):
    text = text.replace(':', '\\:').replace("'", '')
    return (f"drawtext=fontfile={FONT}:text='{text}':fontcolor={col}:fontsize={size}:x={x}:y={y}:box=1:boxcolor=black@0.65:boxborderw=14:"
            f"enable='between(t,{t0},{t1})'")
def run(cmd): subprocess.run(cmd, check=True)

def clip3():
    src = OUT + '/real_lookahead_1-1.mp4'
    vf = ','.join(['setpts=PTS/0.6',
        dt('Decision at frame 449: 4 moves are played out ahead on copies of the game', 0.2, 2.2, 1000, 30),
        dt('One future dies at frame 335 (red cross): bomb at (4,8), cover (4,6)', 2.2, 5.2, 1000, 30, 'red'),
        dt('Three live. It plays one that lives: cover (6,12)', 5.2, 9.0, 1000, 30, 'cyan')])
    run(['ffmpeg', '-y', '-v', 'error', '-i', src, '-vf', vf, '-r', '60', '-c:v', 'libx264', '-crf', '17', '-pix_fmt', 'yuv420p', OUT + '/ex3_lookahead.mp4']); print('wrote ex3_lookahead.mp4')

def clip4():
    rl = [l.split() for l in open(ROOT + '/build/video/render11_ending.txt') if l.startswith('frame') and 'stage' in l]
    frames = [int(x[1]) for x in rl]; stages = [int(x[3], 16) for x in rl]
    firsts = {w: min(f for f, s in zip(frames, stages) if s >> 4 == w) for w in (1, 2, 3, 4, 5)}
    parts = []; SRC = 6.4; SPEED = 8
    for f, s in zip(frames, stages):
        w = s >> 4
        if w == 6: continue
        name = f'{w}-{(s & 15) + 1}'; t0 = (f - firsts[w]) / 60 + 12; el = (f - frames[0]) / 60
        part = f'{OUT}/_p_{name}.mp4'
        vf = (f"scale=1920:1080:flags=lanczos,setpts=PTS/{SPEED},fps=30," + dt(f'STAGE {name}', 0, 9, 880, 64, 'yellow', '1130') + ',' +
              dt(f'run time {int(el // 60)}m{int(el % 60):02d}s   deaths 0   {SPEED}x', 0, 9, 975, 30, 'white', '1130'))
        run(['ffmpeg', '-y', '-v', 'error', '-ss', f'{t0:.2f}', '-t', str(SRC), '-i', f'{OUT}/../game11_world{w}_small.mp4', '-an', '-vf', vf,
             '-c:v', 'libx264', '-crf', '20', '-pix_fmt', 'yuv420p', part]); parts.append(part)
    end = f'{OUT}/_p_end.mp4'
    run(['ffmpeg', '-y', '-v', 'error', '-ss', '12', '-t', '123', '-i', f'{OUT}/../game11_ending.mp4', '-an', '-vf',
         'scale=1920:1080,setpts=PTS/3,fps=30,' + dt('THE ENDING', 0, 41, 880, 64, 'yellow', '1130'), '-c:v', 'libx264', '-crf', '20', '-pix_fmt', 'yuv420p', end]); parts.append(end)
    lst = f'{OUT}/_parts.txt'; open(lst, 'w').write(''.join(f"file '{p}'\n" for p in parts))
    run(['ffmpeg', '-y', '-v', 'error', '-f', 'concat', '-safe', '0', '-i', lst, '-c', 'copy', OUT + '/ex4_run.mp4']); print('wrote ex4_run.mp4')

if __name__ == '__main__':
    which = sys.argv[1:] or ['1', '2', '3', '4']
    if '1' in which: write('ex1_worldview.mp4', 16, scene1)
    if '2' in which: write('ex2_goap.mp4', 22, scene2)
    if '3' in which: clip3()
    if '4' in which: clip4()
