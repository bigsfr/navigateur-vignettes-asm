/* Whole decoder/cache/damier path, known generated 160x160 CEL and PNG only. */
#define main profile_old_main
#include "../profile/probe.c"
#undef main
extern MS uint8_t*ScratchBuf(void*);
int main(int argc,char**argv){assert(argc==4);generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=1;snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
 size_t n=160*160*4;FILE*f=fopen(argv[2],"rb");assert(f);uint8_t*raw=malloc(n+32),*display=malloc(n);assert(raw&&display&&fread(raw,1,n+32,f)==n+32&&fgetc(f)==EOF);fclose(f);assert(!memcmp(raw,"KiSS",4));
 for(unsigned j=0;j<160*160;j++){unsigned a=raw[32+4*j+3],gray=176+48*((((j/160)^(j%160))>>3)&1);for(unsigned z=0;z<3;z++)display[4*j+z]=(raw[32+4*j+z]*a+gray*(255-a)+127)/255;display[4*j+3]=255;}
 for(unsigned pass=0;pass<2;pass++)for(int j=2;j<4;j++){
  uint8_t e[384]={0};struct stat st;assert(!stat(argv[j],&st));strcpy((char*)e+32,argv[j]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(argv[j]));struct B*b=TestDecode(e,0);assert(b&&b->w==160&&b->h==160&&g32(e,300)==1);assert(!memcmp(b->p,display,n));assert(!memcmp(ScratchBuf(e)+32,raw+32,n));
  if(!pass){assert(g32(e,336)==(j==2?'U':'P'));TestStore(e);}else assert(g32(e,336)=='C');DeleteObject(b);
 }
 assert(cacheHits==2&&!bitmaps);free(raw);free(display);puts("CEL/PNG exact source BGRA + independently composited checker across cold & warm, 2 hits");return 0;}
