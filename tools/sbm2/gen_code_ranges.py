"""Writes port/assets/code_ranges.hpp: which parts of the ROM are code, by the same tracing as disasm.py.

Usage: gen_code_ranges.py baserom.sfc tools/sbm2/hints.txt port/assets/code_ranges.hpp [coverage.cdl ...]
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from trace import Rom, Tracer, vector_entries, load_hints, cdl_entries

HEAD = """// Where the original's code is (from the disassembly): not an asset, so not extracted.
// Written by tools/sbm2/gen_code_ranges.py.
#pragma once
#include <cstdint>

namespace assets {
struct CodeRange { uint32_t from, to; };
constexpr CodeRange kCode[] = {
"""


def main(rom_path, hints, out, *cdls):
    rom = Rom(rom_path)
    t = Tracer(rom)
    entries = [e for *_, e in vector_entries(rom)]
    extra, t.noret = load_hints(hints)
    for path in cdls:
        cdl = open(path, 'rb').read()
        t.cdl = cdl if t.cdl is None else bytes(a | b for a, b in zip(t.cdl, cdl))
    if t.cdl:
        extra += cdl_entries(rom, t.cdl)
    t.run(entries + extra)
    ranges = []
    for off in sorted(t.owner):
        if ranges and ranges[-1][1] == off:
            ranges[-1][1] = off + 1
        else:
            ranges.append([off, off + 1])
    items = [f'{{0x{0xC00000 + a:06X}, 0x{0xC00000 + b:06X}}},' for a, b in ranges]
    with open(out, 'w') as f:
        f.write(HEAD)
        for i in range(0, len(items), 4):
            f.write('    ' + ' '.join(items[i:i + 4]) + '\n')
        f.write('};\n}  // namespace assets\n')


if __name__ == '__main__':
    main(*sys.argv[1:])
