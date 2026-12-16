#!/usr/bin/env python3
"""Dump the Ghidra pseudocode held in an REA evidence bundle to per-function pages.

An REA evidence bundle is the durable form of everything the provider told us: it
keeps each observation with the target digest, the analysis profile digest, the
addresses and the operation name. The pseudocode itself lives in each record's
normalized_result, which is what this script turns back into readable pages that
sit next to the instruction-level archive under docs/decomp.

Usage:
    python tools/rea_pseudo_dump.py <bundle.json> <outdir> [--inspect]

Symbol names come from docs/decomp/halcon.dll/_index.tsv, which maps RVA to name,
so a page is filed under the same directory prefix and file name the assembly
archive uses and the two can be read side by side.
"""
import io
import json
import os
import sys

IMAGE_BASE = 0x180000000
INDEX = os.path.join('docs', 'decomp', 'halcon.dll', '_index.tsv')


def load_names():
    names = {}
    if not os.path.exists(INDEX):
        return names
    with io.open(INDEX, encoding='utf-8') as f:
        next(f, None)
        for line in f:
            parts = line.rstrip('\n').split('\t')
            if len(parts) >= 3:
                try:
                    names[int(parts[2], 16)] = parts[0]
                except ValueError:
                    pass
    return names


def as_int(value):
    if isinstance(value, int):
        return value
    if isinstance(value, str):
        try:
            return int(value, 16) if value.lower().startswith('0x') else int(value)
        except ValueError:
            return None
    return None


def pages_of(record):
    """Yield (address, pseudocode) for one record, honouring the shape each
    operation produces.

    A batch_decompile answers {items: [...]} where each item carries its own
    address, a status and the pseudocode; an item whose status is not ok holds an
    error object instead and must not be mistaken for decompiler output. The
    single-procedure operations answer the text directly.
    """
    result = record.get('normalized_result')
    parameters = record.get('parameters') or {}

    if record.get('operation') == 'batch_decompile':
        items = (result or {}).get('items') or []
        for item in items:
            if not isinstance(item, dict) or item.get('status') != 'ok':
                continue
            text = item.get('pseudocode')
            address = as_int(item.get('address'))
            if text and address is not None:
                yield address, text
        return

    if record.get('operation') not in ('procedure_pseudo_code',
                                       'analyze_function'):
        return
    text = pseudocode_of(result)
    for address in addresses_of(parameters):
        if text:
            yield address, text


def pseudocode_of(node):
    """Pull pseudocode text out of one decompile result, whatever its shape."""
    if isinstance(node, str):
        return node if node.strip() else None
    if isinstance(node, dict):
        for key in ('value', 'pseudocode', 'normalized_result', 'pseudo_code'):
            if key in node:
                found = pseudocode_of(node[key])
                if found:
                    return found
        for v in node.values():
            found = pseudocode_of(v)
            if found:
                return found
    if isinstance(node, list):
        parts = [pseudocode_of(x) for x in node]
        parts = [p for p in parts if p]
        return '\n'.join(parts) if parts else None
    return None


def addresses_of(parameters):
    out = []
    for key in ('procedure', 'address', 'addresses', 'procedures'):
        value = parameters.get(key)
        if isinstance(value, str):
            hit = as_int(value)
            if hit is not None:
                out.append(hit)
        elif isinstance(value, list):
            for item in value:
                hit = as_int(item)
                if hit is not None:
                    out.append(hit)
    return out


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    bundle_path, outdir = sys.argv[1], sys.argv[2]
    inspect_only = '--inspect' in sys.argv

    bundle = json.load(io.open(bundle_path, encoding='utf-8'))
    names = load_names()
    records = bundle.get('records', [])

    if inspect_only:
        for rec in records:
            pages = list(pages_of(rec))
            if not pages:
                print('%-24s %-22s %s  (no pseudocode)' % (
                    rec.get('operation'), '-', rec.get('evidence_id', '')[:19]))
                continue
            for address, text in pages:
                print('%-24s 0x%-12x %s  chars=%d' % (
                    rec.get('operation'), address,
                    rec.get('evidence_id', '')[:19], len(text)))
        return 0

    written = 0
    skipped = 0
    for rec in records:
        pages = list(pages_of(rec))
        if not pages:
            skipped += 1
            continue
        for addr, text in pages:
            rva = addr - IMAGE_BASE if addr >= IMAGE_BASE else addr
            name = names.get(rva) or '0x%X' % rva
            subdir = name[:2] if len(name) >= 2 else '__'
            target_dir = os.path.join(outdir, subdir)
            if not os.path.isdir(target_dir):
                os.makedirs(target_dir)
            path = os.path.join(target_dir, name + '.md')
            body = (
                '### `%s` -- Ghidra pseudocode\n\n'
                '| | |\n|---|---|\n'
                '| image | `%s` |\n'
                '| sha256 | `%s` |\n'
                '| RVA | `0x%X` |\n'
                '| operation | `%s` |\n'
                '| evidence | `%s` |\n'
                '| provider | `%s %s` |\n\n'
                'Decompiler output, not original source. The instruction level view of the same\n'
                'function lives beside it under docs/decomp/halcon.dll.\n\n'
                '```c\n%s\n```\n'
            ) % (
                name,
                (bundle.get('artifacts') or [{}])[0].get('name', 'halcon.dll'),
                ((bundle.get('artifacts') or [{}])[0].get('digest') or {}).get('sha256', ''),
                rva,
                rec.get('operation'),
                rec.get('evidence_id', ''),
                (rec.get('provider') or {}).get('name', ''),
                (rec.get('provider') or {}).get('version', ''),
                text.rstrip('\n'),
            )
            io.open(path, 'w', encoding='utf-8', newline='\n').write(body)
            written += 1
            print('wrote', path)

    print('pages %d, skipped records %d' % (written, skipped))
    return 0


if __name__ == '__main__':
    sys.exit(main())