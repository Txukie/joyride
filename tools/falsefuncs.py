#!/usr/bin/env python3
"""Functions pcrecomp found where there is no code: the jump tables of a
`switch`, which MSVC puts in the code section right after the function
that jumps through them.

    python3 tools/falsefuncs.py <generated dir> <module.exe|.dll>...

A program with no relocation table gives pcrecomp no list of which words are
addresses, so it takes words that look like them; one that happens to point
into a jump table makes pcrecomp decode the table as instructions (GTA2's
0x44FEE4, the 379 cases of a switch at 0x44DCBC: 0x450041 "calls"
0xE8D1017A). Those bodies are garbage, and one did not compile.

Each table is found from the jump that uses it (`jmp dword ptr [reg*4 +
table]`) and runs while its words point into the code. A generated function
that starts inside one has its body replaced by a call to
joyride_false_function(va), which says so if anything ever runs it (nothing
should: no real code jumps into a table). Prints what it replaced.
"""
import os
import re
import struct
import sys

import pefile

JMP_TABLE = re.compile(rb'\xff\x24[\x85\x8d\x95\x9d\xad\xb5\xbd](....)', re.S)   # jmp [reg*4 + disp32]
FUNC = re.compile(r'^(?:static )?void sub_([0-9A-F]{8})\(void\) \{\n', re.M)


def tables(path):
    """[start, end) of every jump table in the module's code"""
    pe = pefile.PE(path, fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image()
    spans = []
    for s in pe.sections:
        if not s.Characteristics & 0x20000000:                      # IMAGE_SCN_MEM_EXECUTE
            continue
        lo = base + s.VirtualAddress
        hi = lo + s.Misc_VirtualSize

        def word(va):
            return struct.unpack_from('<I', img, va - base)[0] if va + 4 <= hi else 0
        seen = set()
        for m in JMP_TABLE.finditer(img, s.VirtualAddress, s.VirtualAddress + s.Misc_VirtualSize):
            t = struct.unpack('<I', m.group(1))[0]
            if not lo <= t < hi or t in seen:
                continue
            seen.add(t)
            e = t
            while lo <= word(e) < hi:
                e += 4
            if e > t:
                spans.append((t, e))
    return spans


def stub(va):
    return (f'void sub_{va:08X}(void) {{\n'
            f'    /* joyride (tools/falsefuncs.py): not code, the bytes of a jump table */\n'
            f'    extern void joyride_false_function(uint32_t va);\n'
            f'    joyride_false_function(0x{va:08X}u);\n'
            f'}}\n')


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    gen, modules = argv[1], argv[2:]
    spans = sorted(sp for m in modules for sp in tables(m))
    starts = [t for t, _ in spans]
    import bisect

    def in_table(va):
        i = bisect.bisect_right(starts, va) - 1
        return i >= 0 and spans[i][0] <= va < spans[i][1] or any(t <= va < e for t, e in spans[max(0, i - 8):i])
    replaced = []
    for name in sorted(os.listdir(gen)):
        if not name.endswith('.c') or 'dispatch' in name:
            continue
        path = os.path.join(gen, name)
        with open(path) as f:
            text = f.read()
        out, pos, changed = [], 0, False
        for m in FUNC.finditer(text):
            va = int(m.group(1), 16)
            if not in_table(va):
                continue
            end = text.index('\n}\n', m.end()) + 3                  # a body ends with a } in column 0
            out.append(text[pos:m.start()])
            out.append(stub(va))
            pos, changed = end, True
            replaced.append(va)
        if changed:
            out.append(text[pos:])
            with open(path, 'w') as f:
                f.write(''.join(out))
    print(f'falsefuncs: {len(spans)} jump tables, {len(replaced)} functions decoded from one replaced'
          + (': ' + ' '.join(f'{v:08X}' for v in replaced) if replaced else ''))


if __name__ == '__main__':
    main(sys.argv)
