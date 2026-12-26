"""Known composited RGBA in synthetic ORA/KRA, independently decoded by Pillow."""
import io,os,struct,subprocess,tempfile,zipfile
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
def fixture(mime,w=160,h=160):
    image=Image.new('RGBA',(w,h))
    image.putdata([((x*13)%256,(y*11)%256,(x+3*y)%256,(x+y*5)%256) for y in range(h) for x in range(w)])
    b=io.BytesIO();image.save(b,format='PNG');png=b.getvalue()
    a=io.BytesIO()
    with zipfile.ZipFile(a,'w') as z:
        z.writestr('mimetype',mime)
        z.writestr('stack.xml','<image/>',compress_type=zipfile.ZIP_DEFLATED)
        z.writestr('mergedimage.png',png)
    raw=a.getvalue()
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        assert Image.open(io.BytesIO(z.read('mergedimage.png'))).tobytes('raw','BGRA')==image.tobytes('raw','BGRA')
    return raw,image.tobytes('raw','BGRA')
def main():
 with tempfile.TemporaryDirectory() as td:
    d=Path(td);a=d/'probe.o';exe=d/'h';src=d/'sample.bin';out=d/'out'
    subprocess.run([os.environ['NASM'],'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/harness_layerzip.asm'),'-o',str(a)],check=True)
    subprocess.run(['ld',a,'-o',exe],check=True)
    guard_obj=d/'guard.o';guard_exe=d/'guard';guard_c=d/'guard.c'
    subprocess.run([os.environ['NASM'],'-f','elf64','-DGUARD_LIB','-I',str(ROOT)+'/',str(ROOT/'tests/harness_layerzip.asm'),'-o',str(guard_obj)],check=True)
    guard_c.write_text((ROOT/'tests/retro_amiga/guard_retro_amiga.c').read_text().replace('DecodeRetroAmigaNative','DecodeLayerZipNative'))
    subprocess.run(['cc','-O2','-no-pie',guard_c,guard_obj,'-o',guard_exe],check=True)
    def guard(data):
        src.write_bytes(data);subprocess.run([guard_exe,'a',src],check=True,capture_output=True,timeout=10)
    def run(data):
        src.write_bytes(data);subprocess.run([exe,'c',src,out,'160'],check=True);b=out.read_bytes();return struct.unpack('<10q',b[:80]),b[80:]
    for mime in ('image/openraster','application/x-krita'):
        data,expected=fixture(mime);guard(data);h,p=run(data);assert h[0]==1 and p==expected,(h,len(p))
        for bad in (data[:-1],data[:22],data[:100],data.replace(b'mergedimage.png',b'explodedimg.png'),data.replace(b'mimetype',b'wrongtyp')):
            assert run(bad)[0][0]!=1;guard(bad)
        bad=bytearray(data);i=data.index(b'\x89PNG\r\n\x1a\n');bad[i+40]^=1;assert run(bad)[0][0]!=1;guard(bad)
        print(mime,'exact PNG composite and CRC, missing names and truncated ZIP rejected')
if __name__=='__main__':main()
