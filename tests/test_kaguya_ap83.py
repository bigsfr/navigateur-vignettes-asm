"""Usage: python3 tests/test_kaguya_ap83.py /path/to/retro_misc_harness"""
from pathlib import Path
import tempfile,struct,random,subprocess,sys
def fixture(w,h,bpp):
    pixels=random.Random(w+h+bpp).randbytes(4*w*h)
    rows=[pixels[i:i+w*4] for i in range(0,len(pixels),4*w)]
    return struct.pack('<2sIIH',b'AP',w,h,bpp)+b''.join(reversed(rows)),pixels
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as tmp:
        def run(data):
            a=Path(tmp)/'img.cgw';o=Path(tmp)/'out'
            a.write_bytes(data);subprocess.run([sys.argv[1],'k',str(a),str(o),'160'],check=True)
            s=o.read_bytes();return struct.unpack('<10q',s[:80]),s[80:]
        for w,h in ((1,1),(3,7),(27,19),(512,256)):
            for bpp in (24,32):
                data,expected=fixture(w,h,bpp)
                hdr,out=run(data);assert hdr[:5]==(1,w,h,w,h) and expected==out
                for bad in (data[:-1],data+b'z',b'AQ'+data[2:],data[:2]+b'\xff'*4+data[6:],data[:10]+b'\x08\0'+data[12:]):
                    hdr,out=run(bad);assert hdr[0]==0 and not out
    print('Kaguya AP: 8 exact BGRA + 40 invalid refused')
