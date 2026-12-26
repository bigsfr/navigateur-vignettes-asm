"""Synthetic DICOM Part 10 preview-only: pydicom oracle; no real patient data."""
from pathlib import Path as P
import ctypes as C,os,struct,subprocess as S,random,tempfile,io
import numpy as np
from pydicom.dataset import FileDataset,FileMetaDataset
from pydicom.uid import ExplicitVRLittleEndian,SecondaryCaptureImageStorage
from pydicom import dcmread,dcmwrite
ROOT=P(__file__).resolve().parents[1]
NASM=os.environ.get('NASM','nasm')
def fixture(w,h,spp,bps,stored,photo,planar,frames=1,extra=None):
    fm=FileMetaDataset()
    fm.MediaStorageSOPClassUID=SecondaryCaptureImageStorage
    fm.MediaStorageSOPInstanceUID='2.25.123456789012345678901234567890123456789'
    fm.TransferSyntaxUID=ExplicitVRLittleEndian
    fm.ImplementationClassUID='2.25.123456789012345678901234567890123456788'
    ds=FileDataset(None,{},file_meta=fm,preamble=b'\0'*128)
    ds.SOPClassUID=fm.MediaStorageSOPClassUID;ds.SOPInstanceUID=fm.MediaStorageSOPInstanceUID
    ds.PatientName='SYNTHETIC^TEST';ds.PatientID='NOT-A-PATIENT';ds.Modality='OT'
    ds.Rows=h;ds.Columns=w;ds.SamplesPerPixel=spp;ds.PhotometricInterpretation=photo
    if spp==3:ds.PlanarConfiguration=planar
    ds.NumberOfFrames=str(frames);ds.BitsAllocated=bps;ds.BitsStored=stored;ds.HighBit=stored-1;ds.PixelRepresentation=0
    mask=(1<<stored)-1
    arr=np.array([(x*17+y*23+c*31+(x^y)*7)&mask for y in range(h) for x in range(w) for c in range(spp)],dtype='u1' if bps==8 else '<u2').reshape(h,w,spp)
    if spp==1:arr=arr.reshape(h,w)
    data=arr.transpose(2,0,1).tobytes() if spp==3 and planar else arr.tobytes()
    ds.PixelData=data;ds['PixelData'].VR='OB' if bps==8 else 'OW'
    if extra:extra(ds)
    b=io.BytesIO();dcmwrite(b,ds,enforce_file_format=True)
    return b.getvalue(),arr
def reference(data,spp,stored,photo):
    arr=dcmread(io.BytesIO(data)).pixel_array
    if spp==1:
        q=(arr.astype(np.uint32)*255)//((1<<stored)-1)
        if photo=='MONOCHROME1':q=255-q
        out=np.stack([q,q,q,np.full_like(q,255)],axis=-1).astype('u1')
    else:
        out=np.concatenate([arr[...,::-1],np.full((*arr.shape[:2],1),255,dtype='u1')],axis=-1)
    return arr,out.tobytes()
def tagpos(a,g,e):
    return a.index(struct.pack('<HH',g,e),132)
with tempfile.TemporaryDirectory() as work:
    d=P(work);obj=d/'raster.o';lib=d/'raster.so'
    S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/dicom78/harness.asm'),'-o',str(obj)],cwd=ROOT,check=True)
    S.run(['gcc','-fPIC','-shared','-O2',str(ROOT/'tests/dicom78/guard.c'),str(obj),'-o',str(lib)],check=True)
    fn=C.CDLL(str(lib)).decode;fn.argtypes=[C.c_int,C.c_void_p,C.c_uint64,C.c_void_p,C.c_uint64,C.c_int64,C.c_void_p]
    def decode(a,cap=1048576,budget=300000000):
        out=C.create_string_buffer(cap);hdr=(C.c_uint32*4)()
        rc=fn(0,a,len(a),out,cap,budget,hdr)
        return rc,tuple(hdr),out.raw[:hdr[0]*hdr[1]*4] if rc==1 else b''
    paths=[];rng=random.Random(78);mut=bad=0
    cases=[(1,1,1,8,8,'MONOCHROME2',0),(3,7,1,8,8,'MONOCHROME1',0),(9,2,1,16,12,'MONOCHROME2',0),(31,17,1,16,16,'MONOCHROME1',0),(17,5,1,16,10,'MONOCHROME2',0),(3,7,3,8,8,'RGB',0),(9,2,3,8,8,'RGB',1),(31,17,3,8,8,'RGB',1),(160,9,1,16,16,'MONOCHROME2',0)]
    for i,args in enumerate(cases):
        w,h,spp,bps,stored,photo,planar=args
        a,raw=fixture(*args);arr,r=reference(a,spp,stored,photo)
        assert np.array_equal(arr,raw)
        rc,hdr,pix=decode(a)
        assert rc==1 and hdr[:2]==(w,h) and pix==r,(i,args,rc,hdr,pix[:24],r[:24])
        f=d/f'synthetic_{i}.dcm';f.write_bytes(a);paths.append(str(f))
        assert decode(a,4*w*h-1)[0]==2
        assert decode(a,budget=1)[0]==0
        for cut in {0,1,131,132,144,len(a)//2,len(a)-1}:
            assert decode(a[:cut])[0]==0;bad+=1
        for pos,val in [(128,0),(tagpos(a,2,0x10)+8,ord('9')),(tagpos(a,0x28,0x103)+8,1),(tagpos(a,0x7fe0,0x10)+8,255),(tagpos(a,0x28,0x102)+8,0xff)]:
            m=bytearray(a);m[pos]=val
            assert decode(bytes(m))[0]==0;bad+=1
        assert decode(a+b'\0')[0]==0;bad+=1
        for _ in range(25):
            m=bytearray(a);m[rng.randrange(len(m))]^=rng.randrange(1,256)
            rc,_,_=decode(bytes(m));assert rc in (0,1,2),rc;mut+=1
    # Deliberately unsupported medical presentation, signed samples, frames,
    # sequences, anonymized fake metadata only.
    from pydicom.sequence import Sequence
    from pydicom.dataset import Dataset
    args=cases[1]
    for setter in [lambda ds:setattr(ds,'WindowCenter',80),lambda ds:setattr(ds,'RescaleSlope',2),lambda ds:setattr(ds,'PixelPaddingValue',1),lambda ds:setattr(ds,'PixelRepresentation',1),lambda ds:setattr(ds,'NumberOfFrames','2'),lambda ds:setattr(ds,'ReferencedImageSequence',Sequence([Dataset()]))]:
        a,_=fixture(*args,extra=setter)
        assert decode(a)[0]==0;bad+=1
    # Actual encapsulated JPEG (synthetic pixels), not merely spoofed UID.
    from PIL import Image
    from pydicom.encaps import encapsulate
    from pydicom.uid import JPEGBaseline8Bit, ImplicitVRLittleEndian
    def compressed(ds):
        ds.file_meta.TransferSyntaxUID=JPEGBaseline8Bit
        image=Image.fromarray(np.arange(ds.Rows*ds.Columns,dtype=np.uint8).reshape(ds.Rows,ds.Columns))
        j=io.BytesIO();image.save(j,format='JPEG')
        ds.PixelData=encapsulate([j.getvalue()]);ds['PixelData'].is_undefined_length=True
    for setter in [compressed,lambda ds:setattr(ds.file_meta,'TransferSyntaxUID',ImplicitVRLittleEndian),lambda ds:ds.add_new((0x0011,0x1010),'LO','SYNTHETIC PRIVATE')]:
        a,_=fixture(*args,extra=setter)
        assert decode(a)[0]==0;bad+=1
    # odd 8-bit value field is padded, nonzero padding rejected.
    a,_=fixture(*cases[0]);m=bytearray(a);m[-1]=1;assert decode(bytes(m))[0]==0;bad+=1
    print(len(paths),'pydicom actual synthetic pixel arrays exact and independent SDR mapping; mutations',mut,'refusals',bad,'outcap/budget',len(paths))
    # Production cold/warm.
    appobj=d/'app.o';cobj=d/'check.o'
    S.run([NASM,'-f','elf64','-I',str(ROOT)+'/',str(ROOT/'tests/profile/probe.asm'),'-o',str(appobj)],cwd=ROOT,check=True)
    S.run(['cc','-O2','-pthread','-c',str(ROOT/'tests/profile/probe.c'),'-o',str(cobj)],check=True)
    def sym(*args):return {s.split()[-1] for s in S.check_output(['nm',*args],text=True).splitlines() if s.strip()}
    stubs=d/'stubs.c';stubs.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join('__attribute__((ms_abi)) uintptr_t '+n+'(void){abort();}' for n in sorted(sym('-u',str(appobj))-sym('--defined-only',str(cobj)))))
    app=d/'app';S.run(['cc','-O2','-pthread','-no-pie',str(cobj),str(stubs),str(appobj),'-o',str(app)],check=True)
    cache=d/'cache';cache.mkdir()
    S.run([str(app),str(cache),*paths],cwd=d,env=dict(os.environ,NAV_PROFILE='0'),check=True,timeout=120)
