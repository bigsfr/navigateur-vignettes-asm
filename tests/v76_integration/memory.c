/* True DecodeThumb application route via POSIX Win64 ABI shims.
   Cache writes remain serial to respect the single writer contract. */
#define main profile_main
#include "../profile/probe.c"
#undef main
#include <stdatomic.h>
#define MAX 128
static char **paths;static unsigned n,workers;
static unsigned char *reference[MAX];static size_t sizes[MAX];
static unsigned ws[MAX],hs[MAX];
static _Atomic unsigned next;
static _Atomic uint64_t first;
static void entry(uint8_t *e,unsigned j){
 struct stat st;assert(!stat(paths[j],&st));assert(strlen(paths[j])<260);
 memset(e,0,384);strcpy((char*)e+32,paths[j]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(paths[j]));assert(g32(e,4));
}
static void check(unsigned j,struct B*b){
 assert(b&&b->w==ws[j]&&b->h==hs[j]&&!memcmp(b->p,reference[j],sizes[j]));
}
static void*parallel(void*arg){
 unsigned lane=(uintptr_t)arg;for(;;){unsigned j=atomic_fetch_add(&next,1);if(j>=n)break;
 uint8_t e[384];entry(e,j);struct B*b=TestDecode(e,lane);
 if(!b)fprintf(stderr,"lane %u refused %s diag=%u/%u\n",lane,paths[j],g32(e,348),g32(e,368));
 check(j,b);uint64_t zero=0,time=ns();atomic_compare_exchange_strong(&first,&zero,time);DeleteObject(b);}
 return NULL;
}
static void stage(const char*label,unsigned w){
 pthread_t ts[12];next=0;first=0;uint64_t start=ns();
 for(unsigned i=0;i<w;i++)assert(!pthread_create(&ts[i],0,parallel,(void*)(uintptr_t)i));
 for(unsigned i=0;i<w;i++)assert(!pthread_join(ts[i],0));
 struct rusage u;getrusage(RUSAGE_SELF,&u);uint64_t total=0;
 for(unsigned i=0;i<16;i++)total+=threadWorkCap[i]+threadPixCap[i]+threadFileBufCap[i];
 printf("%s %u lanes %u images exact; first %.1f ms; total %.1f ms; peakRSS %.1f MiB, buffer caps %.1f MiB\n",label,w,n,(first-start)/1e6,(ns()-start)/1e6,u.ru_maxrss/1024.,total/1048576.);
 assert(!bitmaps);
}
int main(int argc,char**argv){
 assert(argc>=5);workers=atoi(argv[2]);assert(workers>=1&&workers<=12);paths=argv+3;n=argc-3;assert(n<MAX);generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=0;
 snprintf(cacheDir,300,"%s/",argv[1]);BuildExtHash();ProfileInit();cacheReady=dcCacheReady=1;
 for(unsigned j=0;j<n;j++){uint8_t e[384];entry(e,j);struct B*b=TestDecode(e,0);if(!b)fprintf(stderr,"baseline refused %s diag=%u/%u\n",paths[j],g32(e,348),g32(e,368));assert(b);ws[j]=b->w;hs[j]=b->h;sizes[j]=b->w*b->h*4;reference[j]=malloc(sizes[j]);assert(reference[j]);memcpy(reference[j],b->p,sizes[j]);TestStore(e);DeleteObject(b);}
 stage("warm exact",workers);assert(cacheHits==n);cacheReady=dcCacheReady=0;stage("cold exact",workers);
 for(unsigned j=0;j<n;j++)free(reference[j]);return 0;
}
