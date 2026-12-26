#
#  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
#
#  SPDX-License-Identifier: GPL-3.0-or-later
#
"""
Makes a resource bundle smaller without losing anything: presets saved by older Kritas carry copies of their brush
tips and patterns, and where the bundle holds the file of the md5 the copy names, Krita loads that one, so the copy goes.

    python slim_bundle.py <in.bundle> <out.bundle>
"""

import hashlib
import re
import struct
import sys
import zipfile
import zlib

RESOURCE = re.compile(rb'\s*<resource ([^>]*)>\s*(?:<!\[CDATA\[.*?\]\]>|[^<]*)\s*</resource>', re.DOTALL)
SIGNATURE = b'\x89PNG\r\n\x1a\n'


def chunks(png):
    at = len(SIGNATURE)
    while at + 12 <= len(png):
        length, = struct.unpack('>I', png[at:at + 4])
        yield png[at + 4:at + 8], png[at + 8:at + 8 + length]
        at += 12 + length


def slim_preset(png, held):
    """The preset without the resources whose files are in held (md5s), or as it was"""
    if not png.startswith(SIGNATURE):
        return png
    out = [SIGNATURE]
    changed = False
    for kind, data in chunks(png):
        if kind == b'zTXt' and data.startswith(b'preset\0\0'):
            text = zlib.decompress(data[8:])
            kept = 0

            def without(match):
                nonlocal kept
                named = re.search(rb'md5sum="(\w+)"', match.group(1))
                if named and named.group(1).decode() in held:
                    return b''
                kept += 1
                return match.group(0)

            slim = RESOURCE.sub(without, text)
            if slim != text:
                slim = re.sub(rb'embedded_resources="\d+"', b'embedded_resources="%d"' % kept, slim, count=1)
                data = data[:8] + zlib.compress(slim, 9)
                changed = True
        out += [struct.pack('>I', len(data)), kind, data, struct.pack('>I', zlib.crc32(kind + data))]
    return b''.join(out) if changed else png


def slim_bundle(source, target):
    with zipfile.ZipFile(source) as bundle:
        files = [(entry, bundle.read(entry)) for entry in bundle.infolist() if not entry.is_dir()]
    held = {hashlib.md5(data).hexdigest() for entry, data in files if entry.filename.split('/')[0] in ('brushes', 'patterns')}
    renamed = {}
    slimmed = []
    for entry, data in files:
        if entry.filename.endswith('.kpp'):
            slim = slim_preset(data, held)
            if slim != data:
                renamed[hashlib.md5(data).hexdigest().encode()] = hashlib.md5(slim).hexdigest().encode()
                data = slim
        slimmed.append((entry, data))
    with zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as bundle:
        for entry, data in slimmed:
            if entry.filename == 'META-INF/manifest.xml':
                # each file's md5, as it is now
                for before, after in renamed.items():
                    data = data.replace(before, after)
            # the mimetype stays first and uncompressed, which tells a bundle from any zip
            bundle.writestr(zipfile.ZipInfo(entry.filename, entry.date_time), data,
                            zipfile.ZIP_STORED if entry.filename == 'mimetype' else zipfile.ZIP_DEFLATED)
    return len(renamed)


if __name__ == '__main__':
    print(slim_bundle(sys.argv[1], sys.argv[2]), 'presets made smaller')
