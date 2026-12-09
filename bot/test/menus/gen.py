#!/usr/bin/env python3
"""Writes the hand-made menu input scripts (video frames, the format of bot/test/battle/*.txt) that
walk the converted menus of the scenes module, holding keys long enough for the auto-repeat
(first repeat after 36 frames, then every 8 / 32 frames), the waiting-for-the-repeat and the
nothing-held paths:

  menus1.txt  title -> BATTLE GAME -> SINGLE MATCH -> players -> rules -> stage select -> start
  menus2.txt  title -> the password screen: digits up/down/left/right with holds, a wrong code,
              then the code 1111

  menus3.txt  the intro left alone until its banner has played, then Start at the title
  menus4.txt  Start pressed while the banner zooms
  menus5.txt  Start while the title settles, then idle: the demo
  menus6.txt  the title's secret code (X every 8 frames), then the second menu row

usage: gen.py DIR   (writes DIR/menus1.txt .. menus6.txt)
"""
import sys

class Script:
    def __init__(self):
        self.out = [(0, '-')]
        self.t = 1000

    def press(self, btn, hold=5, gap=25):
        self.out.append((self.t, btn))
        self.out.append((self.t + hold, '-'))
        self.t += hold + gap

    def idle(self, frames):
        self.t += frames

    def write(self, path):
        with open(path, 'w') as f:
            for t, b in self.out:
                f.write('%d %s\n' % (t, b))
            f.write('%d end\n' % self.t)


def menus1():
    s = Script()
    s.press('start', 5, 295)             # title -> menu
    s.press('down', 60, 40)              # hold: the cursor repeats
    s.press('up', 60, 40)
    s.press('down', 5, 95)               # BATTLE GAME
    s.press('a', 10, 190)                # -> SINGLE / TAG
    s.press('down', 50, 30)              # list cursor, held
    s.press('up', 50, 30)
    s.press('a', 10, 190)                # -> players
    for row in range(3):
        s.press('down', 5, 15)
        s.press('right', 50, 15)         # hold: the repeat reaches the next value
        s.press('left', 5, 15)
        s.press('select', 5, 15)         # the next bomber nobody else has
    s.press('select', 40, 20)            # held
    s.press('up', 90, 20)
    s.press('a', 10, 190)                # -> rules
    s.idle(60)                           # nothing held: the idle path
    for row in range(4):
        s.press('right', 60, 12)         # holds and single presses on each row's value
        s.press('left', 100, 12)
        s.press('right', 5, 12)
        s.press('down', 5, 15)
    s.press('a', 10, 290)                # -> stage select
    s.press('right', 70, 20)
    s.press('left', 40, 20)
    s.press('right', 5, 12)
    s.idle(50)
    s.press('a', 10, 400)                # start
    s.idle(300)
    return s


def menus2():
    s = Script()
    s.press('start', 5, 295)
    s.press('down', 5, 95)
    s.press('down', 5, 95)               # the password row
    s.press('a', 10, 250)                # -> password screen
    s.press('up', 70, 20)                # hold: counts 0-9 with the repeat
    s.press('right', 50, 20)             # to the last digit and against the end
    s.press('down', 70, 20)              # hold down: wraps below 0
    s.press('left', 90, 20)              # back to the first, against the end
    s.idle(60)
    s.press('a', 10, 300)                # a wrong code
    s.idle(100)
    for _ in range(4):
        s.press('left', 5, 15)
    for i in range(4):
        s.press('up', 5, 15)             # 1111
        if i < 3:
            s.press('right', 5, 15)
    s.idle(30)
    s.press('a', 10, 400)                # the right code
    s.idle(300)
    return s


def menus3():
    """The whole intro with no input until the title: both scenes, the banner (mode 7 zoom), its fade."""
    s = Script()
    s.t = 2600
    s.press('start')
    s.idle(200)
    return s


def menus4():
    """Start pressed while the banner zooms (the skip path of the banner screen), then the title."""
    s = Script()
    s.t = 1500
    s.press('start')
    s.idle(400)
    return s


def menus5():
    """Start while the title settles (the title restarts), then no input at all: the title's idle
    timeout starts the demo."""
    s = Script()
    s.t = 1900
    s.press('start')
    s.idle(2600)
    return s


def menus6():
    """Start at once (the intro is skipped), then X pressed every 8 frames, 50 times: the title's secret
    code unlocks the extra stages (the sound plays); then Down, Start: the second row of the menu."""
    s = Script()
    s.t = 1000
    s.press('start')
    s.t = 1700
    for _ in range(50):
        s.press('x', hold=2, gap=6)
    s.idle(60)
    s.press('down')
    s.press('start')
    s.idle(300)
    return s


if __name__ == '__main__':
    d = sys.argv[1] if len(sys.argv) > 1 else '.'
    menus1().write(d + '/menus1.txt')
    menus2().write(d + '/menus2.txt')
    menus3().write(d + '/menus3.txt')
    menus4().write(d + '/menus4.txt')
    menus5().write(d + '/menus5.txt')
    menus6().write(d + '/menus6.txt')
