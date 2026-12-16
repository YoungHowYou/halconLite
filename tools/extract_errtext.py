#!/usr/bin/env python3
"""Extract the two-language error text table from the shipped halcon.dll.

HErrText and HErrorMessage read a table the shipped build keeps at rva 0x3FC7240:
3578 entries of {u32 lang; u32 code; char* text}, ordered so that each code
appears twice, German first and English second. The texts are UTF-8, which is why
HErrorMessage transcodes them before handing them to the caller.

That table is not the one T_get_error_text uses -- the code-2 text differs between
them, and only this one carries German -- so it is extracted separately rather
than derived from baseline/error_text.txt.

    python tools/extract_errtext.py [--check]

Writes baseline/errtext_table.txt as tab separated `lang<TAB>code<TAB>text` with
\n, \r, \t and \\ escaped. --check compares the file against the image and exits
non-zero on any difference.
"""
import io
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMAGE = os.path.join(ROOT, 'bin', 'halcon.dll')
OUT = os.path.join(ROOT, 'baseline', 'errtext_table.txt')

BASE_RVA = 0x3FC7240
COUNT = 0xDFA
IMAGE_BASE = 0x180000000


def sections(data):
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    nsec = struct.unpack_from('<H', data, pe + 6)[0]
    optsz = struct.unpack_from('<H', data, pe + 20)[0]
    opt = pe + 24
    out = []
    for i in range(nsec):
        _, vsize, vaddr, rawsize, rawptr = struct.unpack_from('<8sIIII', data,
                                                             opt + optsz + i * 40)
        out.append((vaddr, vsize, rawptr, rawsize))
    return out


def rva_to_offset(sects, rva):
    for vaddr, vsize, rawptr, rawsize in sects:
        if vaddr <= rva < vaddr + max(vsize, rawsize):
            return rawptr + (rva - vaddr)
    return None


def escape(text):
    out = []
    for ch in text:
        if ch == '\\':
            out.append('\\\\')
        elif ch == '\n':
            out.append('\\n')
        elif ch == '\r':
            out.append('\\r')
        elif ch == '\t':
            out.append('\\t')
        else:
            out.append(ch)
    return ''.join(out)


def extract():
    data = open(IMAGE, 'rb').read()
    sects = sections(data)
    table = rva_to_offset(sects, BASE_RVA)
    if table is None:
        raise SystemExit('table rva not mapped')
    rows = []
    for i in range(COUNT):
        off = table + i * 0x10
        lang, code, ptr = struct.unpack_from('<IIQ', data, off)
        text = ''
        if ptr:
            po = rva_to_offset(sects, ptr - IMAGE_BASE)
            if po is None:
                raise SystemExit('text pointer not mapped at index %d' % i)
            end = data.find(b'\0', po, po + 512)
            if end < 0:
                raise SystemExit('unterminated text at index %d' % i)
            text = data[po:end].decode('utf-8')
        if lang not in (0, 1):
            raise SystemExit('unexpected language %d at index %d' % (lang, i))
        rows.append((lang, code, text))
    return rows


def render(rows):
    lines = [
        '# error text table of the shipped runtime, as HErrText reads it',
        '# source: bin/halcon.dll, rva 0x3FC7240, %d entries' % len(rows),
        '# layout: u32 lang (0 English, 1 German), u32 code, char* utf8 text',
        '# columns: lang<TAB>code<TAB>text',
    ]
    for lang, code, text in rows:
        lines.append('%d\t%d\t%s' % (lang, code, escape(text)))
    return '\n'.join(lines) + '\n'


def main():
    rows = extract()
    body = render(rows)
    if '--check' in sys.argv:
        current = io.open(OUT, encoding='utf-8').read()
        if current != body:
            print('baseline/errtext_table.txt does not match the image')
            return 1
        print('errtext table matches the image (%d entries)' % len(rows))
        return 0
    io.open(OUT, 'w', encoding='utf-8', newline='\n').write(body)
    print('wrote %s (%d entries)' % (OUT, len(rows)))
    return 0


if __name__ == '__main__':
    sys.exit(main())