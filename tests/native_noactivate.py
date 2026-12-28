import sys, subprocess, runpy
from pathlib import Path
script=Path(sys.argv[1]).resolve(); sys.path.insert(0,str(script.parent)); sys.argv=sys.argv[1:]
OriginalPopen=subprocess.Popen
class QuietPopen(OriginalPopen):
 def __init__(self,*a,**kw):
  info=subprocess.STARTUPINFO();info.dwFlags|=subprocess.STARTF_USESHOWWINDOW;info.wShowWindow=4 # SW_SHOWNOACTIVATE
  kw['startupinfo']=info;kw['creationflags']=kw.get('creationflags',0)|0x4000 # BELOW_NORMAL_PRIORITY_CLASS
  super().__init__(*a,**kw)
subprocess.Popen=QuietPopen
runpy.run_path(str(script),run_name='__main__')
