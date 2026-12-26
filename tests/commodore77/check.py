"""Generated legal input; independent pixel oracle and RECOIL cross-check.
Real DecodeThumb cold/warm via production assembly and Win32 shims."""
from pathlib import Path
import tempfile,subprocess as S,random,struct,os
from PIL import Image
R=Path(__file__).resolve().parents[2];rng=random.Random(222)
def run(*a,**kw): return S.run(list(map(str,a)),check=True,**kw)
def png(p,im):im.save(p)
with tempfile.TemporaryDirectory() as t:
 d=Path(t);cache=d/'cache';cache.mkdir();groups=[];bad=[]
 def fixture(name,blob,pix,w,h):
  p=d/name;p.write_bytes(blob);ref=p.with_suffix(p.suffix+'.png');im=Image.frombytes('RGBA',(w,h),pix);im.save(ref);Path(str(p)+'.bgra').write_bytes(im.tobytes('raw','BGRA'));groups.append([ref,p])
  # Independent nearest-neighbour policy for pixel art. Do not compare
  # original PNG DecodeThumb (bilinear above 128) with a retro nearest path.
  k=min(160//w,160//h)
  tw,th=(w*k,h*k) if k>1 else ((160,max(1,h*160//w)) if w>=h else (max(1,w*160//h),160))
  raw=im.tobytes('raw','BGRA');out=bytearray()
  for y in range(th):
   for x in range(tw):
    sy=(2*y+1)*h//(2*th);sx=(2*x+1)*w//(2*tw);off=4*(sy*w+sx);out+=raw[off:off+4]
  Path(str(p)+'.thumb').write_bytes(struct.pack('<II',tw,th)+out)
  return p
 def rgba(bits):return bytes(k for b in bits for k in (255*b,255*b,255*b,255))
 bit=bytes(rng.randrange(256) for _ in range(8000))
 pix=rgba((bit[(y//8)*320+(x//8)*8+y%8]>>(7-x%8))&1 for y in range(200) for x in range(320))
 for ext in ('hbm','hir','hpi','fgs'):fixture('hi.'+ext,b'\0\x20'+bit,pix,320,200)
 for w,h in [(13,7),(640,400)]:
  stride=(w+7)//8;raw=bytes(rng.randrange(256) for _ in range(stride*h))
  pix=rgba((raw[y*stride+x//8]>>(7-x%8))&1 for y in range(h) for x in range(w))
  hd=b'BM\xcb'+bytes([2])+struct.pack('>HH',w,h)
  fixture(f'v2-{w}.vbm',hd+bytes(x^255 for x in raw),pix,w,h)
  codes=bytes([0x31,0x8c,0x39,0xcc,0x9c]);head=hd[:3]+b'\x03'+hd[4:]
  fixture(f'v3-{w}.bm',head+b'\x00'+codes+b'\0\0\0\4TEST'+raw,pix,w,h)
  # exercise all repeat codes and escaped marker literals as well
  pattern=bytes([0,0,255,255,0,0,0,255,255,255,0x31,0xcc])
  enc=bytes([0xcc,0x9c,0x8c,3,0x39,3,0x31,0x31,1,0x31,0xcc,1])
  w,h=96,1;head=b'BM\xcb\x03'+struct.pack('>HH',w,h)
  fixture(f'v3-rle-{stride}.vbm',head+b'\x01'+codes+b'\0'*4+enc,rgba((pattern[x//8]>>(7-x%8))&1 for x in range(96)),w,h)
 palette=[0x000000,0xffffff,0x68372b,0x70a4b2,0x6f3d86,0x588d43,0x352879,0xb8c76f,0x6f4f25,0x433900,0x9a6759,0x444444,0x6c6c6c,0x9ad284,0x6c5eb5,0x959595]
 colors=[tuple(k.to_bytes(3,'big'))+(255,) for k in palette]
 screen=bytes(rng.randrange(256) for _ in range(1000));color=bytes(rng.randrange(16) for _ in range(1000));bg=5
 raw=bit+screen+color+bytes([bg])+bytes(256)
 def amica(raw):
  out=bytearray(b'\x00\x40');i=0
  while i<len(raw):
   j=i+1
   while j<len(raw) and j-i<255 and raw[i]==raw[j]:j+=1
   if j-i>=3 or raw[i]==0xc2:out.extend((0xc2,j-i,raw[i]))
   else:out.extend(raw[i:j])
   i=j
  return bytes(out)+b'\xc2\x00'
 def rgb(x,y):
  idx=(y//8)*40+x//8;v=(bit[idx*8+y%8]>>(6-2*((x%8)//2)))&3
  return colors[(bg,screen[idx]>>4,screen[idx]&15,color[idx])[v]]
 pix=bytes(k for y in range(200) for x in range(320) for k in rgb(x,y))
 fixture('amica.ami',amica(raw),pix,320,200)
 fixture('picasso.p64',b'\x00\x18'+color+bytes(24)+screen+bytes(23)+bytes([bg])+bit,pix,320,200)
 # P4I: independent cell-index source model, palette from TED hardware specs.
 import math
 volt=(2.4,2.55,2.7,2.9,3.3,3.6,4.1,4.8)
 phase=(0,0,103,283,53,241,347,167,129,148,195,83,265,323,23,213)
 ted=[]
 for Y in volt:
  for hue,theta in enumerate(phase):
   y=(Y-2)/2.8;u=.15*math.cos(math.radians(theta)) if hue>1 else 0;v=.15*math.sin(math.radians(theta)) if hue>1 else 0
   ted.append((0,0,0,255) if hue==0 else tuple(max(0,min(255,round(a*255))) for a in (y+1.14*v,y-.395*u-.581*v,y+2.03*u))+(255,))
 tedpal=d/'ted-pal.vpl';tedpal.write_text('\n'.join(' '.join(f'{v:02x}' for v in x[:3])+' 0' for x in ted)+'\n')
 for i,(address,multi) in enumerate([(0x1800,False),(0x7800,False),(0x7800,True),(0x7800,True)]):
  lum=bytes(rng.randrange(256) for _ in range(1000));col=bytes(rng.randrange(256) for _ in range(1000));b0,b3=rng.randrange(128),rng.randrange(128)
  b=bytearray(struct.pack('<H',address)+lum+bytes(24)+col+bytes(24)+bit)
  if multi:b[1020:1024]=b'MULT';b[1024:1026]=bytes((((b3&15)<<4)|(b3>>4),((b0&15)<<4)|(b0>>4)))
  pix=bytearray()
  for y in range(200):
   for x in range(320):
    n=(y//8)*40+x//8;raw=bit[n*8+y%8];attr0=(lum[n]>>4&7)*16+(col[n]&15);attr1=(lum[n]&7)*16+(col[n]>>4)
    code=(b0,attr1,attr0,b3)[(raw>>(6-2*(x%8//2)))&3] if multi else (attr0,attr1)[(raw>>(7-x%8))&1]
    pix.extend(ted[code])
  p=fixture(f'ted{i}.p4i',bytes(b),bytes(pix),320,200)
  for j,mut in enumerate([bytes([0,8])+bytes(b[2:]), bytes(b)+b'\0']):
   q=d/f'tedbad-{i}-{j}.p4i';q.write_bytes(mut);bad.append(q)
 # RECOIL executable is a separately installed test oracle, not bundled.
 recoil=os.environ.get('RECOIL','/tmp/at76-oracle/app/usr/bin/recoil2png')
 pal=d/'pepto.vpl';pal.write_text('\n'.join(' '.join(f'{v:02x}' for v in k.to_bytes(3,'big'))+' 0' for k in palette)+'\n')
 if os.environ.get('NO_EXTERNAL_RECOIL')=='1':print('NOTICE: external RECOIL not available; source raster comparison and pipeline only')
 else:
  for ref,p in groups:
   out=d/'oracle.png'
   opts=['-p',tedpal] if p.suffix=='.p4i' else (['-p',pal] if p.suffix in ('.ami','.p64') else [])
   rr=S.run([recoil,*map(str,opts),'-o',str(out),str(p)],capture_output=True,text=True)
   assert rr.returncode==0,(p.name,rr.stderr)
   with Image.open(ref) as a,Image.open(out) as b:
    assert a.size==b.size,(p.name,a.size,b.size)
    assert a.convert('RGB').tobytes()==b.convert('RGB').tobytes(),p.name
   print('RECOIL exact',p.name)
 for ref,p in groups:
  b=p.read_bytes()
  for i in [0,1,2,3,7,8,17,len(b)-1]:
   if i>=len(b):continue
   f=d/(str(len(bad))+p.suffix);f.write_bytes(b[:i]);bad.append(f)
 c=d/'test.c';c.write_text('#define main unused_main\n#include "'+str(R/'tests/profile/probe.c')+'"\n#undef main\n'+r"""
#include <sys/mman.h>
extern MS int DecodeCommodore77(void*,uint64_t,unsigned,void*,const char*);
static uint8_t* guard(size_t n,void**base,size_t*total){size_t page=sysconf(_SC_PAGESIZE);size_t rounded=(n+page-1)/page*page;*total=rounded+2*page;*base=mmap(NULL,*total,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(*base!=MAP_FAILED);if(rounded)assert(!mprotect((char*)*base+page,rounded,PROT_READ|PROT_WRITE));return (uint8_t*)*base+page+rounded-n;}

int main(int argc,char**argv){
 generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=0;BuildExtHash();cacheReady=dcCacheReady=1;
 snprintf(cacheDir,300,"%s/",argv[1]);int n=atoi(argv[2]);
 for(int pass=0;pass<2;pass++)for(int k=0;k<n;k+=2){
   char*f=argv[4+k];struct stat st;assert(!stat(f,&st));uint8_t e[384]={0};
   assert(TestRoute(f)!=0);strcpy((char*)e+32,f);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,160);p32(e,296,generation);p32(e,4,TestRoute(f));
   struct B*b=TestDecode(e,0);if(!b){fprintf(stderr,"DecodeThumb refused %s diag=%u/%u\n",f,g32(e,348),g32(e,368));abort();}
   char name[512];snprintf(name,sizeof name,"%s.thumb",f);FILE*fp=fopen(name,"rb");assert(fp);uint32_t dims[2];assert(fread(dims,4,2,fp)==2);
   if(b->w!=dims[0]||b->h!=dims[1]){fprintf(stderr,"dimensions mismatch %s %dx%d vs %dx%d\n",f,b->w,b->h,dims[0],dims[1]);abort();}
   for(size_t j=0;j<(size_t)b->w*b->h*4;j++)if(fgetc(fp)!=b->p[j]){fprintf(stderr,"nearest reference mismatch %s offset %zu\n",f,j);abort();}
   assert(fgetc(fp)==EOF);fclose(fp);
   if(!pass)TestStore(e);else assert(g32(e,336)=='C');
   DeleteObject(b);
 }
 for(int k=4;k<argc;k+=(k<2+n?2:1)){
  FILE*fp=fopen(argv[k],"rb");assert(fp);fseek(fp,0,SEEK_END);size_t l=ftell(fp);rewind(fp);
  void *base;size_t total;uint8_t*buf=guard(l,&base,&total);assert(fread(buf,1,l,fp)==l);fclose(fp);
  uint8_t*out=malloc(2<<20),*wk=malloc(2<<20),info[128]={0};
  p64(info,16,(uintptr_t)out);p64(info,24,(uintptr_t)wk);p64(info,32,2<<20);p64(info,48,2<<20);
  int rc=DecodeCommodore77(buf,l,160,info,strrchr(argv[k],'.')+1);
  if(k<3+n){
    assert(rc==1);char b[512];snprintf(b,sizeof b,"%s.bgra",argv[k]);fp=fopen(b,"rb");assert(fp);fseek(fp,0,SEEK_END);size_t nb=ftell(fp);rewind(fp);
    assert(nb==(size_t)g32(info,8)*g32(info,12)*4);for(size_t i=0;i<nb;i++)assert(fgetc(fp)==out[i]);fclose(fp);
    memset(info,0,sizeof info);p64(info,16,(uintptr_t)out);p64(info,24,(uintptr_t)wk);p64(info,32,2<<20);p64(info,48,nb-1);
    assert(DecodeCommodore77(buf,l,160,info,strrchr(argv[k],'.')+1)==2);
  }else if(rc!=0){fprintf(stderr,"unexpected rc %d on %s\n",rc,argv[k]);abort();}
  munmap(base,total);free(out);free(wk);
 }
 printf("PASS %d pairs cold and warm; pixel exact; malformed input refused\n",n/2);
}
""")
 a=d/'test.asm';a.write_text('global DecodeCommodore77\n%include "tests/profile/probe.asm"\n')
 o=d/'a.o';co=d/'c.o';run('nasm','-f','elf64','-I',str(R)+'/',a,'-o',o,cwd=R)
 run('cc','-O2','-pthread','-c',c,'-o',co)
 def names(*args):return {l.split()[-1] for l in S.check_output(['nm',*map(str,args)],text=True).splitlines() if l.strip()}
 stub=d/'stub.c';stub.write_text('#include <stdlib.h>\n'+'\n'.join(f'__attribute__((ms_abi)) void {x}(void){{abort();}}' for x in names('-u',o)-names('--defined-only',co)))
 run('cc','-O2','-pthread','-no-pie',co,stub,o,'-o',d/'test')
 paths=[p for g in groups for p in g]
 run(d/'test',cache,len(paths),*paths,*bad)
