"""Actual DecodeThumb cold/warm, gzip CRC/ISIZE and exact member boundary."""
from pathlib import Path
import tempfile,subprocess as S,os,gzip,struct,random,zlib
R=Path(__file__).resolve().parents[2]
def run(*a,**kw): return S.run(list(map(str,a)),check=True,**kw)
with tempfile.TemporaryDirectory() as t:
 d=Path(t);cache=d/'cache';cache.mkdir()
 svg=b'<svg xmlns="http://www.w3.org/2000/svg" width="100" height="70"><rect width="99" height="60" opacity="0.5" fill="#336699"/><circle cx="40" cy="33" r="20" fill="#ffaabb"/></svg>'
 gz=gzip.compress(svg)
 files=[]
 for i,raw in enumerate([svg,svg.replace(b'100',b'200'),svg.replace(b'#336699',b'#bb2211')]):
  a=d/f'{i}.svg';a.write_bytes(raw)
  for level in (0,1,9):
   b=d/f'{i}-{level}.svgz';b.write_bytes(gzip.compress(raw,compresslevel=level));files.extend((a,b))
 c=d/'test.c';c.write_text('#define main unused_main\n#include "'+str(R/'tests/profile/probe.c')+'"\n#undef main\n'+r"""
extern MS int DecodeSvgzNative(void*,uint64_t,unsigned,void*);
int main(int argc,char**argv){
 generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=0;BuildExtHash();cacheReady=dcCacheReady=1;
 snprintf(cacheDir,300,"%s/",argv[1]);int n=atoi(argv[2]);
 for(int pass=0;pass<2;pass++)for(int k=0;k<n;k+=2){
  struct B*bs[2]={0};
  for(int j=0;j<2;j++){
   char*f=argv[3+k+j];struct stat st;assert(!stat(f,&st));uint8_t e[384]={0};
   strcpy((char*)e+32,f);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(f));
   bs[j]=TestDecode(e,0);if(!bs[j]){fprintf(stderr,"DecodeThumb refused %s diag=%u/%u\n",f,g32(e,348),g32(e,368));abort();}
   if(!pass)TestStore(e);else assert(g32(e,336)=='C');
  }
  assert(bs[0]->w==bs[1]->w&&bs[0]->h==bs[1]->h&&!memcmp(bs[0]->p,bs[1]->p,bs[0]->w*bs[0]->h*4));
  DeleteObject(bs[0]);DeleteObject(bs[1]);
 }
 for(int k=3+n;k<argc;k++){
  FILE*fp=fopen(argv[k],"rb");assert(fp);fseek(fp,0,SEEK_END);size_t l=ftell(fp);rewind(fp);
  uint8_t*buf=malloc(l+1);assert(fread(buf,1,l,fp)==l);fclose(fp);
  uint8_t*out=malloc(256*256*4),*wk=malloc(64<<20),info[128]={0};
  p64(info,16,(uintptr_t)out);p64(info,24,(uintptr_t)wk);p64(info,32,64<<20);p64(info,48,256*256*4);
  int rc=DecodeSvgzNative(buf,l,160,info);if(rc!=0&&rc!=4){fprintf(stderr,"unexpected rc %d on %s\n",rc,argv[k]);abort();}
  free(buf);free(out);free(wk);
 }
 printf("PASS %d SVGZ exact cold and warm pairs; %d invalid files refused\n",n/2,argc-3-n);
}
""")
 bad=[gz[:i] for i in range(len(gz))]+[gz+gz,gz[:-8]+b'\0'+gz[-8:],gz[:-4]+struct.pack('<I',2097153),gz[:-4]+struct.pack('<I',len(svg)+1)]
 for i in range(8):
  b=bytearray(gz);b[-8+i]^=1;bad.append(b)
 badfiles=[]
 for i,b in enumerate(bad):
  f=d/f'bad{i:03}.svgz';f.write_bytes(b);badfiles.append(f)
 a=d/'test.asm';a.write_text('global DecodeSvgzNative\n%include "tests/profile/probe.asm"\n')
 o=d/'a.o';co=d/'c.o';run('nasm','-f','elf64','-I',str(R)+'/',a,'-o',o,cwd=R)
 run('cc','-O2','-pthread','-c',c,'-o',co)
 def names(*args):return {l.split()[-1] for l in S.check_output(['nm',*map(str,args)],text=True).splitlines() if l.strip()}
 stub=d/'stub.c';stub.write_text('#include <stdlib.h>\n'+'\n'.join(f'__attribute__((ms_abi)) void {x}(void){{abort();}}' for x in names('-u',o)-names('--defined-only',co)))
 run('cc','-O2','-pthread','-no-pie',co,stub,o,'-o',d/'test')
 run(d/'test',cache,len(files),*files,*badfiles)
