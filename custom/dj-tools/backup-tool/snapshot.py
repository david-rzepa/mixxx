#!/usr/bin/env python3
"""Snapshot saved Mixxx configuration and database; run after Mixxx exits for latest settings."""
from pathlib import Path
import lzma, shutil, sqlite3, tempfile, xml.etree.ElementTree as ET

home = Path.home()
root = Path(__file__).absolute().parent
mixxx = home / '.mixxx'
out = root / 'mixxx'
out.mkdir(exist_ok=True)
for name in ('mixxx.cfg', 'effects.xml', 'soundconfig.xml', 'samplers.xml', 'sandbox.cfg'):
    src = mixxx / name
    if src.exists(): shutil.copy2(src, out / name)
for name in ('controllers', 'effects', 'broadcast_profiles'):
    src = mixxx / name
    dest = out / name
    if dest.exists(): shutil.rmtree(dest)
    if src.exists(): shutil.copytree(src, dest, ignore=shutil.ignore_patterns('*.bak', '*.before-*'))
# Do not upload streaming credentials even to a private repository.
for p in (out / 'broadcast_profiles').glob('*.xml'):
    tree = ET.parse(p)
    for node in tree.iter():
        if any(x in node.tag.lower() for x in ('password', 'secret', 'token', 'apikey', 'api_key')):
            node.text = ''
    tree.write(p, encoding='utf-8', xml_declaration=True)
for name in ('dj-three-beat-delay.lv2', 'dj-master-limiter.lv2'):
    src = home / '.lv2' / name
    dest = root / 'lv2' / name
    if dest.exists(): shutil.rmtree(dest)
    if src.exists(): shutil.copytree(src, dest, ignore=shutil.ignore_patterns('*.bak'))
with tempfile.TemporaryDirectory() as td:
    snap = Path(td) / 'mixxxdb.sqlite'
    with sqlite3.connect(f'file:{mixxx / "mixxxdb.sqlite"}?mode=ro', uri=True) as source, sqlite3.connect(snap) as dest:
        source.backup(dest)
        if dest.execute('PRAGMA quick_check').fetchone()[0] != 'ok': raise RuntimeError('Database integrity check failed')
    with snap.open('rb') as src, lzma.open(out / 'mixxxdb.sqlite.xz', 'wb', preset=6) as dst:
        shutil.copyfileobj(src, dst)
print('Snapshot complete; broadcast credentials excluded.')
