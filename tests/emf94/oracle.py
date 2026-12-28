"""Optional *test only* Inkscape oracle for sanitized EMF; outputs opaque BGRA."""
from pathlib import Path
import os,subprocess as S,sys,tempfile
from PIL import Image
src,out,w,h=sys.argv[1:];w,h=int(w),int(h);assert 1<=w<=1024 and 1<=h<=1024
with tempfile.TemporaryDirectory(prefix='emf94-oracle-profile-') as name:
 p=Path(name);png=p/'render.png';env={**os.environ,'INKSCAPE_PROFILE_DIR':str(p/'profile')}
 S.run(['inkscape',src,'--export-type=png',f'--export-filename={png}',f'--export-width={w}',f'--export-height={h}'],env=env,stdout=S.DEVNULL,stderr=S.DEVNULL,timeout=20,check=True)
 im=Image.open(png).convert('RGBA')
 if im.size!=(w,h):im=im.resize((w,h),Image.Resampling.LANCZOS)
 white=Image.new('RGBA',(w,h),(255,255,255,255));white.alpha_composite(im)
 Path(out).write_bytes(white.tobytes('raw','BGRA'))
