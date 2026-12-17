"""Read-only Mixxx crate matching and direction-aware Camelot transitions."""
from pathlib import Path
import sqlite3

# Mixxx ChromaticKey id order C..B major, then C..B minor; source: keyutils.cpp.
CAMELOT_ORDER = (16, 6, 20, 10, 24, 14, 4, 18, 8, 22, 12, 2, 9, 23, 13, 3, 17, 7, 21, 11, 1, 15, 5, 19)

def camelot(key_id):
    if not isinstance(key_id, int) or not 1 <= key_id <= 24:
        return None
    order = CAMELOT_ORDER[key_id - 1]
    return ((order + 1) // 2, 'A' if order % 2 else 'B')

def key_label(key_id):
    key = camelot(key_id)
    return f'{key[0]}{key[1]}' if key else '—'

def transition(source, target):
    a, b = camelot(source), camelot(target)
    if not a or not b: return 'Key unavailable · unknown key'
    difference = (b[0] - a[0]) % 12
    if a[1] == b[1]:
        return {0:'Singing together · same key',
                1:'Lift the energy · up a fifth',
                11:'Go deeper · down a fifth',
                9:'Raise the energy · up a minor third',
                7:'Dramatic lift · up a semitone',
                2:'Hands in the air · up a whole tone'}.get(difference, 'Explore · other key change')
    if difference == 0:
        return 'Change the mood · relative major' if a[1] == 'A' else 'Change the mood · relative minor'
    if (a[1] == 'A' and difference == 3) or (a[1] == 'B' and difference == 9):
        return 'Brighten the mood · parallel major' if a[1] == 'A' else 'Darken the mood · parallel minor'
    if difference == 1: return 'Smooth contrast · relative-key dominant (+1)'
    if difference == 11: return 'Smooth contrast · relative-key subdominant (−1)'
    return 'Explore · other key change'

def connect(path=None):
    db = Path(path or Path.home()/'.mixxx/mixxxdb.sqlite').resolve()
    connection = sqlite3.connect(db.as_uri() + '?mode=ro', uri=True, timeout=3)
    connection.row_factory = sqlite3.Row
    return connection

def search_tracks(db, text, limit=100):
    terms = text.strip().split()
    if not terms: return []
    where = ' AND '.join("(coalesce(l.artist,'') || ' ' || coalesce(l.title,'') || ' ' || coalesce(t.filename,'')) LIKE ? ESCAPE '\\'" for _ in terms)
    args=['%' + term.replace('\\','\\\\').replace('%','\\%').replace('_','\\_') + '%' for term in terms]
    return db.execute(f'''SELECT l.id, l.artist, l.title, l.key_id, l.bpm, t.location,
        (SELECT count(*) FROM crate_tracks c WHERE c.track_id=l.id) AS crate_count
        FROM library l JOIN track_locations t ON t.id=l.location
        WHERE coalesce(l.mixxx_deleted,0)=0 AND {where}
        ORDER BY crate_count DESC, l.artist COLLATE NOCASE, l.title COLLATE NOCASE LIMIT ?''', (*args,limit)).fetchall()

def crate_matches(db, track_id, crate_buddies=True, include_unassigned=False):
    crate_filter = "1" if include_unassigned else "lower(trim(c.name)) <> 'unassigned'"
    crates = db.execute(f'''SELECT c.id,c.name FROM crates c JOIN crate_tracks ct ON ct.crate_id=c.id
        WHERE ct.track_id=? AND {crate_filter}
        ORDER BY c.name COLLATE NOCASE''',(track_id,)).fetchall()
    restriction = 'AND shared.id IS NOT NULL' if crate_buddies else ''
    tracks = db.execute(f'''WITH shared AS (
        SELECT candidate.track_id AS id, group_concat(DISTINCT c.name) AS crates
        FROM crate_tracks ref JOIN crates c ON c.id=ref.crate_id
        JOIN crate_tracks candidate ON candidate.crate_id=ref.crate_id
        WHERE ref.track_id=? AND {crate_filter}
        GROUP BY candidate.track_id
    )
    SELECT l.id,l.artist,l.title,l.key_id,l.bpm,t.location,shared.crates
    FROM library l JOIN track_locations t ON t.id=l.location
    LEFT JOIN shared ON shared.id=l.id
    WHERE l.id<>? AND coalesce(l.mixxx_deleted,0)=0 {restriction}
    ORDER BY l.artist COLLATE NOCASE,l.title COLLATE NOCASE''',(track_id,track_id)).fetchall()
    return crates, tracks
