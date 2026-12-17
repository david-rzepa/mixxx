"""Discovery queue and durable ratings, separate from Mixxx's live database."""
from pathlib import Path
import re, sqlite3

class Discovery:
 def __init__(self, mixxx, state_path=None):
  self.mixxx=mixxx
  state_path=Path(state_path or Path.home()/'.local/share/mixxx-transition-companion/discovery.sqlite')
  state_path.parent.mkdir(parents=True,exist_ok=True)
  self.state=sqlite3.connect(state_path)
  self.state.execute('''CREATE TABLE IF NOT EXISTS decisions (
   track_id INTEGER PRIMARY KEY, location TEXT NOT NULL, rating INTEGER,
   skipped INTEGER NOT NULL DEFAULT 0, updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
   CHECK (rating IS NULL OR rating BETWEEN 1 AND 5))''')
  self.state.commit()
 def next_track(self):
  handled={r[0] for r in self.state.execute('SELECT track_id FROM decisions')}
  for row in self.mixxx.execute('''SELECT l.id,l.artist,l.title,l.duration,l.samplerate,t.location
   FROM crate_tracks ct JOIN crates c ON c.id=ct.crate_id
   JOIN library l ON l.id=ct.track_id JOIN track_locations t ON t.id=l.location
   WHERE lower(trim(c.name))='unassigned' AND coalesce(l.mixxx_deleted,0)=0
   ORDER BY l.id'''):
   if row['id'] not in handled:return row
  return None
 def cue_time(self, row):
  duration=float(row['duration'] or 0);rate=int(row['samplerate'] or 0)
  if duration<=0:return 0.0,'Start'
  middle=duration/2
  if rate>0:
   choices=[]
   for cue in self.mixxx.execute('SELECT position,label FROM cues WHERE track_id=? AND type=1 AND position>=0',(row['id'],)):
    label=(cue['label'] or '').strip(); m=re.fullmatch(r'energy\s*([5-8])',label,re.I)
    if not m and not re.search(r'chorus|drop|hook',label,re.I):continue
    seconds=cue['position']/(2*rate)
    if 0<=seconds<duration:choices.append((abs(seconds-middle),seconds,label))
   if choices:
    _,seconds,label=min(choices);return seconds,label
  return middle,'Middle'
 def decide(self,row,rating=None):
  if rating is not None and rating not in range(1,6):raise ValueError('Rating must be 1–5')
  with self.state:
   self.state.execute('''INSERT INTO decisions(track_id,location,rating,skipped,updated_at)
    VALUES(?,?,?,?,CURRENT_TIMESTAMP) ON CONFLICT(track_id) DO UPDATE SET
    location=excluded.location,rating=excluded.rating,skipped=excluded.skipped,updated_at=CURRENT_TIMESTAMP''',
    (row['id'],row['location'],rating,int(rating is None)))
 def close(self):self.state.close()
