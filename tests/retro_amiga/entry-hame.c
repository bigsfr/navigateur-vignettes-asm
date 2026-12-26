#define main profile_main
#include "../profile/probe.c"
#undef main
extern MS unsigned char *ScratchBuf(void*);
static unsigned char expected(unsigned char c,unsigned a,unsigned x,unsigned y){
 unsigned bg=176+48*((x/8^y/8)&1);return (c*a+bg*(255-a)+127)/255;
}
int main(int argc,char**argv){
 assert(argc>=3);generation=scanGen=1;qpcFreq=1000000000;hLog=1;
 snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
 unsigned cases=0;
 for(unsigned ti=0;ti<3;ti++){thumbSize=(unsigned[]){64,160,256}[ti];
 for(int j=2;j<argc;j++){uint8_t e[384]={0};struct stat st;assert(!stat(argv[j],&st));
 strcpy((char*)e+32,argv[j]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);
 unsigned route=TestRoute(argv[j]);assert(route=='S');p32(e,4,route);
 struct B*b=TestDecode(e,0);if(!b){fprintf(stderr,"refusal %s reason=%u detail=%u\n",argv[j],g32(e,348),g32(e,368));abort();}
 unsigned n=b->w*b->h*4;unsigned char*raw=ScratchBuf(e)+32;
 assert(g32(e,300)==1&&g32(e,336)=='R');
 for(unsigned y=0;y<b->h;y++)for(unsigned x=0;x<b->w;x++) {
  unsigned i=4*(y*b->w+x);for(unsigned c=0;c<3;c++)assert(b->p[i+c]==expected(raw[i+c],raw[i+3],x,y));assert(b->p[i+3]==255);
 }
 {
  unsigned sw=g32(e,320),sh=g32(e,324);assert(sw&&sh&&sw<=384&&sh<=1024);
  char path[512];snprintf(path,sizeof path,"%s.bgra",argv[j]);FILE*f=fopen(path,"rb");assert(f);
  unsigned char*ref=malloc(sw*sh*4);assert(fread(ref,1,sw*sh*4,f)==sw*sh*4);fclose(f);
  for(unsigned y=0;y<b->h;y++)for(unsigned x=0;x<b->w;x++){
   unsigned sx=(2*x+1)*sw/(2*b->w),sy=(2*y+1)*sh/(2*b->h);
   assert(!memcmp(ref+4*(sy*sw+sx),raw+4*(y*b->w+x),4));
  }free(ref);
 }
 unsigned char*save=malloc(n),*r=malloc(n);memcpy(save,b->p,n);memcpy(r,raw,n);TestStore(e);DeleteObject(b);
 p32(e,300,0);b=TestDecode(e,0);assert(b&&g32(e,336)=='C'&&g32(e,300)==1&&!memcmp(save,b->p,n)&&!memcmp(r,ScratchBuf(e)+32,n));DeleteObject(b);free(save);free(r);cases++;
 }}
 printf("%u actual DecodeThumb cold/warm, route+alpha+checker exact; nearest-resized oracle BGRA exact at all sizes\n",cases);
 return 0;
}
