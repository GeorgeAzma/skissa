#!/usr/bin/env python3
#
#  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
#
#  SPDX-License-Identifier: GPL-3.0-or-later
#
"""
Publishes a release of Skissa: version, build, zip, tag, push, GitHub release. Releases update themselves
(KisSkissaUpdater), so a published release reaches everyone the next time they open Skissa.

    python packaging/skissa-release.py --build CMD --install <prefix> --toolchain <llvm-mingw> --out <folder>
                                       [--version 0.3.1] [--notes-file notes.md] [--no-publish]

The version is the next patch after packaging/skissa-version.txt's unless given; it is committed alone. --build is
a shell command that builds and installs this checkout into --install. Without --notes-file, the notes list the
fork's own commits since the last release. --no-publish stops after the zip (nothing committed, tagged or pushed).
"""

import argparse
import hashlib
import json
import os
import subprocess
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.normpath(os.path.join(HERE, '..'))
VERSION_FILE = os.path.join(HERE, 'skissa-version.txt')
# the files a release and the one before it share, as "<sha256> <path>": KisSkissaUpdater takes them from the install
KEPT = 'skissa-kept.txt'
# how many releases back get a download of only what changed since
CHANGES_FROM = 3
REMOTE = 'skissa'
BRANCH = 'main'
REPO = 'GeorgeAzma/skissa'
# read by KisSkissaUpdater through releases/latest/download/, which GitHub doesn't limit as it does its API
MANIFEST = 'skissa-latest.json'


def git(*args):
    result = subprocess.run(['git'] + list(args), cwd=SOURCE, capture_output=True, text=True, encoding='utf-8', errors='replace')
    if result.returncode:
        sys.exit('git %s failed:\n%s%s' % (' '.join(args), result.stdout, result.stderr))
    return result.stdout.strip()


def run(command, what):
    print('%s: %s' % (what, command if isinstance(command, str) else ' '.join(command)), flush=True)
    if subprocess.run(command, cwd=SOURCE, shell=isinstance(command, str)).returncode:
        sys.exit('%s failed' % what)


def current_version():
    with open(VERSION_FILE) as text:
        return text.read().strip()


def default_notes(since):
    """The fork's own commits since the last release (Krita's arrive through merges)"""
    subjects = git('log', '--first-parent', '--no-merges', '--format=%s', '%s..HEAD' % since).splitlines() if since else []
    subjects = [s for s in subjects if not s.startswith('Skissa ')]
    return ''.join('- %s\n' % s for s in reversed(subjects)) or 'Fixes.\n'


def sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as data:
        for block in iter(lambda: data.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def hashes(folder):
    """Every file in a release's folder, by its path there, with its sha256"""
    paths = [os.path.join(root, name) for root, _, names in os.walk(folder) for name in names]
    with ThreadPoolExecutor() as pool:
        return dict(zip((os.path.relpath(path, folder).replace(os.sep, '/') for path in paths), pool.map(sha256, paths)))


def write_changes(version, out):
    """For each of the last releases still in out, a zip of what this one changes"""
    name = 'Skissa-%s-windows-x64' % version
    folder = os.path.join(out, name)
    now = hashes(folder)
    made = []
    tags = [t for t in git('tag', '--list', 'v0.*', '--sort=-version:refname').splitlines() if t != 'v' + version]
    for since in [t[1:] for t in tags[:CHANGES_FROM]]:
        old = os.path.join(out, 'Skissa-%s-windows-x64' % since)
        if not os.path.isdir(old):
            continue
        before = hashes(old)
        kept = [path for path, digest in now.items() if before.get(path) == digest]
        archive = os.path.join(out, 'Skissa-%s-changes-from-%s.zip' % (version, since))
        with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for path in sorted(set(now) - set(kept)):
                z.write(os.path.join(folder, path), name + '/' + path)
            z.writestr(name + '/' + KEPT, ''.join('%s %s\n' % (now[path], path) for path in sorted(kept)))
        print(archive, '%.1f MB' % (os.path.getsize(archive) / 1e6), flush=True)
        made.append(archive)
    return made


def write_manifest(archives, tag, out):
    """The release as GitHub's API describes it, only the parts the updater reads"""
    manifest = os.path.join(out, MANIFEST)
    with open(manifest, 'w', encoding='utf-8', newline='\n') as text:
        json.dump({'tag_name': tag, 'assets': [{
            'name': os.path.basename(archive),
            'browser_download_url': 'https://github.com/%s/releases/download/%s/%s' % (REPO, tag, os.path.basename(archive)),
            'size': os.path.getsize(archive),
            'digest': 'sha256:' + sha256(archive),
        } for archive in archives]}, text, indent=1)
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--build', required=True, help='a shell command that builds and installs this checkout')
    parser.add_argument('--install', required=True, help='the install prefix the build installs into')
    parser.add_argument('--toolchain', required=True, help='the llvm-mingw toolchain')
    parser.add_argument('--out', required=True, help='where the zip is made')
    parser.add_argument('--version')
    parser.add_argument('--notes-file')
    parser.add_argument('--no-publish', action='store_true')
    args = parser.parse_args()

    if git('rev-parse', '--abbrev-ref', 'HEAD') != BRANCH:
        sys.exit('releases are made from %s' % BRANCH)
    if git('status', '--porcelain', '--untracked-files=no'):
        sys.exit('commit or set aside the changes first: the release is built from what is committed')

    last = current_version()
    if args.version:
        version = args.version
    elif git('tag', '--list', 'v' + last):
        major, minor, patch = (int(n) for n in last.split('.'))
        version = '%d.%d.%d' % (major, minor, patch + 1)
    else:
        version = last  # not released yet
    tag = 'v' + version
    if git('tag', '--list', tag):
        sys.exit('%s is already released' % tag)
    previous = git('describe', '--tags', '--abbrev=0', '--match', 'v0.*', 'HEAD') if git('tag', '--list', 'v0.*') else None
    print('Skissa %s (last release %s)' % (version, previous or 'none'), flush=True)

    if version != last:
        with open(VERSION_FILE, 'w', newline='\n') as text:
            text.write(version + '\n')
        if not args.no_publish:
            git('add', VERSION_FILE)
            git('commit', '-m', 'Skissa %s' % version, '-m', 'Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>')

    try:
        run(args.build, 'build')
        run([sys.executable, os.path.join(HERE, 'windows', 'make-release.py'), '--install', args.install, '--toolchain', args.toolchain,
             '--version', version, '--tag', tag, '--out', args.out], 'zip')
    finally:
        if args.no_publish and version != last:
            with open(VERSION_FILE, 'w', newline='\n') as text:
                text.write(last + '\n')
    archive = os.path.join(args.out, 'Skissa-%s-windows-x64.zip' % version)
    archives = [archive] + write_changes(version, args.out)
    if args.no_publish:
        print('made', archive)
        return 0

    notes = os.path.join(args.out, 'notes-%s.md' % version)
    if args.notes_file:
        notes = args.notes_file
    else:
        with open(notes, 'w', encoding='utf-8', newline='\n') as text:
            text.write(default_notes(previous))
    git('tag', '-a', tag, '-m', 'Skissa %s' % version)
    run(['git', 'push', REMOTE, BRANCH], 'push')
    run(['git', 'push', REMOTE, tag], 'push tag')
    manifest = write_manifest(archives, tag, args.out)
    run(['gh', 'release', 'create', tag, *archives, manifest, '--repo', REPO, '--title', 'Skissa %s' % version, '--notes-file', notes], 'release')
    print('released', tag)
    return 0


if __name__ == '__main__':
    sys.exit(main())
