#define main original_main
#include "../profile/probe.c"
#undef main
extern MS unsigned char *ScratchBuf(void*);
extern MS int CacheAsyncPush(void*,void*);
extern MS void *CacheAsyncTake(void);
extern MS void CacheAsyncRelease(void*);
extern MS void TestDrain(void*);
#ifdef ADAPTIVE
extern uint64_t cacheAsyncBytes;
extern MS void CacheAsyncTrim(void);
#endif
static void drain(void){
 void*p;while((p=CacheAsyncTake())){TestDrain(p);CacheAsyncRelease(p);}
}
static uint64_t digest(const unsigned char*p,size_t n){uint64_t d=0;for(size_t i=0;i<n;i++)d=d*1099511628211ull+p[i];return d;}
int main(int argc,char**argv){
 assert(argc==2002);setvbuf(stdout,NULL,_IONBF,0);generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=0;
 snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();if(profileEnabled)known();
 uint64_t expect[2000]={0};unsigned rejects=0;
 for(unsigned pass=0;pass<2;pass++){
 double start=ns()/1e6,cstart=cpu_ms(),first=0;unsigned nnormal=0,ndc=0;uint64_t combined=0;
 for(int k=0;k<2000;k++){
  const char*path=argv[k+2];uint8_t e[384]={0};struct stat st;assert(!stat(path,&st)&&strlen(path)<260);
  strcpy((char*)e+32,path);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(path));
  struct B*b=TestDecode(e,k&3);if(!b){fprintf(stderr,"fixture index %d refused detail %u\n",k,g32(e,368));rejects++;abort();}
  if(!k)first=ns()/1e6-start;
  uint64_t h=digest(b->p,b->w*b->h*4);
  if(!pass){expect[k]=h;assert(CacheAsyncPush(e,ScratchBuf(e)));if(k%128==127)drain();}
  else{assert(expect[k]==h);assert(g32(e,336)=='C'||g32(e,336)=='D');if(g32(e,336)=='C')nnormal++;else ndc++;}
  combined=combined*1099511628211ull+h;DeleteObject(b);
 }
 drain();
 printf("pass %u: input->first bitmap prepared %.3f ms (not paint), all 2000 %.3f ms wall %.3f ms CPU, normal hits %u, DC hits %u, digest %016llx\n",pass,first,ns()/1e6-start,cpu_ms()-cstart,nnormal,ndc,(unsigned long long)combined);
#ifdef ADAPTIVE
 printf("cache payload committed before idle trim %llu bytes\n",(unsigned long long)cacheAsyncBytes);
 CacheAsyncTrim();
 printf("cache payload committed after trim %llu bytes\n",(unsigned long long)cacheAsyncBytes);
#endif
 }
 assert(!rejects&&!bitmaps&&cacheHits==2000);
 if(profileEnabled)ProfileLog();
}
