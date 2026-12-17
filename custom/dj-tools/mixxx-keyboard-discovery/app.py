#!/usr/bin/env python3
"""A focused, temporary keyboard surface for Mixxx Discovery."""
import os, socket, subprocess, sys
from pathlib import Path
from PySide6.QtCore import Qt
from PySide6.QtWidgets import QApplication, QLabel, QPushButton, QVBoxLayout, QWidget

HERE=Path(__file__).resolve().parent
SOCKET=Path(os.environ['XDG_RUNTIME_DIR'])/'mixxx-keyboard-discovery.sock'
class Window(QWidget):
 def __init__(self):
  super().__init__();self.setWindowTitle('Mixxx Keyboard Discovery');self.resize(440,250)
  self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
  layout=QVBoxLayout(self)
  title=QLabel('<h2>Keyboard discovery</h2>');layout.addWidget(title)
  help=QLabel('1–5   Rate and advance\n< / >   Previous / next cue (or 30 seconds)\nSpace   Start or skip\n\nKeep this window focused while reviewing.');help.setWordWrap(True);layout.addWidget(help)
  self.status=QLabel('Open Mixxx and enable the “Discovery keyboard” controller with the “Keyboard Discovery” mapping.');self.status.setWordWrap(True);layout.addWidget(self.status)
  close=QPushButton('Close');close.setFocusPolicy(Qt.FocusPolicy.NoFocus);close.clicked.connect(self.close);layout.addWidget(close)
  helper=str(HERE/'virtual-midi')
  if subprocess.run(['pgrep','-u',str(os.getuid()),'-f','^'+helper+'$'],stdout=subprocess.DEVNULL).returncode:
   subprocess.Popen([helper],stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,start_new_session=True)
  self.sock=socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM)
 def keyPressEvent(self,event):
  if event.isAutoRepeat():return
  text=event.text(); pad=int(text)-1 if text in ('1','2','3','4','5') else {'<':5,' ':6,'>':7}.get(text)
  if pad is None and event.key() in (Qt.Key.Key_Return,Qt.Key.Key_Enter):pad=6
  if pad is None:super().keyPressEvent(event);return
  try:
   self.sock.sendto(bytes([pad]),str(SOCKET))
   self.status.setText(('Rating '+str(pad+1)+' stars…' if pad<5 else {5:'Previous cue / back 30 seconds',6:'Start / skip',7:'Next cue / forward 30 seconds'}[pad]))
  except OSError:self.status.setText('The MIDI bridge is unavailable; close and reopen this window.')
 def closeEvent(self,event):self.sock.close();super().closeEvent(event)
if __name__=='__main__':
 app=QApplication(sys.argv);w=Window();w.show();w.setFocus();sys.exit(app.exec())
