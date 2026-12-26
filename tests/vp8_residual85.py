"""Windows / AVX2. NASM + MSVC LINK, Python + NumPy for independent oracle; no runtime dependency."""
from pathlib import Path
import tempfile, os, subprocess, ctypes, numpy as np
root=Path(__file__).resolve().parents[1]
src=(root/'vp8.inc').read_text(encoding='utf-8')
macros=src[src.index('%macro V85_ADD_CLIP4'):src.index('Vp8PredictSub:')]
# Batch all (unsigned predictor byte, signed residual word) pairs in native code.
code="bits 64\ndefault rel\n"+macros+'''
section .text
global kernel
kernel:
    push rbx
    test r9,r9
    jz .done
.loop:
    lea rbx,[rdx+524]
    vmovdqu xmm0,[rcx]
    V85_ADD_CLIP4 rbx
    vmovdqu [r8],xmm0
    add rcx,16
    add rdx,32
    add r8,16
    dec r9
    jnz .loop
.done:
    pop rbx
    ret
global oneblock
oneblock:
    push rbp
    mov rbp,rsp
    sub rsp,624
    mov [rbp-572],rcx
    mov [rbp-580],rdx
    mov qword [rbp-588],0
    mov qword [rbp-596],0
    vmovdqu ymm0,[r8]
    vmovdqu [rbp-524],ymm0
    call Vp8AddResidue
    leave
    ret
'''+src[src.index('Vp8AddResidue:'):src.index('; Vp8LoopFilterAll',src.index('Vp8AddResidue:'))]
with tempfile.TemporaryDirectory() as td:
    import sys
    p=Path(td);(p/'k.asm').write_text(code,encoding='utf-8')
    subprocess.run([os.environ.get('NASM','nasm'),'-f','win64','k.asm','-o','k.obj'],cwd=p,check=True)
    subprocess.run([os.environ.get('LINK85','link'),'/nologo','/dll','/noentry','/machine:x64','/nodefaultlib','/export:kernel','/export:oneblock','/out:k.dll','k.obj'],cwd=p,check=True)
    dll=ctypes.CDLL(str(p/'k.dll'));ptr=ctypes.c_void_p
    dll.kernel.argtypes=[ptr,ptr,ptr,ctypes.c_size_t];dll.kernel.restype=None
    dll.oneblock.argtypes=[ptr,ctypes.c_size_t,ptr];dll.oneblock.restype=None
    vals=np.arange(-32768,32768,dtype=np.int16);res=np.empty(65536,dtype=np.uint8)
    for v in range(256):
        pred=np.full(65536,v,dtype=np.uint8)
        dll.kernel(pred.ctypes.data,vals.ctypes.data,res.ctypes.data,4096)
        np.testing.assert_array_equal(res,np.clip(vals.astype(np.int32)+v,0,255).astype(np.uint8))
    rng=np.random.default_rng(5400)
    for pitch in range(4,77):
        for off in range(32):
            a=rng.integers(0,256,off+4*pitch+17,dtype=np.uint8)
            expect=a.copy();resid=rng.integers(-32768,32768,16,dtype=np.int16)
            for y in range(4):
                sl=slice(off+y*pitch,off+y*pitch+4)
                expect[sl]=np.clip(a[sl].astype(np.int32)+resid[y*4:y*4+4],0,255)
            dll.oneblock(a.ctypes.data+off,pitch,resid.ctypes.data)
            np.testing.assert_array_equal(a,expect)
    # Windows does not allow deleting a loaded DLL.
    import _ctypes
    _ctypes.FreeLibrary(dll._handle)
print('PASS: 16777216 pixel sums exact, 2336 strided blocks and padding exact')
