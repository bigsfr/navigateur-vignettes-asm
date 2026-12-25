"""Standalone synthetic Win32 GDI benchmark; no application or user files.

Run on Windows only: python bench_gdi_atlas_windows.py --resident 512.
Tests atlas hypothesis, not a production implementation. Atlas pages use
plain 32-bit DIB sections, 160px fixed grid, 1:1 SRCCOPY; compare exact
destination memory and wall-clock costs. No window/desktop/focus changes.
"""
import ctypes as C, ctypes.wintypes as W, argparse, statistics,time,random,hashlib
import sys
if sys.platform!='win32':raise SystemExit('Windows-only GDI test; not run on cloud POSIX.')
g=C.WinDLL('gdi32',use_last_error=True);u=C.WinDLL('user32');k=C.WinDLL('kernel32')
P=C.c_void_p
g.CreateCompatibleDC.argtypes=[P];g.CreateCompatibleDC.restype=P
g.DeleteDC.argtypes=[P];g.DeleteDC.restype=W.BOOL
g.CreateDIBSection.argtypes=[P,P,W.UINT,C.POINTER(P),P,W.DWORD];g.CreateDIBSection.restype=P
g.DeleteObject.argtypes=[P];g.DeleteObject.restype=W.BOOL
g.SelectObject.argtypes=[P,P];g.SelectObject.restype=P
g.BitBlt.argtypes=[P,C.c_int,C.c_int,C.c_int,C.c_int,P,C.c_int,C.c_int,W.DWORD];g.BitBlt.restype=W.BOOL
g.GdiFlush.restype=W.BOOL
k.GetCurrentProcess.restype=P;u.GetGuiResources.argtypes=[P,W.DWORD];u.GetGuiResources.restype=W.DWORD
class BI(C.Structure):
 _fields_=[('size',W.DWORD),('width',C.c_int),('height',C.c_int),('planes',W.WORD),('bits',W.WORD),('compression',W.DWORD),('sizeImage',W.DWORD),('xpels',C.c_int),('ypels',C.c_int),('used',W.DWORD),('important',W.DWORD)]
def dib(w,h):
 b=BI();b.size=40;b.width=w;b.height=-h;b.planes=1;b.bits=32
 bits=P();hbm=g.CreateDIBSection(None,C.byref(b),0,C.byref(bits),None,0)
 assert hbm and bits.value
 return hbm,bits.value
def resources():return u.GetGuiResources(k.GetCurrentProcess(),0)
def main():
 ap=argparse.ArgumentParser();ap.add_argument('--resident',type=int,default=512);ap.add_argument('--loops',type=int,default=30);a=ap.parse_args()
 assert 64<=a.resident<=2048 and 5<=a.loops<=100
 tile=160;grid=12;side=grid*tile;per=grid*grid
 source=g.CreateCompatibleDC(None);dest=g.CreateCompatibleDC(None);assert source and dest
 before=resources();items=[];pages=[];out=None;destold=None
 try:
  for i in range(a.resident):
   bm,ptr=dib(tile,tile);items.append((bm,ptr))
   # Unique pixels, deterministic source alpha, preserve RGBA byte values.
   row=bytes([(i*13)%256,(i*7)%256,i%256,255])*tile
   for y in range(tile):C.memmove(ptr+y*tile*4,row,len(row))
  single=resources()
  for i in range((a.resident+per-1)//per):pages.append(dib(side,side))
  for i,(_,ptr) in enumerate(items):
   pg,idx=divmod(i,per);x=idx%grid*tile;y=idx//grid*tile;_,at=pages[pg]
   for j in range(tile):C.memmove(at+((y+j)*side+x)*4,ptr+j*tile*4,tile*4)
  both=resources()
  out,ptr=dib(tile*8,tile*8);destold=g.SelectObject(dest,out);assert destold and destold!=C.c_void_p(-1).value
  def render(ids,atlas):
   old=None;selected=None;selects=0
   try:
    for j,i in enumerate(ids):
     x=j%8*tile;y=j//8*tile
     if atlas:
      pg,idx=divmod(i,per);bm=pages[pg][0];sx=idx%grid*tile;sy=idx//grid*tile
     else:bm=items[i][0];sx=sy=0
     if bm!=selected:
      o=g.SelectObject(source,bm);assert o and o!=C.c_void_p(-1).value
      if old is None:old=o
      selected=bm;selects+=1
     assert g.BitBlt(dest,x,y,tile,tile,source,sx,sy,0xcc0020)
    assert g.GdiFlush()
   finally:
    if old:assert g.SelectObject(source,old);selects+=1
   return selects
  for n in (25,64):
   for random_order in (False,True):
    ids=random.Random(44).sample(range(a.resident),n) if random_order else list(range(a.resident-n,a.resident))
    t=[[],[]];sels=[0,0];ref=None
    for r in range(3):
     for mode in ((0,1) if r%2==0 else (1,0)):
      C.memset(ptr,0,tile*8*tile*8*4)
      sels[mode]=render(ids,mode)
      pix=C.string_at(ptr,tile*8*tile*8*4);h=hashlib.sha256(pix).hexdigest()
      if ref is None:ref=h
      assert ref==h,'atlas pixel mismatch'
      now=time.perf_counter_ns()
      for _ in range(a.loops):render(ids,mode)
      t[mode].append((time.perf_counter_ns()-now)/a.loops/1e6)
    print(f'{n} tiles {"random" if random_order else "contiguous"}: exact; SelectObject {sels[0]}->{sels[1]}, paint median {statistics.median(t[0]):.3f}->{statistics.median(t[1]):.3f} ms')
  print(f'GDI object delta: {single-before} individual, {both-single} atlas pages. Atlas allocated bytes {len(pages)*side*side*4} vs individual {a.resident*tile*tile*4}. Both coexist only in test; do not infer production memory.')
 finally:
  if destold:g.SelectObject(dest,destold)
  if out:assert g.DeleteObject(out)
  for bm,_ in pages+items:assert g.DeleteObject(bm)
  assert g.DeleteDC(source) and g.DeleteDC(dest)
 assert abs(resources()-before)<=2
if __name__=='__main__':main()
