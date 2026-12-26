"""KTX1 and KTX2 exact mip offsets, selected raw pixels, actual DecodeThumb
and cache. All images generated independently with distinct mip colors."""
from pathlib import Path
import tempfile,subprocess as S,struct as st,os,random,sys
from PIL import Image
R=Path(__file__).resolve().parents[2]
def run(*a,**kw): return S.run(list(map(str,a)),check=True,**kw)
def levels(w,h,n):
 out=[]
 for k in range(n):
  a=Image.new('RGBA',(w,h))
  a.putdata([((x*13+k*37)&255,(y*11+k*57)&255,(x^y^k*19)&255,(x*3+y*7+k*9)&255) for y in range(h) for x in range(w)])
  out.append(a);w=max(1,w//2);h=max(1,h//2)
 return out
def ktx1(images,order,count=None):
 im=images[0]
 raw=[a.tobytes('raw',order) for a in images]
 return b'\xabKTX 11\xbb\r\n\x1a\n'+st.pack('<13I',0x04030201,0x1401,1,{'RGBA':0x1908,'BGRA':0x80e1}[order],0x8058,0x1908,im.width,im.height,0,0,1,len(images) if count is None else count,0)+b''.join(st.pack('<I',len(a))+a for a in raw)
def ktx2(images,order,count=None):
 im=images[0];raw=[a.tobytes('raw',order) for a in images]
 channels=[0,1,2,15] if order=='RGBA' else [2,1,0,15]
 dfd=st.pack('<IIHH4B4B8B',92,0,2,88,1,1,1,0,0,0,0,0,4,0,0,0,0,0,0,0)+b''.join(st.pack('<HBBIII',i*8,7,c,0,0,255) for i,c in enumerate(channels))
 off=80+24*len(images);payload=off+len(dfd)
 idx=[]
 for k,a in enumerate(raw):
  at=payload+sum(len(b) for b in raw[k+1:]);idx.append(st.pack('<3Q',at,len(a),len(a)))
 return b'\xabKTX 20\xbb\r\n\x1a\n'+st.pack('<13I2Q',37 if order=='RGBA' else 44,1,im.width,im.height,0,0,1,len(raw) if count is None else count,0,off,92,0,0,0,0)+b''.join(idx)+dfd+b''.join(raw[::-1])
def select(images,target):
 src=images[0];best=src
 for a in images[1:]:
  if target and max(a.size)>=target and src.width*a.height==src.height*a.width: best=a
 return best
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as td:
  d=Path(td);cache=d/'cache';cache.mkdir();expected=[];bad=[]
  def emit(name,b):
   p=d/name;p.write_bytes(b);return p
  for ver,encoder in [(1,ktx1),(2,ktx2)]:
   for order in ['RGBA','BGRA']:
    for w,h,n,target,count in [(768,384,5,160,None),(768,384,5,64,None),(768,384,5,256,None),(321,201,4,64,None),(9,17,5,160,None),(1024,512,1,160,0),(7,1,3,2,None),(128,64,2,64,None)]:
     images=levels(w,h,n);name=f'k{ver}-{order}-{w}x{h}-{n}-{target}';f=emit(name+('.ktx' if ver==1 else '.ktx2'),encoder(images,order,count))
     sel=select(images,target);ref=d/(name+'.png');sel.save(ref)
     raw=d/(name+'.bgra');raw.write_bytes(sel.tobytes('raw','BGRA'));expected += [str(target),str(w),str(h),str(sel.width),str(sel.height),str(f),str(ref),str(raw)]
  # Every truncation except a complete file and malicious offsets.
  for ver,encoder in [(1,ktx1),(2,ktx2)]:
   im=levels(32,16,6);b=encoder(im,'RGBA')
   inv=[b[:i] for i in [0,1,4,7,11,12,16,32,55,63,64,67,68,79,80,87,104,195,len(b)-1]]
   inv += [b+b'\0']
   def mutate(off,fmt,v):
    a=bytearray(b);st.pack_into(fmt,a,off,v);inv.append(a)
   if ver==1:
    for off,val in [(36,0),(40,0),(36,262145),(56,7),(56,0xffffffff),(64,0),(64,0xffffffff),(64+4+32*16*4,4),(60,4),(44,1)]:mutate(off,'<I',val)
   else:
    for off,val in [(20,0),(24,0),(20,262145),(40,7),(40,0xffffffff),(48,104),(52,0),(56,4),(44,1),(28,1)]:mutate(off,'<I',val)
    for off,val in [(80,0),(80,0xffffffffffffffff),(80,81),(88,0),(96,0),(104,st.unpack_from('<Q',b,80)[0]),(104,st.unpack_from('<Q',b,104)[0]+4),(112,0),(120,0),(80+24*5,80),(88+24*5,1)]:mutate(off,'<Q',val)
   for a in inv:bad.append(str(emit(f'bad{len(bad)}.ktx',a)))
  sys.path.insert(0,str(Path(__file__).parent));from texture_bc import generate
  generate(d,emit,expected,bad)
  c=d/'test.c';c.write_text('#define main unused_main\n#include "'+str(R/'tests/profile/probe.c')+'"\n#undef main\n'+r"""
 #include <sys/mman.h>
 extern MS int DecodeModernTexture(void*,uint64_t,unsigned,void*);
 static uint8_t* guard(size_t n,void**base,size_t*total){size_t page=sysconf(_SC_PAGESIZE);size_t rounded=(n+page-1)/page*page;*total=rounded+2*page;*base=mmap(NULL,*total,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(*base!=MAP_FAILED);if(rounded)assert(!mprotect((char*)*base+page,rounded,PROT_READ|PROT_WRITE));return (uint8_t*)*base+page+rounded-n;}
 static uint8_t* readguard(char*f,size_t*l,void**base,size_t*total){FILE*fp=fopen(f,"rb");assert(fp);fseek(fp,0,SEEK_END);*l=ftell(fp);rewind(fp);uint8_t*buf=guard(*l,base,total);assert(fread(buf,1,*l,fp)==*l);fclose(fp);return buf;}
 int main(int argc,char**argv){
  generation=scanGen=1;qpcFreq=1000000000;hLog=0;BuildExtHash();cacheReady=dcCacheReady=1;
  snprintf(cacheDir,300,"%s/",argv[1]);int n=atoi(argv[2]);unsigned warm=0;
  for(int k=0;k<n;k++){
    char**p=argv+3+8*k;thumbSize=atoi(p[0]);unsigned w=atoi(p[1]),h=atoi(p[2]),ow=atoi(p[3]),oh=atoi(p[4]);
    char*path=p[5],*ref=p[6],*oracle=p[7];
    size_t len,total,rawlen,rawtotal,ot;void*base,*rawbase,*ob;uint8_t*buf=readguard(path,&len,&base,&total),*raw=readguard(oracle,&rawlen,&rawbase,&rawtotal),*out=guard(rawlen,&ob,&ot),*wk=malloc(2<<20);
    assert(rawlen==ow*oh*4);uint8_t info[128]={0};p64(info,16,(uintptr_t)out);p64(info,24,(uintptr_t)wk);p64(info,32,2<<20);p64(info,48,rawlen);
    int rc=DecodeModernTexture(buf,len,thumbSize,info);
    if(rc!=1||g32(info,0)!=w||g32(info,4)!=h||g32(info,8)!=ow||g32(info,12)!=oh||memcmp(out,raw,rawlen)){fprintf(stderr,"raw mismatch %s rc=%d dims %u/%u %u/%u expected %u/%u %u/%u\n",path,rc,g32(info,0),g32(info,4),g32(info,8),g32(info,12),w,h,ow,oh);abort();}
    memset(info,0,sizeof info);p64(info,16,(uintptr_t)out);p64(info,48,rawlen-1);assert(DecodeModernTexture(buf,len,thumbSize,info)==2);
    munmap(base,total);munmap(rawbase,rawtotal);munmap(ob,ot);free(wk);
    // Targets below application-supported minimum exercise only raw decoder.
    if(thumbSize<32)continue;
    for(int pass=0;pass<2;pass++){
     struct B*bs[2]={0};
     for(int j=0;j<2;j++){
      char*f=j?path:ref;struct stat st;assert(!stat(f,&st));uint8_t e[384]={0};
      strcpy((char*)e+32,f);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(f));
      bs[j]=TestDecode(e,0);if(!bs[j]){fprintf(stderr,"DecodeThumb refused %s diag=%u/%u\n",f,g32(e,348),g32(e,368));abort();}
      if(j&&!pass){assert(g32(e,320)==w&&g32(e,324)==h);}
      if(!pass)TestStore(e);else{assert(g32(e,336)=='C');warm++;}
     }
     if(bs[0]->w!=bs[1]->w||bs[0]->h!=bs[1]->h||memcmp(bs[0]->p,bs[1]->p,bs[0]->w*bs[0]->h*4)){fprintf(stderr,"thumbnail mismatch %s size %ux%u vs %ux%u\n",path,bs[0]->w,bs[0]->h,bs[1]->w,bs[1]->h);abort();}
     DeleteObject(bs[0]);DeleteObject(bs[1]);
    }
  }
  for(int k=3+n*8;k<argc;k++){
   size_t len,total,ot;void*base,*ob;uint8_t*buf=readguard(argv[k],&len,&base,&total),*out=guard(2<<20,&ob,&ot);
   uint8_t info[128]={0};p64(info,16,(uintptr_t)out);p64(info,48,2<<20);int rc=DecodeModernTexture(buf,len,160,info);
   if(rc!=0&&rc!=4){fprintf(stderr,"unexpected rc %d on %s\n",rc,argv[k]);abort();}munmap(base,total);munmap(ob,ot);
  }
  printf("PASS %d raw mip/capacity cases, %u cold/warm exact bitmaps, %d invalid refused with guard pages.\n",n,warm,argc-3-n*8);
 }
 """)
  a=d/'test.asm';a.write_text('global DecodeModernTexture\n%include "tests/profile/probe.asm"\n')
  o=d/'a.o';co=d/'c.o';run('nasm','-f','elf64','-I',str(R)+'/',a,'-o',o,cwd=R)
  run('cc','-O2','-pthread','-c',c,'-o',co)
  def names(*args):return {l.split()[-1] for l in S.check_output(['nm',*map(str,args)],text=True).splitlines() if l.strip()}
  stub=d/'stub.c';stub.write_text('#include <stdlib.h>\n'+'\n'.join(f'__attribute__((ms_abi)) void {x}(void){{abort();}}' for x in names('-u',o)-names('--defined-only',co)))
  run('cc','-O2','-pthread','-no-pie',co,stub,o,'-o',d/'test')
  run(d/'test',cache,len(expected)//8,*expected,*bad)
