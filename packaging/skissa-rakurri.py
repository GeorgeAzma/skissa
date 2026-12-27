#!/usr/bin/env python3
#
#  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
#
#  SPDX-License-Identifier: GPL-3.0-or-later
#
"""
Makes the bundle a new Skissa comes with from Rakurri's whole brush set (CC-BY-SA): the brushes Skissa shows
(curateBrushes in libs/ui/KisSettingsTransfer.cpp) with the tips and patterns they use. A profile that has the whole
set keeps it: installed bundles are copied into a profile only where it has none of that name.

    python packaging/skissa-rakurri.py <the whole Rakurri_Brush_Set_V2.1.bundle> <folder of the bundles shipped>
"""
import os
import re
import struct
import sys
import zipfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))


def texts(png):
    """All text in a preset's PNG."""
    i, found = 8, b''
    while i < len(png):
        size = struct.unpack('>I', png[i:i + 4])[0]
        kind, body = png[i + 4:i + 8], png[i + 8:i + 8 + size]
        i += 12 + size
        if kind == b'zTXt':
            found += zlib.decompress(body.split(b'\0', 1)[1][1:])
        elif kind == b'tEXt':
            found += body
        elif kind == b'iTXt':
            rest = body.split(b'\0', 1)[1]
            text = rest[2:].split(b'\0', 2)[2]
            found += zlib.decompress(text) if rest[0] else text
    return found


def decoded(text):
    try:
        return text.decode('utf-8')
    except UnicodeDecodeError:
        return text.decode('latin-1')


def main():
    whole, out = sys.argv[1:3]
    with open(os.path.join(HERE, '..', 'libs', 'ui', 'KisSettingsTransfer.cpp'), encoding='utf-8') as f:
        wanted = set(re.findall(r'\{"(r[a-z]{2}\) [^"]+)", "', f.read()))
    with zipfile.ZipFile(whole) as z:
        names = z.namelist()
        used = {}
        for name in names:
            if name.startswith('paintoppresets/'):
                text = texts(z.read(name))
                preset = re.search(rb'<Preset[^>]*\sname="([^"]*)"', text)
                shown = (decoded(preset.group(1)) if preset else os.path.basename(name)).replace('_', ' ')
                if shown in wanted:
                    wanted.remove(shown)
                    used[name] = text
        if wanted:
            sys.exit('not in the bundle: ' + ', '.join(sorted(wanted)))
        said = b''.join(used.values())
        keep = set(used)
        for name in names:
            if name.split('/')[0] in ('brushes', 'patterns') and any(os.path.basename(name).encode(code, 'ignore') in said for code in ('utf-8', 'latin-1')):
                keep.add(name)
        manifest = z.read('META-INF/manifest.xml').decode('utf-8')

        def entry(match):
            path = re.search(r'full-path="([^"]*)"', match.group(0)).group(1)
            path = path.replace('&amp;', '&').replace('&apos;', "'").replace('&quot;', '"')
            return match.group(0) if path == '/' or path in keep else ''

        # an entry is one tag, or one holding the tags the resource is in
        manifest = re.sub(r'\s*<manifest:file-entry(?:[^>]*/>|[^>]*[^/]>.*?</manifest:file-entry>)', entry, manifest, flags=re.S)
        meta = z.read('meta.xml').decode('utf-8').replace('<dc:description>', '<dc:description>A selection of the set, shipped with Skissa. ')
        with zipfile.ZipFile(os.path.join(out, 'Rakurri_Brush_Set_V2.1.bundle'), 'w', zipfile.ZIP_DEFLATED) as made:
            for name in names:
                if name == 'mimetype':
                    made.writestr(name, z.read(name), zipfile.ZIP_STORED)
                elif name == 'META-INF/manifest.xml':
                    made.writestr(name, manifest)
                elif name == 'meta.xml':
                    made.writestr(name, meta)
                elif name == 'preview.png' or name in keep:
                    made.writestr(name, z.read(name))
    print(len(used), 'brushes,', len(keep) - len(used), 'tips and patterns')


if __name__ == '__main__':
    main()
