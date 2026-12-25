"""Run only isolated UI builds with startup and tree rooted at ui-fixtures.
Do NOT point this at the standard app. Use a fresh JXL_UI_TEST_WORKDIR.
"""
import pathlib,subprocess,ctypes as C,ctypes.wintypes as W,time,re,struct,shutil,sys,os
from PIL import Image,ImageDraw
d=pathlib.Path(os.environ['JXL_UI_TEST_WORKDIR']).resolve()
assert d.is_dir() and (d/'pc-tests').is_dir() and (d/'before-ui'/'navigateur-before-ui.exe').is_file() and (d/'fixed-ui'/'navigateur-fixed-ui.exe').is_file()
fixture=d/'ui-fixtures';fixture.mkdir(exist_ok=True)
for kind in ('before-ui','fixed-ui'):
 data=(d/kind/f'navigateur-{kind}.exe').read_bytes();assert str(fixture).encode('ascii')+b'\0' in data and b'E:\\pnperso\0' not in data, 'not an isolated UI executable'
for i in range(80):(fixture/f'Dir-{i:03}').mkdir(exist_ok=True)
# 24 large synthetic images and 96 small synthetic BMP files; no personal paths.
for i in range(24):
 src=d/'pc-tests'/['synthetic-4k-e7-d4.jxl','synthetic-detail-4k-d4.jxl','synthetic-text-1080-nopatches-d4.jxl'][i%3]
 target=fixture/f'{i:02}-large.jxl'
 if not target.exists():shutil.copyfile(src,target)
for i in range(96):
 p=fixture/f'{i+24:03}-normal.bmp'
 if not p.exists():
  im=Image.new('RGB',(64,64),(10,100,(i*7)%256));draw=ImageDraw.Draw(im);draw.rectangle((8,8,50,38),fill=(160,i,50));im.save(p)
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
def go(kind):
 folder=d/kind;exe=folder/f'navigateur-{kind}.exe';log=folder/'navigateur-v56-JXL-rapide.log';base=readlog(log);p=subprocess.Popen([str(exe)],cwd=folder);hw=0
 try:
  hw=wait(lambda:find(p.pid));grid=U.GetDlgItem(hw,1002);tree=U.GetDlgItem(hw,1001);assert grid and tree
  wait(lambda:scroll(grid)[1]>scroll(grid)[2] and scroll(tree)[1]>scroll(tree)[2])
  text=logs_after(log,base);assert str(fixture).lower() in text.lower(),text[-500:]
  assert 'E:\\pnperso' not in text
  g0=scroll(grid)[0];t0=scroll(tree)[0];wheel(tree,grid,-120);time.sleep(.6);g1=scroll(grid)[0];t1=scroll(tree)[0]
  print(kind,'wheel recipient tree / pointer grid',g0,g1,t0,t1,flush=True)
  wheel(grid,tree,-120);time.sleep(.6);g2=scroll(grid)[0];t2=scroll(tree)[0];print(kind,'wheel recipient grid / pointer tree',g1,g2,t1,t2,flush=True)
  if kind=='fixed-ui':assert g1>g0 and t1==t0 and g2==g1 and t2>t1
  else:assert g1==g0 and g2>g1
  start=time.monotonic();mark=readlog(log);wheel(grid,grid,-120,True)
  width=144 if kind=='fixed-ui' else 256
  wait(lambda:logratio(log,width,mark) and len(readlog(log))>len(mark),60)
  print(kind,'Ctrl -120 resulting width',width,'first ratio latency',round((time.monotonic()-start)*1000),flush=True)
  if kind!='fixed-ui':return
  # Zoom while new asynchronous generation may still be decoding.
  mark=readlog(log);start=time.monotonic()
  for i in range(8):wheel(tree,grid,-15,True)
  wait(lambda:logratio(log,128,mark) and len(readlog(log))>len(mark),60)
  print('fixed-ui eight negative sub-deltas => 128, latency',round((time.monotonic()-start)*1000),flush=True)
  wait(lambda:scroll(grid)[1]>scroll(grid)[2])
  # Extreme high resolution negative remainder (size 128 => rowH168, 504/120=4.2).
  g0=scroll(grid)[0]
  for i in range(5):wheel(grid,grid,-1)
  time.sleep(.7);g1=scroll(grid)[0];print('five scroll -1 =>',g0,g1,flush=True);assert g1-g0==21
  # Zoom straight to max, 1080p 256 must refuse, 4K should remain JXLD.
  mark=readlog(log);wheel(grid,grid,960,True)
  wait(lambda:logratio(log,256,mark) and 'detail=20295/' in logs_after(log,mark),75)
  print('fixed-ui 256: explicit 1080p refusal context 79',flush=True)
  # Wait for some cache files (full BMP only), then verify all entries
  # correspond to BMP keys, with correct frozen size/version headers.
  cache=folder/'cache-vignettes';wait(lambda:any(cache.glob('*.v18')))
  def key(path,size):
   st=path.stat();ft=st.st_mtime_ns//100+116444736000000000
   raw=str(path).lower().encode('ascii')+struct.pack('<QQI',st.st_size,ft,size)
   h=14695981039346656037
   for byte in raw:h=((h^byte)*1099511628211)&0xffffffffffffffff
   return f'{h:016x}.v18'
  allowed={key(p,s):s for p in fixture.glob('*.bmp') for s in range(64,257,16)}
  files=list(cache.glob('*.v18'))
  for f in files:
   b=f.read_bytes();assert len(b)>=32
   magic,w,h,size,version=struct.unpack_from('<5I',b)
   assert magic==0x3831564e and version==55 and len(b)==32+w*h*4
   assert f.name.lower() in allowed and size==allowed[f.name.lower()],(f.name,size)
  print('cache',len(files),'exact normal BMP keys and sizes; no DC preview files',flush=True)
 finally:close(p,hw)
def reopen():
 folder=d/'fixed-ui';exe=folder/'navigateur-fixed-ui.exe';log=folder/'navigateur-v56-JXL-rapide.log';base=readlog(log);p=subprocess.Popen([str(exe)],cwd=folder);hw=0
 try:
  hw=wait(lambda:find(p.pid));start=time.monotonic()
  def hits():
   m=re.search(r'perf phases us/vignette : cache=\d+ \(hits=(\d+) miss=(\d+) stores=(\d+) storeFails=(\d+)\)',logs_after(log,base))
   return [int(x) for x in m.groups()] if m else None
  v=wait(hits,90);assert v==[96,24,0,0],v
  print('fresh reopen exact cache stats',v,'latency',round((time.monotonic()-start)*1000),'ms',flush=True)
 finally:close(p,hw)
if __name__=='__main__':
 go('before-ui');go('fixed-ui');reopen()
