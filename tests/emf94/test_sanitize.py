from pathlib import Path as P
import os,subprocess as S,tempfile,random,struct,hashlib
from fixtures import classic,records,bad_cases
R=P(__file__).resolve().parents[2];nasm=os.environ.get('NASM','nasm')
def verify(out,src):
    h=struct.unpack_from('<II',out);assert h[0]==1
    assert struct.unpack_from('<I',out,48)[0]==len(out)
    rr=list(records(out));assert len(rr)==struct.unpack_from('<I',out,52)[0] and rr[-1][0]==14
    assert not any(t==70 for t,i,n in rr)
    for t,i,n in rr:
       if t==82:assert n==332 and out[i+104:i+332]==bytes(228)
    assert out[:48]==src[:48] and out[56:h[1]]==src[56:h[1]]
with tempfile.TemporaryDirectory(prefix='emf94-guard-') as name:
 d=P(name);exe=d/'sanitize';obj=d/'sanitize.o';S.run([nasm,'-f','elf64','-I',str(R)+'/',str(R/'tests/emf94/sanitize.asm'),'-o',str(obj)],cwd=R,check=True);S.run(['cc','-O2','-Wall','-Wextra','-no-pie',str(R/'tests/emf94/sanitize.c'),str(obj),'-o',str(exe)],check=True)
 inp=d/'case.emf';out=d/'safe.emf'
 def run(b,expect=None,tail=1):
    inp.write_bytes(b);out.unlink(missing_ok=True)
    r=S.check_output([str(exe),str(inp),str(out),str(tail)],text=True,timeout=2);v=list(map(int,r.split()));assert v[0] in [0,1,4],v
    if expect is not None:assert (v[0]==1)==expect, (v,expect)
    if v[0]==1:assert out.exists();safe=out.read_bytes();assert v[1]==len(safe);verify(safe,b);return safe
    assert not out.exists();return None
 valid=[classic(),classic(dual=True),classic(headsize=88,extended=False),classic(w=160,h=800,textvalue='TEST',extended=False),classic(textvalue='Élan ☃ 😀')]
 assert run(valid[0],True)==run(valid[1],True) # dual state comments produce same sanitized EMF
 for b in valid:
    assert run(b,True,0)==run(b,True,1)
 base=valid[0];bad=bad_cases(base)
 dual=valid[1];t,pos,n=next(q for q in records(dual) if q[0]==70)
 for nm,off,val,fmt in [('emfplus-only',pos+18,0,'H'),('plus-unknown-drawing',pos+16,0x401c,'H'),('plus-truncated',pos+20,0xffffffff,'I'),('plus-comment-oob',pos+8,0xffffffff,'I'),('plus-signature-invalid',pos+12,0,'I')]:
    a=bytearray(dual);struct.pack_into('<'+fmt,a,off,val);bad[nm]=bytes(a)
 for nm,b in bad.items():run(b,False,0);run(b,False,1)
 for n in range(len(base)):run(base[:n],False,n&1)
 rng=random.Random(94063);accepted=0
 for i in range(500):
    a=bytearray(rng.choice(valid));j=rng.randrange(len(a));a[j]^=1<<rng.randrange(8)
    accepted+=run(bytes(a),None,i&1) is not None
 print('PASS 5 synthetic EMF variants both guard placements; dual stripped equals classic;',len(bad),'named refusals twice;',len(base),'truncations; 500 bit mutations parser-only (accepted structurally valid',accepted,')')
