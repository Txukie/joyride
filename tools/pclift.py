#!/usr/bin/env python3
"""pcrecomp's translator, driven from here: what `python -m tools <pe>
--all -o <out>` does (pcrecomp/tools/lift/translator.py: analyse, find the
functions, generate the C), with more function starts given to it.

    python3 tools/pclift.py <module.exe|.dll> <out dir>

The starts it adds are the entries of tables of code pointers in the data
(eight or more in a row): C++ static initializers, vtables, callbacks. They
are functions; pcrecomp's data scan probes each candidate and turns down any
that reads like a NUL-terminated name, the string it would be pushing for
GetProcAddress. GTA2's static initializers open with `push imm32` and the
immediate's bytes are often printable: `68 60 23 5D 00` reads "h`#]\\0".
285 of them were left out and the C runtime's start-up called into nothing.
And function addresses the code itself holds as immediates (`push
offset fn`, `mov reg, offset fn`, `mov [mem], offset fn`): a function
passed as an argument (GTA2's qsort comparers, 0x0043AE70 and 0x00491D80,
pushed for qsort at 0x004D6925) is named nowhere else, and pcrecomp follows
calls and jumps, not arguments. Found by a linear sweep of the code, kept
where the address starts a function: just after a ret, a jmp or padding,
and decoding as code.

pcrecomp takes a seed as a function whatever its heuristics say. pcrecomp
itself is not changed.
"""
import os
import struct
import sys

import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
PCR = os.path.join(ROOT, 'external', 'pcrecomp')
sys.path.insert(0, os.path.join(PCR, 'tools', 'lift'))
import translator                                    # noqa: E402  (pcrecomp's; sets up its own paths)
from disasm32 import Disassembler                    # noqa: E402

RUN = 8                                              # code pointers in a row: a table
STOP = {'ret', 'jmp'}
NOT_CODE = {'arpl', 'bound', 'into', 'salc', 'sldt', 'str', 'lsl', 'lar', 'ud2', 'daa', 'das', 'aaa', 'aas',
            'hlt', 'in', 'out', 'insb', 'insd', 'outsb', 'outsd', 'cli', 'sti', 'les', 'lds'}


def table_seeds(path):
    """function starts named by tables of code pointers in the data sections"""
    pe = pefile.PE(path, fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image()
    code = [(base + s.VirtualAddress, base + s.VirtualAddress + s.Misc_VirtualSize)
            for s in pe.sections if s.Characteristics & 0x20000000]

    def in_code(v):
        return any(lo <= v < hi for lo, hi in code)
    md = Cs(CS_ARCH_X86, CS_MODE_32)

    def decodes(va):
        """a run of instructions reaching a ret or a jmp, none data-only"""
        off = va - base
        for n, ins in enumerate(md.disasm(img[off:off + 512], va)):
            if ins.mnemonic in NOT_CODE:
                return False
            if ins.mnemonic in STOP:
                return True
            if n > 200:
                return True
        return False
    seeds = set()
    for s in pe.sections:
        if s.Characteristics & 0x20000000:
            continue
        lo = s.VirtualAddress
        n = min(s.SizeOfRawData, s.Misc_VirtualSize) // 4
        words = struct.unpack_from(f'<{n}I', img, lo)
        k = 0
        while k < n:
            if not in_code(words[k]):
                k += 1
                continue
            j = k
            while j < n and (in_code(words[j]) or (words[j] == 0 and j + 1 < n and in_code(words[j + 1]))):
                j += 1                               # (an init table may hold a NULL)
            if j - k >= RUN:
                seeds.update(v for v in words[k:j] if v and decodes(v))
            k = j
    return seeds


def immediate_seeds(path):
    """function addresses the code holds as immediates, where a function starts"""
    pe = pefile.PE(path, fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image()
    code = [(base + s.VirtualAddress, base + s.VirtualAddress + s.Misc_VirtualSize)
            for s in pe.sections if s.Characteristics & 0x20000000]

    def in_code(v):
        return any(lo <= v < hi for lo, hi in code)
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.skipdata = True

    def starts_function(v):
        b = img[v - base - 1]
        if not (b in (0xC3, 0xCC, 0x90) or (v % 16 == 0 and b in (0xCC, 0x90, 0xC3, 0x00))
                or img[v - base - 3] == 0xC2):                    # ret, int3/nop padding, ret n
            return False
        off = v - base
        for n, ins in enumerate(md.disasm(img[off:off + 512], v)):
            if ins.mnemonic in NOT_CODE or ins.mnemonic == '.byte':
                return False
            if ins.mnemonic in STOP or n > 200:
                return True
        return False
    found = set()
    for lo, hi in code:
        for ins in md.disasm(img[lo - base:hi - base], lo):
            m = ins.mnemonic
            if m not in ('push', 'mov') or ins.size < 5:
                continue
            b = ins.bytes
            if m == 'push' and b[0] == 0x68:
                v = int.from_bytes(b[1:5], 'little')
            elif m == 'mov' and 0xB8 <= b[0] <= 0xBF:
                v = int.from_bytes(b[1:5], 'little')
            elif m == 'mov' and b[0] == 0xC7:                     # mov r/m32, imm32: the immediate is last
                v = int.from_bytes(b[-4:], 'little')
            else:
                continue
            if in_code(v) and v not in found and starts_function(v):
                found.add(v)
    return found


def main(argv):
    if len(argv) != 3:
        sys.exit(__doc__)
    path, out = argv[1], argv[2]
    info, pe_data, iat_map = translator.load_pe(path)
    seeds = [info.image_base + info.entry_point_rva]
    seeds += [info.image_base + e.rva for e in getattr(info, 'exports', []) if e.rva]
    extra = table_seeds(path)
    print(f'[joyride] {len(extra)} function starts from tables of code pointers')
    imm = immediate_seeds(path) - extra
    print(f'[joyride] {len(imm)} more from addresses the code holds as immediates')
    extra |= imm
    print('\n[*] Phase 2: Function discovery...')
    d = Disassembler(pe_data, info.image_base, info.sections)
    functions = d.find_functions(info.code_start, info.code_end, iat_map, seeds=seeds + sorted(extra))
    missed = [a for a in extra if a not in functions]
    print(f'[joyride] {len(extra) - len(missed)} of them are functions'
          + (f'; {len(missed)} not (labels in another body)' if missed else ''))
    print('\n[*] Phase 3: Code generation...')
    translator.generate_recomp_files(functions, iat_map, out, split_size=1000)
    print(f'\n[*] Complete! {len(functions)} functions recompiled')


if __name__ == '__main__':
    main(sys.argv)
