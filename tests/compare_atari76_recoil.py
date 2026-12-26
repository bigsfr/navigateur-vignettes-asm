"""Optional independent oracle. Usage: python3 compare_atari76_recoil.py /path/to/recoil2png fixtures."""
import sys,subprocess,tempfile
from pathlib import Path
from PIL import Image
oracle=Path(sys.argv[1]).resolve(); fixtures=Path(sys.argv[2]).resolve()
files=sorted(fixtures.glob('*.bgra'))
assert len(files)>=17,"set ATARI_FIXTURES when running test_atari76_packed.py first"
with tempfile.TemporaryDirectory() as work:
    for ref in files:
        src=ref.with_suffix(''); out=Path(work)/'oracle.png'
        out.unlink(missing_ok=True)
        subprocess.run([oracle,'-o',out,src],check=True)
        expected=ref.read_bytes()
        width=320 if len(expected)==320*200*4 else 640
        height=len(expected)//(width*4)
        refimg=Image.frombytes('RGBA',(width,height),expected,'raw','BGRA').convert('RGB')
        with Image.open(out) as image:
            img=image.convert('RGB')
        if img.size==(width,height*2):
            # RECOIL presents ST medium with a 2:1 display pixel.
            from PIL import ImageChops
            img0=Image.frombytes('RGB',(width,height),b''.join(img.crop((0,y,width,y+1)).tobytes() for y in range(0,img.height,2)))
            img1=Image.frombytes('RGB',(width,height),b''.join(img.crop((0,y,width,y+1)).tobytes() for y in range(1,img.height,2)))
            assert ImageChops.difference(img0,img1).getbbox() is None,src
            img=img0
        assert img.size==refimg.size and img.tobytes()==refimg.tobytes(),src
        print('exact',src.name,width,height)
