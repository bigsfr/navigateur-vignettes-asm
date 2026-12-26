/* True DecodeThumb test, independent 160x160 BGRA source and checker oracle. */
#define main profile_main
#include "../profile/probe.c"
#undef main
extern MS unsigned char *ScratchBuf(void*);
static unsigned char expected(unsigned char c,unsigned a,unsigned x,unsigned y){
 unsigned bg=176+48*((x/8^y/8)&1);return (c*a+bg*(255-a)+127)/255;
}
int main(int argc,char**argv){
 assert(argc>=3);generation=scanGen=1;qpcFreq=1000000000;thumbSize=160;hLog=0;
 snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
 for(int j=2;j<argc;j++){
  char *ext=strrchr(argv[j],'.')+1; int alpha=strcmp(ext,"otb")&&strcmp(ext,"dcx");
  int route=(!strcmp(ext,"info")||!alpha)?'R':'U';
  uint8_t e[384]={0};struct stat st;assert(!stat(argv[j],&st));assert(strlen(argv[j])<260);
  strcpy((char*)e+32,argv[j]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);
  unsigned inventory=TestRoute(argv[j]);assert(inventory==(!strcmp(ext,"ff")?'N':'S'));p32(e,4,inventory);
  struct B*b=TestDecode(e,0);if(!b)fprintf(stderr,"refusal %s reason=%u detail=%u\n",argv[j],g32(e,348),g32(e,368));
  assert(b&&b->w==160&&b->h==160);assert(g32(e,336)==route&&g32(e,300)==alpha);
  unsigned n=160*160*4;unsigned char*raw=ScratchBuf(e)+32;
  char path[512];snprintf(path,sizeof path,"%s.bgra",argv[j]);FILE*f=fopen(path,"rb");assert(f);unsigned char *ref=malloc(n),*saved=malloc(n);assert(fread(ref,1,n,f)==n);fclose(f);assert(!memcmp(ref,raw,n));
  for(unsigned y=0;y<160;y++)for(unsigned x=0;x<160;x++){unsigned i=4*(y*160+x);for(unsigned c=0;c<3;c++)assert(b->p[i+c]==expected(ref[i+c],ref[i+3],x,y));assert(b->p[i+3]==255);}
  memcpy(saved,b->p,n);TestStore(e);DeleteObject(b);p32(e,300,0);b=TestDecode(e,0);
  assert(b&&g32(e,336)=='C'&&g32(e,300)==alpha&&!memcmp(saved,b->p,n)&&!memcmp(ref,ScratchBuf(e)+32,n));DeleteObject(b);free(saved);free(ref);
  printf("PASS %s route %c exact BGRA and checker, cold/warm\n",ext,route);
 }
 printf("%d catalog source raster + checker cold/warm pairs\n",argc-2);return 0;
}
