/* Measure exact units and result of a single successful-capacity NASM decode.
   Test only. The runtime decoder is identical to the one linked into the GUI. */
#define main guard_main
#include "guard.c"
#undef main
#include <inttypes.h>
int main(int argc,char**argv){
 assert(argc>=3);FILE*f=fopen(argv[1],"rb"); assert(f);fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
 unsigned char*input=malloc(n);assert(fread(input,1,n,f)==(unsigned long)n);fclose(f);
 Info i={0};i.wc=128u<<20;i.cap=64u<<20;i.budget=strtoll(argv[2],NULL,10);i.p=malloc(i.cap);i.work=malloc(i.wc);assert(i.p&&i.work);
 int rc=DecodeWebpNative(input,n,160,&i);uint64_t v=14695981039346656037ull;
 if(rc==1)for(size_t j=0;j<(size_t)i.w*i.h*4;j++)v=(v^((uint8_t*)i.p)[j])*1099511628211ull;
 printf("%d %u %u %u %" PRId64 " %" PRIu64 "\n",rc,i.detail&255,i.srcw,i.srch,i.budget,v);
 return 0;
}
