/* Use the exact production DecodeThumb/CacheLoad in the existing POSIX shim. */
#define main profile_old_main
#include "../profile/probe.c"
#undef main
int main(int argc,char**argv){
 assert(argc>=4);unsigned n=argc-2;assert(n<=128);setvbuf(stdout,NULL,_IONBF,0);
 generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=1;snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
 uint8_t entries_local[128][384]={{0}};
 for(unsigned j=0;j<n;j++){struct stat st;assert(!stat(argv[j+2],&st));uint8_t *e=entries_local[j];strcpy((char*)e+32,argv[j+2]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(argv[j+2]));}
 uint64_t digest=0;unsigned passes=64;double a=cpu_ms(),wall=ns()/1e6;
 for(unsigned k=0;k<passes;k++)for(unsigned i=0;i<n;i++){
  unsigned j=(i+k*17)%n;uint8_t *e=entries_local[j];struct B*b=TestDecode(e,j&3);assert(b&&g32(e,336)=='C');size_t m=b->w*b->h*4;digest=(digest^b->p[(k*31+j*19)%m])*1099511628211ull+b->w+b->h;DeleteObject(b);
 }
 assert(cacheHits==passes*n&&!bitmaps);printf("warm hits %u cpu_ms %.3f wall_ms %.3f digest %016llx\n",cacheHits,cpu_ms()-a,ns()/1e6-wall,(unsigned long long)digest);return 0;
}
