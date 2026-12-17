#!/usr/bin/env python3
import argparse
import datetime
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
HOME = Path.home()
LINKS = [
    (HOME / '.mixxx/controllers', ROOT / 'controllers'),
    (HOME / '.mixxx-custom/controllers', ROOT / 'controllers'),
    (HOME / '.lv2/dj-master-limiter.lv2', ROOT / 'lv2/dj-master-limiter.lv2'),
    (HOME / '.lv2/dj-three-beat-delay.lv2', ROOT / 'lv2/dj-three-beat-delay.lv2'),
    (HOME / 'mixxx-keyboard-discovery', ROOT / 'mixxx-keyboard-discovery'),
    (HOME / 'mixxx-transition-companion', ROOT / 'mixxx-transition-companion'),
    (HOME / 'mixxx-backup/snapshot.py', ROOT / 'backup-tool/snapshot.py'),
]
ARTIFACTS = [
    ('lv2/dj-master-limiter.lv2/limiter.so', 'build/lv2/dj-master-limiter.lv2/limiter.so'),
    ('lv2/dj-three-beat-delay.lv2/delay.so', 'build/lv2/dj-three-beat-delay.lv2/delay.so'),
    ('mixxx-keyboard-discovery/virtual-midi', 'build/mixxx-keyboard-discovery/virtual-midi'),
    ('mixxx-transition-companion/midi_bridge', 'build/mixxx-transition-companion/midi_bridge'),
]


def points_to(path, target):
    return path.is_symlink() and path.resolve() == target.resolve()


def check():
    good = True
    for path, target in LINKS:
        ok = points_to(path, target)
        print(f'{"OK" if ok else "NOT LINKED"}: {path}')
        good &= ok
    for link, target in ARTIFACTS:
        ok = points_to(ROOT / link, ROOT / target) and (ROOT / target).is_file()
        print(f'{"OK" if ok else "MISSING"}: {ROOT / link}')
        good &= ok
    return good


def validate(path, target):
    if points_to(path, target):
        return
    if path.is_symlink():
        raise RuntimeError(f'{path} points somewhere unexpected')
    if not path.exists():
        return
    if path.is_file():
        old = path.read_text().replace('Path(__file__).resolve().parent', 'Path(__file__).absolute().parent')
        if old != target.read_text():
            raise RuntimeError(f'{path} has changes not present in the checkout')
        return
    for source in target.iterdir():
        if not source.is_file() or source.is_symlink() or source.name == 'launch':
            continue
        if source.suffix not in {'.js', '.xml', '.c', '.py', '.ttl'} and not source.name.startswith('COPYING'):
            continue
        installed = path / source.name
        if not installed.is_file() or installed.read_bytes() != source.read_bytes():
            raise RuntimeError(f'{installed} differs from the checkout')
    for source in path.iterdir():
        if source.is_file() and source.suffix in {'.js', '.xml', '.c', '.py', '.ttl'} and not (target / source.name).exists():
            raise RuntimeError(f'{source} is not yet in the checkout')
    launch = path / 'launch'
    if launch.exists():
        expected = f'#!/bin/sh\nexec python {path}/app.py\n'
        if launch.read_text() not in {expected, (target / 'launch').read_text()}:
            raise RuntimeError(f'{launch} has local changes not present in the checkout')


def install():
    if subprocess.run(['pgrep', '-x', 'mixxx'], stdout=subprocess.DEVNULL).returncode == 0:
        raise RuntimeError('Close Mixxx before changing installed controller and plugin paths')
    for pattern in ('[p]ython.*mixxx-keyboard-discovery/app.py', '[p]ython.*mixxx-transition-companion/app.py',
                    '[m]ixxx-keyboard-discovery/virtual-midi', '[m]ixxx-transition-companion/midi_bridge'):
        if subprocess.run(['pgrep', '-f', pattern], stdout=subprocess.DEVNULL).returncode == 0:
            raise RuntimeError('Close the Mixxx companion apps and MIDI helpers before relinking them')
    for path, target in LINKS:
        validate(path, target)
    subprocess.run(['make', '-C', str(ROOT), '-j4'], check=True)
    for link, artifact in ARTIFACTS:
        old = HOME / ('.lv2/' + link.removeprefix('lv2/') if link.startswith('lv2/') else link)
        if old.is_file() and not old.is_symlink():
            shutil.copy2(old, ROOT / artifact)
        link_path = ROOT / link
        target = ROOT / artifact
        if not points_to(link_path, target):
            if link_path.exists() or link_path.is_symlink():
                raise RuntimeError(f'{link_path} already exists and is not the expected build link')
            link_path.symlink_to(os.path.relpath(target, link_path.parent))
    playlists = HOME / 'mixxx-transition-companion/playlists'
    target_playlists = ROOT / 'mixxx-transition-companion/playlists'
    if playlists.is_dir() and not points_to(HOME / 'mixxx-transition-companion', ROOT / 'mixxx-transition-companion'):
        if target_playlists.exists():
            raise RuntimeError(f'{target_playlists} already exists; refusing to overwrite playlists')
        shutil.copytree(playlists, target_playlists)
    backup = HOME / '.local/share/mixxx-custom-source-backups' / datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    backup.mkdir(parents=True)
    moved = []
    try:
        for index, (path, target) in enumerate(LINKS):
            if points_to(path, target):
                continue
            path.parent.mkdir(parents=True, exist_ok=True)
            saved = None
            if path.exists():
                saved = backup / f'{index}-{path.name}'
                path.rename(saved)
            moved.append((path, saved))
            path.symlink_to(target, target_is_directory=target.is_dir())
    except Exception:
        for path, saved in reversed(moved):
            if path.is_symlink():
                path.unlink()
            if saved is not None:
                saved.rename(path)
        raise
    print(f'Original installed files retained at {backup}')
    if not check():
        raise RuntimeError('The installed links did not verify')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    try:
        if args.check:
            sys.exit(0 if check() else 1)
        install()
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f'Error: {error}', file=sys.stderr)
        sys.exit(1)
