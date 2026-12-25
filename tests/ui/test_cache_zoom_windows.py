"""Windows UI/cache test. Run only on fresh isolated builds and synthetic fixtures.
Set JXL_CACHE_ZOOM_TEST_WORKDIR (layout described in the report) and JXL_PR12_FIXTURE
to the synthetic baseline fixture path; do not use the normal EXE or personal files.
Lease test intentionally verifies startup cleanup only, not completion under load.
"""
import pathlib,subprocess,ctypes as C,ctypes.wintypes as W,time,re,struct,shutil,sys,os,statistics
q=d=pathlib.Path(os.environ['JXL_CACHE_ZOOM_TEST_WORKDIR']).resolve()
fixture=d/'ui-fixtures'
baseline=pathlib.Path(os.environ['JXL_PR12_FIXTURE']).resolve()
assert fixture.is_dir() and baseline.is_dir()
assert not (d/'cache-ui'/'cache-vignettes').exists() and not (d/'baseline-ui'/'cache-vignettes').exists(), 'fresh isolated cache required'
for kind,f in [('cache-ui',fixture),('baseline-ui',baseline)]:
 data=(d/kind/f'navigateur-{kind}.exe').read_bytes().replace(b'\\\\',b'\\')
 assert str(f).encode('ascii')+b'\0' in data and b'E:\\pnperso\0' not in data
assert len(list(fixture.glob('*.jxl')))==24 and len(list(fixture.glob('*.bmp')))==96
assert sorted(x.name for x in fixture.iterdir())==sorted(x.name for x in baseline.iterdir())
for x in fixture.iterdir():
 if x.is_file():assert x.read_bytes()==(baseline/x.name).read_bytes()
U=C.WinDLL('user32',use_last_error=True);K=C.WinDLL('kernel32',use_last_error=True)
HW=W.HWND; LPARAM=C.c_ssize_t; WPARAM=C.c_size_t
U.GetWindowThreadProcessId.argtypes=[HW,C.POINTER(W.DWORD)];U.GetWindowThreadProcessId.restype=W.DWORD
U.GetDlgItem.argtypes=[HW,C.c_int];U.GetDlgItem.restype=HW
U.GetWindowRect.argtypes=[HW,C.POINTER(W.RECT)];U.GetWindowRect.restype=W.BOOL
U.PostMessageW.argtypes=[HW,W.UINT,WPARAM,LPARAM];U.PostMessageW.restype=W.BOOL
U.SendMessageTimeoutW.argtypes=[HW,W.UINT,WPARAM,LPARAM,W.UINT,W.UINT,C.POINTER(WPARAM)];U.SendMessageTimeoutW.restype=LPARAM
U.IsWindowVisible.argtypes=[HW];U.IsWindowVisible.restype=W.BOOL
class SCROLLINFO(C.Structure):
 _fields_=[('cbSize',W.UINT),('fMask',W.UINT),('nMin',C.c_int),('nMax',C.c_int),('nPage',W.UINT),('nPos',C.c_int),('nTrackPos',C.c_int)]
U.GetScrollInfo.argtypes=[HW,C.c_int,C.POINTER(SCROLLINFO)];U.GetScrollInfo.restype=W.BOOL
CB=C.WINFUNCTYPE(W.BOOL,HW,LPARAM)
U.EnumWindows.argtypes=[CB,LPARAM];U.EnumWindows.restype=W.BOOL
def wait(pred,timeout=35):
 end=time.monotonic()+timeout
 while time.monotonic()<end:
  val=pred()
  if val:return val
  time.sleep(.075)
 raise RuntimeError('timeout')
def find(pid):
 found=[]
 @CB
 def cb(h,l):
  p=W.DWORD();U.GetWindowThreadProcessId(h,C.byref(p))
  if p.value==pid and U.IsWindowVisible(h) and U.GetDlgItem(h,1002):found.append(h);return False
  return True
 U.EnumWindows(cb,0);return found[0] if found else 0
def scroll(h):
 z=SCROLLINFO(C.sizeof(SCROLLINFO),0x17)
 return (z.nPos,z.nMax,z.nPage) if U.GetScrollInfo(h,1,C.byref(z)) else (0,0,0)
def pt(h):
 r=W.RECT();assert U.GetWindowRect(h,C.byref(r));x=(r.left+r.right)//2;y=(r.top+r.bottom)//2
 return ((y&0xffff)<<16)|(x&0xffff)
def wheel(to,over,delta,ctrl=False):
 assert U.PostMessageW(to,0x20a,((delta&0xffff)<<16)|(8 if ctrl else 0),pt(over))
def readlog(p):
 try:return p.read_text(encoding='cp1252',errors='replace')
 except (FileNotFoundError,PermissionError):return ''
def logratio(p,w,base=''):
 return re.search(r'ratio premier fichier : .*? source \d+x\d+ vignette '+str(w)+r'x\d+ route=',logs_after(p,base))
def logs_after(p,s):return readlog(p)[len(s):]
def close(p,hw):
 if p.poll() is None:
  if hw:U.PostMessageW(hw,0x10,0,0)
  try:p.wait(7)
  except subprocess.TimeoutExpired:p.terminate();p.wait(5)
def run(kind,action=None,n=120):
 folder=d/kind;exe=folder/f'navigateur-{kind}.exe'
 name='navigateur-v56-JXL-cache-zoom.log' if kind=='cache-ui' else 'navigateur-v56-JXL-rapide.log'
 log=folder/name;base=readlog(log); start=time.monotonic();p=subprocess.Popen([str(exe)],cwd=folder);hw=0
 try:
  hw=wait(lambda:find(p.pid));grid=U.GetDlgItem(hw,1002);tree=U.GetDlgItem(hw,1001);assert grid and tree
  def text():return logs_after(log,base)
  def perf():return re.search(r'perf : '+str(n)+r' vignettes decodees, (\d+) ms, .*?premier affichage (\d+) ms',text())
  m=wait(perf,120);elapsed=(time.monotonic()-start)*1000
  z=wait(lambda:re.search(r'cache JXL DC : hits=(\d+) stores=(\d+) invalides=(\d+)',text()),5) if kind=='cache-ui' else None
  hits=tuple(map(int,z.groups())) if z else None
  print(kind,'startup elapsed',round(elapsed),'native total/first',m.groups(),'DC',hits,flush=True)
  if action:action(p,hw,grid,tree,log)
  return hits,elapsed
 finally:close(p,hw)
def checkfiles():
 cache=d/'cache-ui'/'cache-vignettes'; records=list(cache.glob('*.jdc')); normal=list(cache.glob('*.v18'))
 print('files DC',len(records),'normal',len(normal),flush=True)
 assert records and normal
 for p in records:
  b=p.read_bytes(); magic,ver,head,tag,sw,sh,w,h,target,pay=struct.unpack_from('<10I',b)
  assert magic==0x4344584a and ver==1 and head==352 and tag==0x4a584c44 and len(b)==352+pay and pay==w*h*4
 for p in normal:
  b=p.read_bytes(); magic,w,h,target,ver=struct.unpack_from('<5I',b);assert magic==0x3831564e and ver==55 and len(b)==32+w*h*4
 return records


if __name__=='__main__':
 run('baseline-ui')
 a,_=run('cache-ui');assert a==(0,24,0),a
 records=checkfiles();assert len(records)==24
 b,_=run('cache-ui');assert b==(24,0,0),b
 cache=q/'cache-ui'/'cache-vignettes'
 for i in range(3):
  run('baseline-ui')
  a,_=run('cache-ui');assert a==(24,0,0),a
 records=checkfiles()
 # mutate payload, truncate header, and source mtime in copies only
 p=records[0];b=bytearray(p.read_bytes());b[-1]^=1;p.write_bytes(b)
 p=records[1];p.write_bytes(p.read_bytes()[:12])
 src=pathlib.Path(records[2].read_bytes()[64:324].split(b'\0')[0].decode('ascii'));assert src.parent==q/'ui-fixtures';st=src.stat();os.utime(src,ns=(st.st_atime_ns,st.st_mtime_ns+2_000_000_000))
 (cache/'0000000000000001.jdt').write_bytes(b'x')
 (cache/'foreign.jdt').write_bytes(b'x')
 a,_=run('cache-ui');assert a==(21,3,1),a
 assert not (cache/'0000000000000001.jdt').exists() and (cache/'foreign.jdt').exists()
 print('corruption, truncation, changed mtime, temp cleanup passed',flush=True)
 def zoom(p,hw,grid,tree,log):
  old=readlog(log);wheel(tree,grid,-120);time.sleep(.35);g=scroll(grid)[0];assert g>0
  t=scroll(tree)[0];wheel(grid,tree,-120);time.sleep(.35);assert scroll(grid)[0]==g and scroll(tree)[0]>t
  mark=readlog(log);start=time.monotonic();wheel(tree,grid,-120,True)
  wait(lambda:logratio(log,144,mark),60)
  text=logs_after(log,mark);assert 'inventaire reutilise, 120 fichiers' in text and 'scan dossier :' not in text
  g2=scroll(grid)[0];print('zoom anchor',g,g2,'first ratio latency',round((time.monotonic()-start)*1000),flush=True);assert g2>0
  mark=readlog(log);start=time.monotonic()
  for i in range(8):wheel(tree,grid,-15,True)
  wait(lambda:logratio(log,128,mark),60);text=logs_after(log,mark);assert 'inventaire reutilise, 120 fichiers' in text and 'scan dossier :' not in text
  print('rapid zoom 128',scroll(grid)[0],'ms',round((time.monotonic()-start)*1000),flush=True)
  # F5 must rescan and expose new image, whereas zoom did not.
  new=q/'ui-fixtures'/'999-extra.bmp';shutil.copyfile(next((q/'ui-fixtures').glob('*.bmp')),new)
  try:
   mark=readlog(log);assert U.PostMessageW(grid,0x100,0x74,0);wait(lambda:'scan termine : 121 reconnus' in logs_after(log,mark),60);assert 'scan dossier :' in logs_after(log,mark);print('F5 rescans and sees 121 images',flush=True)
  finally:pass
 try:run('cache-ui',zoom)
 finally:(q/'ui-fixtures'/'999-extra.bmp').unlink(missing_ok=True)

 folder=q/'cache-ui'; cache=folder/'cache-vignettes'; exe=folder/'navigateur-cache-ui.exe';log=folder/'navigateur-v56-JXL-cache-zoom.log'
 K=C.WinDLL('kernel32',use_last_error=True);K.CreateFileW.argtypes=[C.c_wchar_p,C.c_ulong,C.c_ulong,C.c_void_p,C.c_ulong,C.c_ulong,C.c_void_p];K.CreateFileW.restype=C.c_void_p;K.CloseHandle.argtypes=[C.c_void_p]
 # Missing temp cleanup proves startup did not take lease; release and reopen must clean it.
 temp=cache/'0000000000000002.jdt';temp.write_bytes(b'lease-test')
 lock=K.CreateFileW(str(cache/'jxdc.lock'),0x40000000,0,None,4,0x80,None);assert lock not in (0,C.c_void_p(-1).value)
 def startup(folder,exe,check):
  log=folder/'navigateur-v56-JXL-cache-zoom.log';mark=readlog(log);p=subprocess.Popen([str(exe)],cwd=folder);hw=0
  try:
   hw=wait(lambda:find(p.pid),60);wait(lambda:'scan termine :' in logs_after(log,mark),60);check()
  finally:close(p,hw)
 try:
  startup(folder,exe,lambda: (temp.exists() or (_ for _ in ()).throw(AssertionError('lease failed'))))
  print('exclusive lease holds: temp untouched during startup',flush=True)
 finally:K.CloseHandle(lock)
 startup(folder,exe,lambda: (not temp.exists() or (_ for _ in ()).throw(AssertionError('lease not regained'))))
 print('lease released: next startup cleans temp',flush=True)
 folder=q/'quota-ui';folder.mkdir(exist_ok=False);shutil.copyfile(exe,folder/'navigateur-quota-ui.exe');c=folder/'cache-vignettes';c.mkdir(exist_ok=True)
 for i in range(520):
  p=c/f'{i:016x}.jdc'
  with p.open('wb') as w:w.truncate(262496)
 before=sum(p.stat().st_size for p in c.glob('*.jdc'));assert before>128*1024*1024
 def checkquota():
  total=sum(p.stat().st_size for p in c.glob('*.jdc'));assert total<=128*1024*1024,total
  print('quota startup',before,'=>',total,'bytes',flush=True)
 try:startup(folder,folder/'navigateur-quota-ui.exe',checkquota)
 finally:
  for p in c.glob('*.jdc'):
   if re.fullmatch(r'[0-9a-f]{16}\.jdc',p.name):p.unlink()
