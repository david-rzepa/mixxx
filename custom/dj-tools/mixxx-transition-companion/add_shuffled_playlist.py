#!/usr/bin/env python3
"""Add a validated M3U8 playlist to a Mixxx database while Mixxx is closed."""
import argparse, datetime, os, sqlite3, subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('database',type=Path);p.add_argument('playlist',type=Path);p.add_argument('--test',action='store_true');p.add_argument('--name',default='Unassigned — Shuffled Discovery');args=p.parse_args()
if not args.test and subprocess.run(['pgrep','-x','mixxx'],stdout=subprocess.DEVNULL).returncode==0:
 raise SystemExit('Close Mixxx before editing its database.')
paths=args.playlist.read_text(encoding='utf-8-sig').splitlines();paths=[line for line in paths if line and not line.startswith('#')]
if not paths or len(paths)!=len(set(paths)): raise SystemExit('Empty playlist or duplicate paths')
name=args.name
conn=sqlite3.connect(args.database,timeout=10);conn.execute('PRAGMA busy_timeout=10000')
try:
 if conn.execute('PRAGMA quick_check').fetchone()[0]!='ok':raise RuntimeError('Database integrity check failed')
 if not args.test:
  stamp=datetime.datetime.now().strftime('%Y%m%d-%H%M%S');backup=args.database.with_name('mixxxdb.before-shuffled-playlist-'+stamp+'.sqlite')
  with sqlite3.connect(backup) as dest:conn.backup(dest)
  print('Backup:',backup)
 with conn:
  if conn.execute('SELECT 1 FROM Playlists WHERE name=?',(name,)).fetchone(): raise RuntimeError('A playlist with this name already exists')
  conn.execute('CREATE TEMP TABLE import_paths (position INTEGER PRIMARY KEY, location TEXT UNIQUE NOT NULL)')
  conn.executemany('INSERT INTO import_paths(position,location) VALUES (?,?)',enumerate(paths,1))
  count=conn.execute('''SELECT count(*) FROM import_paths p JOIN track_locations t ON t.location=p.location JOIN library l ON l.location=t.id WHERE coalesce(l.mixxx_deleted,0)=0''').fetchone()[0]
  if count!=len(paths):raise RuntimeError(f'{len(paths)-count} playlist paths are missing or ambiguous in Mixxx library')
  pos=conn.execute('SELECT coalesce(max(position),0)+1 FROM Playlists').fetchone()[0]
  cur=conn.execute('INSERT INTO Playlists(name,position,hidden,date_created,date_modified) VALUES(?,?,0,CURRENT_TIMESTAMP,CURRENT_TIMESTAMP)',(name,pos));pid=cur.lastrowid
  conn.execute('''INSERT INTO PlaylistTracks(playlist_id,track_id,position,pl_datetime_added)
    SELECT ?,l.id,p.position,CURRENT_TIMESTAMP FROM import_paths p JOIN track_locations t ON t.location=p.location JOIN library l ON l.location=t.id WHERE coalesce(l.mixxx_deleted,0)=0 ORDER BY p.position''',(pid,))
  result=conn.execute('SELECT count(*),min(position),max(position),count(DISTINCT track_id) FROM PlaylistTracks WHERE playlist_id=?',(pid,)).fetchone()
  if result!=(len(paths),1,len(paths),len(paths)):raise RuntimeError(f'Playlist verification failed: {result}')
  print('Created:',name,'tracks:',result[0],'playlist id:',pid)
finally:conn.close()
