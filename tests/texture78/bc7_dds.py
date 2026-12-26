"""Actual native DDS BC7 route; independent Pillow DDS decoder, guard pages,
mixed block modes and clipped edges, alpha declarations, cold/warm cache."""
from pathlib import Path
import tempfile,subprocess as S,random,struct as st,os,io,sys
from PIL import Image
sys.path.insert(0,str(Path(__file__).parent));from bc7_block import make,make_any,dds
from bc4_signed_palette import palette
R=Path(__file__).resolve().parents[2];rng=random.Random(851)
def run(*a,**kw): return S.run(list(map(str,a)),check=True,**kw)
with tempfile.TemporaryDirectory() as td:
 d=Path(td);cache=d/'cache';cache.mkdir();expected=[];bad=[]
 def emit(name,b):
  p=d/name;p.write_bytes(b);return p
 for dx in (98,99):
  for w,h in [(4,4),(7,5),(128,96),(320,180)]:
   for alpha in (1,3,0):
    blocks=[]
    for i in range(((w+3)//4)*((h+3)//4)):
     mode=i%8 if w*h>16 else (w+h+alpha+dx)%8;blocks.append(make_any(mode))
    blob=bytearray(dds(w,h,b''.join(blocks),dx));st.pack_into('<I',blob,144,alpha)
    name=f'bc7-{dx}-{w}x{h}-a{alpha}';f=emit(name+'.dds',blob)
    im=Image.open(io.BytesIO(blob)).convert('RGBA')
    if alpha==3:im.putalpha(255)
    ref=d/(name+'.png');im.save(ref);raw=d/(name+'.bgra');raw.write_bytes(im.tobytes('raw','BGRA'))
    expected += [str(alpha),str(w),str(h),str(f),str(ref),str(raw)]
 for dx in (98,99):
  for mode in range(8):
   w,h,alpha=4,4,1;blob=dds(w,h,make_any(mode),dx)
   name=f'bc7-{dx}-mode{mode}';f=emit(name+'.dds',blob);im=Image.open(io.BytesIO(blob)).convert('RGBA')
   ref=d/(name+'.png');im.save(ref);raw=d/(name+'.bgra');raw.write_bytes(im.tobytes('raw','BGRA'))
   expected += [str(alpha),str(w),str(h),str(f),str(ref),str(raw)]
 # New BC4/5 signed, independent normalized rational oracle for every pixel.
 def channel(a,b):
  indices=rng.getrandbits(48)
  return bytes([a&255,b&255])+indices.to_bytes(6,'little'),[palette(a,b)[(indices>>(3*i))&7] for i in range(16)]
 for kind in (4,5):
  for w,h in [(4,4),(7,5),(128,96),(320,180)]:
   for old in (False,True):
    payload=[];im=Image.new('RGBA',(w,h))
    for by in range((h+3)//4):
     for bx in range((w+3)//4):
      endpoints=[(-128,-127),(-127,-128),(127,-128),(-128,127),(0,0)]
      a,b=endpoints[(bx+by)%5] if bx<5 and by==0 else (rng.randrange(-128,128),rng.randrange(-128,128))
      p,v=channel(a,b);payload.append(p)
      if kind==5:
       p,g=channel(b,a);payload.append(p)
      for j in range(16):
       x,y=4*bx+j%4,4*by+j//4
       if x<w and y<h:im.putpixel((x,y),(v[j],v[j],v[j],255) if kind==4 else (v[j],g[j],0,255))
    blob=bytearray(dds(w,h,b''.join(payload),81 if kind==4 else 84))
    if old:blob=blob[:128]+blob[148:];blob[84:88]=f'BC{kind}S'.encode()
    name=f'bc{kind}-signed-{w}x{h}-{old}';f=emit(name+'.dds',blob);ref=d/(name+'.png');im.save(ref);raw=d/(name+'.bgra');raw.write_bytes(im.tobytes('raw','BGRA'))
    expected += ['1',str(w),str(h),str(f),str(ref),str(raw)]
 # Signed formats must reject cube, volume, array and truncated blocks.
 for kind in (4,5):
  b=dds(7,5,bytes(4*(8 if kind==4 else 16)),81 if kind==4 else 84)
  for off,val in [(132,4),(136,4),(140,2),(24,2),(112,0x200000),(112,0x200),(80,0)]:
   a=bytearray(b);st.pack_into('<I',a,off,val);bad.append(str(emit(f'bad{len(bad)}.dds',a)))
  bad.append(str(emit(f'bad{len(bad)}.dds',b[:-1])))
  a=bytearray(b[:128]+b[148:]);a[84:88]=f'BC{kind}S'.encode()
  for off,val in [(24,2),(112,0x200000),(112,0x200)]:
   c=bytearray(a);st.pack_into('<I',c,off,val);bad.append(str(emit(f'bad{len(bad)}.dds',c)))
 # Reserved 8 unsupported anywhere in a file.
 for mode in (8,):
  b=dds(8,4,make(6)+bytes([0 if mode==8 else 1<<mode])+bytes(15))
  bad.append(str(emit(f'bad{len(bad)}.dds',b)))
 b=dds(7,5,b''.join(make(6) for _ in range(4)))
 for i in [0,1,2,3,4,76,127,128,147,148,149,len(b)-1]:
  # F2 historical signature sniff may identify unknown/no image as rc4.
  bad.append(str(emit(f'bad{len(bad)}.dds',b[:i])))
 for off,val in [(16,0),(12,0),(16,262145),(132,2),(132,4),(136,4),(140,2),(144,2),(144,4),(144,256),(112,0x200000),(112,0x200)]:
  a=bytearray(b);st.pack_into('<I',a,off,val);bad.append(str(emit(f'bad{len(bad)}.dds',a)))
 c=d/'test.c';c.write_text('#define main unused_main\n#include "'+str(R/'tests/profile/probe.c')+'"\n#undef main\n'+r"""
#include <sys/mman.h>
extern MS int DecodeFormats2Native(void*,uint64_t,unsigned,void*);
static uint8_t* guard(size_t n,void**base,size_t*total){size_t page=sysconf(_SC_PAGESIZE);size_t rounded=(n+page-1)/page*page;*total=rounded+2*page;*base=mmap(NULL,*total,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(*base!=MAP_FAILED);if(rounded)assert(!mprotect((char*)*base+page,rounded,PROT_READ|PROT_WRITE));return (uint8_t*)*base+page+rounded-n;}
static uint8_t* readguard(char*f,size_t*l,void**base,size_t*total){FILE*fp=fopen(f,"rb");assert(fp);fseek(fp,0,SEEK_END);*l=ftell(fp);rewind(fp);uint8_t*buf=guard(*l,base,total);assert(fread(buf,1,*l,fp)==*l);fclose(fp);return buf;}
int main(int argc,char**argv){
 generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=0;BuildExtHash();cacheReady=dcCacheReady=1;
 snprintf(cacheDir,300,"%s/",argv[1]);int n=atoi(argv[2]);unsigned warm=0;
 for(int k=0;k<n;k++){
   char**p=argv+3+6*k;int alpha=atoi(p[0]);unsigned w=atoi(p[1]),h=atoi(p[2]);char*path=p[3],*ref=p[4],*oracle=p[5];
   size_t len,total,rawlen,rawtotal,ot;void*base,*rawbase,*ob;uint8_t*buf=readguard(path,&len,&base,&total),*raw=readguard(oracle,&rawlen,&rawbase,&rawtotal),*out=guard(rawlen,&ob,&ot);
   assert(rawlen==w*h*4);uint8_t info[128]={0};p64(info,16,(uintptr_t)out);p64(info,48,rawlen);
   int rc=DecodeFormats2Native(buf,len,thumbSize,info);
   if(rc!=1||g32(info,0)!=w||g32(info,4)!=h||g32(info,8)!=w||g32(info,12)!=h||memcmp(out,raw,rawlen)){fprintf(stderr,"raw mismatch %s rc=%d dims %u/%u\n",path,rc,g32(info,0),g32(info,4));abort();}
   memset(info,0,sizeof info);p64(info,16,(uintptr_t)out);p64(info,48,rawlen-1);assert(DecodeFormats2Native(buf,len,thumbSize,info)==2);
   munmap(base,total);munmap(rawbase,rawtotal);munmap(ob,ot);
   if(alpha==0)continue; // Unknown alpha kept raw without claiming straight-alpha display.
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
 for(int k=3+n*6;k<argc;k++){
  size_t len,total,ot;void*base,*ob;uint8_t*buf=readguard(argv[k],&len,&base,&total),*out=guard(2<<20,&ob,&ot);
  uint8_t info[128]={0};p64(info,16,(uintptr_t)out);p64(info,48,2<<20);int rc=DecodeFormats2Native(buf,len,160,info);
  if(rc!=0&&rc!=4){fprintf(stderr,"unexpected rc %d on %s\n",rc,argv[k]);abort();}munmap(base,total);munmap(ob,ot);
 }
 printf("PASS %d raw DDS BC7 + signed BC4/5 capacity cases, %u bitmap cold+warm exact, %d invalid refused with guard pages.\n",n,warm,argc-3-n*6);
}
""")
 a=d/'test.asm';a.write_text('global DecodeFormats2Native\n%include "tests/profile/probe.asm"\n')
 o=d/'a.o';co=d/'c.o';run('nasm','-f','elf64','-I',str(R)+'/',a,'-o',o,cwd=R)
 run('cc','-O2','-pthread','-c',c,'-o',co)
 def names(*args):return {l.split()[-1] for l in S.check_output(['nm',*map(str,args)],text=True).splitlines() if l.strip()}
 stub=d/'stub.c';stub.write_text('#include <stdlib.h>\n'+'\n'.join(f'__attribute__((ms_abi)) void {x}(void){{abort();}}' for x in names('-u',o)-names('--defined-only',co)))
 run('cc','-O2','-pthread','-no-pie',co,stub,o,'-o',d/'test')
 run(d/'test',cache,len(expected)//6,*expected,*bad)
