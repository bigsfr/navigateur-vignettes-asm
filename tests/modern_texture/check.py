"""Freshly generated, freely redistributable fixtures. Compare actual GUI bitmap
against existing PNG route for the same independent Pillow-generated RGBA pixels.
Also compare raw BGRA directly; rejected inputs must return zero, never placeholders."""
from pathlib import Path
import tempfile,subprocess as S,io,struct as st,os
from PIL import Image
R=Path(__file__).resolve().parents[2]
def run(*a,**kw): return S.run(list(map(str,a)),check=True,**kw)
def png(im):
 b=io.BytesIO();im.save(b,format='PNG');return b.getvalue()
def pvr(im,order):
 return st.pack('<II4s4s9I',0x03525650,0,order.lower().encode(),bytes([8]*4),1,0,im.height,im.width,1,1,1,1,0)+im.tobytes('raw',order)
def ktx(im,order):
 raw=im.tobytes('raw',order);return b'\xabKTX 11\xbb\r\n\x1a\n'+st.pack('<14I',0x04030201,0x1401,1,{'RGBA':0x1908,'BGRA':0x80e1}[order],0x8058,0x1908,im.width,im.height,0,0,1,1,0,len(raw))+raw
def ktx2(im,order):
 raw=im.tobytes('raw',order)
 channels=[0,1,2,15] if order=='RGBA' else [2,1,0,15]
 dfd=st.pack('<IIHH4B4B8B',92,0,2,88,1,1,1,0,0,0,0,0,4,0,0,0,0,0,0,0)+b''.join(st.pack('<HBBIII',i*8,7,c,0,0,255) for i,c in enumerate(channels))
 return b'\xabKTX 20\xbb\r\n\x1a\n'+st.pack('<13I5Q',37 if order=='RGBA' else 44,1,im.width,im.height,0,0,1,1,0,104,92,0,0,0,0,196,len(raw),len(raw))+dfd+raw
def icon(parts):
 chunks=b''.join(t+st.pack('>I',len(buf)+8)+buf for t,buf in parts);return b'icns'+st.pack('>I',len(chunks)+8)+chunks
with tempfile.TemporaryDirectory() as td:
 d=Path(td);cache=d/'cache';cache.mkdir()
 im=Image.new('RGBA',(128,128));im.putdata([((x*13)&255,(y*11)&255,(x^y)&255,(x*3+y*7)&255) for y in range(128) for x in range(128)])
 paths=[]
 def fixture(name,b):
  f=d/name;f.write_bytes(b);return f
 paths.append(fixture('ref.png',png(im)))
 for order in ['RGBA','BGRA']:
  paths+=[fixture(order+'.ktx',ktx(im,order)),fixture(order+'.pvr',pvr(im,order)),fixture(order+'.ktx2',ktx2(im,order))]
 paths+=[fixture('ref.icns',icon([(b'icp4',png(im.resize((16,16)))),(b'ic07',png(im))]))]
 invalid=[pvr(im,'RGBA')[:-1],ktx(im,'RGBA')[:-1],pvr(im,'RGBA')[:4],icon([(b'icp4',png(im))]),icon([(b'icp4',b'JP2')]),b'icns\x00\x00\x00\x10abcd\x00\x00\x00\x07']
 for f in [ktx2(im,'RGBA'),pvr(im,'RGBA'),ktx(im,'RGBA'),paths[-1].read_bytes()]:
  invalid += [f[:i] for i in range(0,min(68,len(f)),3)]
 bad=[]
 for i,b in enumerate(invalid):bad.append(fixture(f'bad{i}.pvr',b))
 groups=[paths]
 def dds(im,dx):
  h=bytearray(148);h[:4]=b'DDS ';st.pack_into('<IIIIII',h,4,124,0x100f,im.height,im.width,im.width*4,0);st.pack_into('<II4s',h,76,32,4,b'DX10');st.pack_into('<I',h,108,0x1000);st.pack_into('<5I',h,128,dx,3,0,1,1)
  return bytes(h)+im.tobytes('raw','BGRA')
 # DDS grouping tests BGRA and forced-opaque BGRX. Only a straight-alpha
 # DX10 header is marked certain by the display route (see main).
 groups[0]+=[fixture('bgra87.dds',dds(im,87)),fixture('bgra91.dds',dds(im,91))]
 op=im.copy();op.putalpha(255);groups.append([fixture('opaque.png',png(op)),fixture('bgrx88.dds',dds(im,88)),fixture('bgrx93.dds',dds(im,93))])
 bad.append(fixture('typeless.dds',dds(im,92)))
 def astc(xb,yb):
  w,h=19,17;out=Image.new('RGBA',(w,h));raw=bytearray()
  for y in range(0,h,yb):
   for x in range(0,w,xb):
    col=(x*11%256,y*13%256,(x^y)%256,(x*3+y*7)%256)
    out.paste(col,(x,y,min(w,x+xb),min(h,y+yb)))
    raw+=bytes.fromhex('fcfdffffffffffff')+st.pack('<4H',*(257*q for q in col))
  return bytes.fromhex('13aba15c')+bytes((xb,yb,1))+b''.join(n.to_bytes(3,'little') for n in (w,h,1))+raw,out
 for x,y in [(4,4),(5,4),(5,5),(6,5),(6,6),(8,5),(8,6),(8,8),(10,5),(10,6),(10,8),(10,10),(12,10),(12,12)]:
  b,im2=astc(x,y);stem=f'block{x}x{y}';groups.append([fixture(stem+'.png',png(im2)),fixture(stem+'.astc',b)])
  for i,v in enumerate([b[:-1],b[:16]+bytes([0])+b[17:],b[:24]+bytes([b[24]^1])+b[25:]]):
   bad.append(fixture(stem+f'-bad{i}.astc',v))
 # Each image is generated once; store independent BGRA bytes beside each input.
 for group in groups:
  with Image.open(group[0]) as oracle: raw=oracle.convert('RGBA').tobytes('raw','BGRA')
  for path in group:Path(str(path)+'.bgra').write_bytes(raw)
 c=d/'test.c';c.write_text('#define main unused_main\n#include "'+str(R/'tests/profile/probe.c')+'"\n#undef main\n'+r"""
extern MS int DecodeModernTexture(void*,uint64_t,unsigned,void*);
int main(int argc,char**argv){
 generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=0;
 snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();
 extern MS int DecodeFormats2Native(void*,uint64_t,unsigned,void*);
 int n=atoi(argv[2]);unsigned char *expected=0;uint32_t gw=0,gh=0;
 for(int pass=0;pass<2;pass++)for(int k=0;k<n;k++){
   char *f=argv[3+k];struct stat st;assert(!stat(f,&st));uint8_t e[384]={0};
   strcpy((char*)e+32,f);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(f));
   struct B*b=TestDecode(e,0);if(!b){fprintf(stderr,"DecodeThumb refused %s diag=%u/%u\\n",f,g32(e,348),g32(e,368));abort();}
   if(!expected){gw=b->w;gh=b->h;expected=malloc(gw*gh*4);memcpy(expected,b->p,gw*gh*4);}
   if(!(gw==b->w&&gh==b->h&&!memcmp(expected,b->p,gw*gh*4))){fprintf(stderr,"pixel mismatch %s\\n",f);abort();}
   if(!pass)TestStore(e);else assert(g32(e,336)=='C');
   DeleteObject(b);
 }
 assert(cacheHits==n);free(expected);
 for(int k=4;k<argc;k++){
  FILE*fp=fopen(argv[k],"rb");assert(fp);fseek(fp,0,SEEK_END);size_t l=ftell(fp);rewind(fp);
  uint8_t*buf=malloc(l+1);assert(fread(buf,1,l,fp)==l);fclose(fp);
  size_t cap=128*128*4;uint8_t*out=malloc(cap+16),*wk=malloc(2<<20);
  uint8_t info[128]={0};p64(info,16,(uintptr_t)out);p64(info,24,(uintptr_t)wk);p64(info,32,2<<20);p64(info,48,cap);
  memset(out+cap,0xa5,16);int rc;int dds=strstr(argv[k],".dds")!=0;
  rc=dds?DecodeFormats2Native(buf,l,160,info):DecodeModernTexture(buf,l,160,info);
  if(k<3+n){assert(rc==1);char b[512];snprintf(b,sizeof b,"%s.bgra",argv[k]);fp=fopen(b,"rb");assert(fp);fseek(fp,0,SEEK_END);size_t nb=ftell(fp);rewind(fp);
   assert(nb==(size_t)g32(info,8)*g32(info,12)*4);for(size_t i=0;i<nb;i++)assert(fgetc(fp)==out[i]);fclose(fp);
   memset(info,0,sizeof info);p64(info,16,(uintptr_t)out);p64(info,24,(uintptr_t)wk);p64(info,32,2<<20);p64(info,48,nb-1);
   rc=dds?DecodeFormats2Native(buf,l,160,info):DecodeModernTexture(buf,l,160,info);assert(rc==2);
  }else assert(rc==0);
  for(int i=0;i<16;i++)assert(out[cap+i]==0xa5);free(buf);free(out);free(wk);
 }
 printf("PASS %u cold + %u cache renders vs PNG, %u raw full-pixel BGRA + output-capacity oracles, %d invalid inputs refused.\\n",n,n,n-1,argc-3-n);
}
""")
 a=d/'test.asm';a.write_text('global DecodeModernTexture,DecodeFormats2Native\n%include "tests/profile/probe.asm"\n')
 o=d/'a.o';co=d/'c.o'
 run('nasm','-f','elf64','-I',str(R)+'/',a,'-o',o,cwd=R)
 run('cc','-O2','-pthread','-c',c,'-o',co)
 def names(*args):return {l.split()[-1] for l in S.check_output(['nm',*map(str,args)],text=True).splitlines() if l.strip()}
 stub=d/'stub.c';stub.write_text('#include <stdlib.h>\n'+'\n'.join(f'__attribute__((ms_abi)) void {x}(void){{abort();}}' for x in names('-u',o)-names('--defined-only',co)))
 run('cc','-O2','-pthread','-no-pie',co,stub,o,'-o',d/'test')
 for i,group in enumerate(groups):
  fold=cache/str(i);fold.mkdir();run(d/'test',fold,len(group),*group,*(bad if not i else []))
