#!/usr/bin/env python3
import os, sys, glob, subprocess, time
from pathlib import Path
from PySide6.QtCore import Qt, QTimer, QAbstractTableModel, QModelIndex, QMimeData, QUrl, Signal
from PySide6.QtNetwork import QUdpSocket, QHostAddress
from PySide6.QtWidgets import (QApplication, QComboBox, QHBoxLayout, QHeaderView, QLabel,
    QLineEdit, QMainWindow, QPushButton, QTableView, QAbstractItemView, QVBoxLayout, QWidget, QToolButton, QMenu, QWidgetAction, QCheckBox)
from transitions import connect, crate_matches, key_label, transition

class TransitionFilter(QToolButton):
 changed = Signal()
 def __init__(self):
  super().__init__(); self.options={}; self.selected=None
  self.setPopupMode(QToolButton.ToolButtonPopupMode.InstantPopup)
  self.menu=QMenu(self); self.setMenu(self.menu); self.update_text()
 def update_text(self):
  if self.selected is None: self.setText('All transitions ▾')
  elif not self.selected: self.setText('No transitions ▾')
  else: self.setText(f'{len(self.selected)} selected ▾')
 def set_options(self, names):
  self.menu.clear();self.options={}
  container=QWidget(self.menu);layout=QVBoxLayout(container);layout.setContentsMargins(8,8,8,8)
  controls=QHBoxLayout();all_button=QPushButton('Select all');none_button=QPushButton('Clear');controls.addWidget(all_button);controls.addWidget(none_button);layout.addLayout(controls)
  all_button.clicked.connect(lambda:self.set_all(True));none_button.clicked.connect(lambda:self.set_all(False))
  for name in names:
   box=QCheckBox(name);box.setChecked(self.selected is None or name in self.selected);box.toggled.connect(self.box_toggled);layout.addWidget(box);self.options[name]=box
  action=QWidgetAction(self.menu);action.setDefaultWidget(container);self.menu.addAction(action)
  self.update_text()
 def set_all(self, checked):
  self.selected=None if checked else set()
  for box in self.options.values():
   box.blockSignals(True);box.setChecked(checked);box.blockSignals(False)
  self.update_text();self.changed.emit()
 def box_toggled(self):
  current={name for name,box in self.options.items() if box.isChecked()}
  self.selected=None if len(current)==len(self.options) else current
  self.update_text();self.changed.emit()

class TrackModel(QAbstractTableModel):
 headers = ('Transition', 'Key', 'Artist', 'Title', 'Shared crates')
 def __init__(self):
  super().__init__(); self.all_rows=[]; self.visible=[]; self.column=2; self.reverse=False
 def rowCount(self, parent=QModelIndex()): return 0 if parent.isValid() else len(self.visible)
 def columnCount(self, parent=QModelIndex()): return 0 if parent.isValid() else len(self.headers)
 def headerData(self, section, orientation, role=Qt.ItemDataRole.DisplayRole):
  if role == Qt.ItemDataRole.DisplayRole and orientation == Qt.Orientation.Horizontal and section < len(self.headers): return self.headers[section]
  return None
 def data(self, index, role=Qt.ItemDataRole.DisplayRole):
  if not index.isValid(): return None
  row=self.visible[index.row()]
  if role == Qt.ItemDataRole.DisplayRole: return row[index.column()]
  if role == Qt.ItemDataRole.ToolTipRole: return row[5]
  return None
 def flags(self, index):
  flags=super().flags(index)
  return flags | Qt.ItemFlag.ItemIsDragEnabled if index.isValid() else flags
 def mimeTypes(self): return ['text/uri-list']
 def mimeData(self, indexes):
  mime=QMimeData()
  if indexes:
   path=self.visible[indexes[0].row()][5]
   if path and os.path.isabs(path): mime.setUrls([QUrl.fromLocalFile(path)])
  return mime
 def supportedDragActions(self): return Qt.DropAction.CopyAction
 def update_data(self, records, reference_key):
  self.all_rows=[]
  for r in records:
   fields=(transition(reference_key,r['key_id']),key_label(r['key_id']),r['artist'] or '',r['title'] or '',r['crates'] or '',r['location'] or '')
   self.all_rows.append(fields+(' '.join(fields[2:5]).casefold(),))
 def apply(self,kind,search):
  search=search.casefold().strip();self.beginResetModel()
  self.visible=[r for r in self.all_rows if (kind is None or r[0] in kind) and (not search or search in r[6])]
  self.visible.sort(key=lambda r:r[self.column].casefold(),reverse=self.reverse)
  self.endResetModel()
 def sort(self,column,order):
  self.column=column;self.reverse=order == Qt.SortOrder.DescendingOrder
  self.layoutAboutToBeChanged.emit();self.visible.sort(key=lambda r:r[column].casefold(),reverse=self.reverse);self.layoutChanged.emit()

class Window(QMainWindow):
 def __init__(self):
  super().__init__(); self.setWindowTitle('Mixxx Key Transitions'); self.resize(1060,650)
  self.db=connect(); self.deck={}; self.last_bridge_message=0.0; self.selected=0; self.rows=[]; self.crates=[]; self.reference_id=None; self.reference_key=None
  root=QWidget(); self.setCentralWidget(root); layout=QVBoxLayout(root)
  title=QLabel('<b>Choose a reference deck</b>'); layout.addWidget(title)
  decks=QHBoxLayout(); self.buttons={}; self.deck_relationship={}
  for n in (1,2):
   button=QPushButton(f'Deck {n}: waiting for Mixxx');button.setCheckable(True);button.setAutoExclusive(True);button.setMinimumHeight(42);button.setStyleSheet('QPushButton:checked { background-color: #316da4; color: white; font-weight: bold; border: 2px solid #8dc8ff; }');button.clicked.connect(lambda checked=False, n=n:self.select_deck(n));column=QVBoxLayout();column.addWidget(button);label=QLabel('Waiting for both decks');label.setWordWrap(True);label.setAlignment(Qt.AlignmentFlag.AlignLeft if n==1 else Qt.AlignmentFlag.AlignRight);column.addWidget(label);decks.addLayout(column,1);self.buttons[n]=button;self.deck_relationship[n]=label
  layout.addLayout(decks); self.status=QLabel('Waiting for the Mixxx Transition Bridge controller.');self.status.setWordWrap(True);layout.addWidget(self.status)
  line=QHBoxLayout();self.crate_toggle=QPushButton('Crate buddies only');self.crate_toggle.setCheckable(True);self.crate_toggle.setChecked(True);self.crate_toggle.setStyleSheet('QPushButton:checked { background-color: #316da4; color: white; font-weight: bold; }');self.crate_toggle.setToolTip('Show only tracks sharing a crate with the reference; Unassigned is ignored.');self.crate_toggle.toggled.connect(self.change_crate_scope);line.addWidget(self.crate_toggle);self.unassigned_toggle=QPushButton('Include Unassigned');self.unassigned_toggle.setCheckable(True);self.unassigned_toggle.setToolTip('Treat Unassigned as a shared crate when finding crate buddies.');self.unassigned_toggle.setStyleSheet('QPushButton:checked { background-color: #316da4; color: white; font-weight: bold; }');self.unassigned_toggle.toggled.connect(self.change_unassigned);line.addWidget(self.unassigned_toggle);line.addWidget(QLabel('Transition:'));self.kind=TransitionFilter();self.kind.changed.connect(self.refresh_table);line.addWidget(self.kind)
  self.search=QLineEdit();self.search.setPlaceholderText('Filter artist, title or crate');self.search_timer=QTimer(self);self.search_timer.setSingleShot(True);self.search_timer.setInterval(150);self.search_timer.timeout.connect(self.refresh_table);self.search.textChanged.connect(lambda: self.search_timer.start());line.addWidget(self.search,1);layout.addLayout(line)
  self.crate_label=QLabel(''); self.crate_label.setWordWrap(True);layout.addWidget(self.crate_label)
  self.model=TrackModel();self.table=QTableView();self.table.setModel(self.model);self.table.setEditTriggers(QAbstractItemView.EditTrigger.NoEditTriggers);self.table.setSelectionBehavior(QAbstractItemView.SelectionBehavior.SelectRows);self.table.setSelectionMode(QAbstractItemView.SelectionMode.SingleSelection);self.table.setDragEnabled(True);self.table.setDragDropMode(QAbstractItemView.DragDropMode.DragOnly);self.table.setDefaultDropAction(Qt.DropAction.CopyAction);self.table.setSortingEnabled(True);self.table.horizontalHeader().setSectionResizeMode(3,QHeaderView.ResizeMode.Stretch);layout.addWidget(self.table)
  self.count=QLabel('');layout.addWidget(self.count);self.select_deck(1)
  self.socket=QUdpSocket(self)
  if not self.socket.bind(QHostAddress(QHostAddress.SpecialAddress.LocalHost),43851):
   self.status.setText('Another transition companion is already running.')
  self.socket.readyRead.connect(self.read_bridge)
  bridge_path=str(Path(__file__).with_name('midi_bridge'))
  if subprocess.run(['pgrep','-u',str(os.getuid()),'-f','^'+bridge_path+'$'],stdout=subprocess.DEVNULL).returncode:
   subprocess.Popen([bridge_path],stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,start_new_session=True)
  self.refresh_timer=QTimer(self);self.refresh_timer.timeout.connect(self.update_reference);self.refresh_timer.start(2000)
 def select_deck(self,n):
  changed = self.selected != n
  self.selected=n
  for deck,b in self.buttons.items(): b.setChecked(deck==n)
  if changed:
   self.reference_id=None;self.update_reference()
 def read_bridge(self):
  while self.socket.hasPendingDatagrams():
   line=bytes(self.socket.receiveDatagram().data()).decode('ascii','replace').strip()
   try:
    parts=line.split(','); n=int(parts[0]); loaded=int(float(parts[1])); samples=float(parts[2]);rate=float(parts[3]);filekey=int(float(parts[4]));livekey=int(float(parts[5]));
    if n not in (1,2):continue
    self.deck[n]=(loaded,samples,rate,filekey,livekey); self.last_bridge_message=time.monotonic()
   except (ValueError,IndexError): continue
  self.update_reference()
 def open_audio(self):
  try: pids=subprocess.check_output(['pgrep','-x','mixxx'],text=True).split()
  except subprocess.CalledProcessError:return [],'Mixxx is not running.'
  if len(pids)!=1:return [],'Multiple Mixxx instances are open; close extras to identify the decks.'
  paths=set()
  for fd in glob.glob('/proc/'+pids[0]+'/fd/*'):
   try:
    path=os.readlink(fd)
    if path.startswith('/') and path.lower().endswith(('.mp3','.flac','.wav','.aif','.aiff','.m4a','.aac','.ogg','.opus','.wv','.mp4')): paths.add(path)
   except OSError:pass
  results=[]
  for path in paths:
   row=self.db.execute('''SELECT l.id,l.artist,l.title,l.key_id,l.bpm,l.duration,l.samplerate,t.location
       FROM track_locations t JOIN library l ON l.location=t.id WHERE t.location=? AND coalesce(l.mixxx_deleted,0)=0''',(path,)).fetchone()
   if row:results.append(row)
  return results,''
 def match(self,state,files):
  if not state or not state[0]:return None, 'No track loaded' if state else 'Waiting for bridge'
  loaded,samples,rate,filekey,livekey=state
  if rate<=0 or samples<=0:return None,'Waiting for track details'
  duration=samples/(2*rate)
  candidates=[r for r in files if r['duration'] and abs(r['duration']-duration)<0.35 and (not r['samplerate'] or abs(r['samplerate']-rate)<1)]
  if filekey>0:
   keyed=[r for r in candidates if r['key_id']==filekey]
   if keyed:candidates=keyed
  if len(candidates)==1:return candidates[0],''
  if len(candidates)>1:return None,'Ambiguous track match'
  return None,'Waiting to identify track'
 def update_reference(self):
  if self.deck and time.monotonic() - self.last_bridge_message > 5:
   self.deck.clear()
  files,error=self.open_audio();resolved={}
  for n in (1,2):
   row,reason=self.match(self.deck.get(n),files);resolved[n]=row
   label=f'Deck {n}: '+((row['artist'] or '')+' — '+(row['title'] or 'Untitled') if row else reason)
   self.buttons[n].setToolTip(label)
   self.buttons[n].setText(label if len(label)<=48 else label[:47]+'…')
  first=self.deck.get(1);second=self.deck.get(2)
  if not error and first and second and first[0] and second[0] and key_label(first[4]) != '—' and key_label(second[4]) != '—':
   a,b=first[4],second[4]
   self.deck_relationship[1].setText(f'{key_label(a)} → {key_label(b)}: {transition(a,b)}')
   self.deck_relationship[2].setText(f'{key_label(a)} ← {key_label(b)}: {transition(b,a)}')
  else:
   for label in self.deck_relationship.values(): label.setText('Waiting for both decks')
  if error:self.status.setText(error)
  elif not self.deck:self.status.setText('In Mixxx Preferences → Controllers, enable “Mixxx Transition Bridge” and select the “Mixxx Transition Bridge” mapping.')
  else:self.status.setText('Choose the deck to use as your reference. Key follows the sounding deck key.')
  row=resolved[self.selected];key=self.deck.get(self.selected,(0,0,0,0,0))[4]
  if not row:
   if self.reference_id is not None:self.reference_id=None;self.rows=[];self.crates=[];self.update_filters();self.refresh_table()
   self.crate_label.setText('No reference track identified.');return
  if row['id']!=self.reference_id or key!=self.reference_key:
   self.reference_id=row['id'];self.reference_key=key
   self.crates,self.rows=crate_matches(self.db,row['id'],self.crate_toggle.isChecked(),self.unassigned_toggle.isChecked());self.update_filters();self.refresh_table()
  self.crate_label.setText('Reference key: '+key_label(key)+'    Crates: '+(', '.join(c['name'] for c in self.crates) if self.crates else 'none'))
 def change_unassigned(self, checked):
  self.reference_id=None
  self.update_reference()
 def change_crate_scope(self, checked):
  self.crate_toggle.setText('Crate buddies only' if checked else 'All library tracks')
  self.reference_id=None
  self.update_reference()
 def update_filters(self):
  self.model.update_data(self.rows,self.reference_key)
  names=sorted({transition(self.reference_key,r['key_id']) for r in self.rows})
  self.kind.set_options(names)
 def refresh_table(self):
  self.model.apply(self.kind.selected,self.search.text());self.count.setText(f'{self.model.rowCount()} tracks')
 def closeEvent(self,event):
  self.socket.close();self.db.close();super().closeEvent(event)

if __name__=='__main__':
 app=QApplication(sys.argv);window=Window();window.show();sys.exit(app.exec())
