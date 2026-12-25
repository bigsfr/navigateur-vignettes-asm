#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>
struct I{uint32_t sw,sh,w,h;uint64_t cap;void*work;uint64_t workcap,need;uint32_t thumb,stage;};
extern __attribute__((ms_abi)) int JxlVarDctThumbDC(void*,uint64_t,void*,struct I*);
static void* guarded(size_t n,int tail){size_t p=sysconf(_SC_PAGESIZE),s=(n+p-1)/p*p;if(!s)s=p;char*m=mmap(NULL,s+2*p,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);if(m==MAP_FAILED||mprotect(m+p,s,PROT_READ|PROT_WRITE))exit(2);return m+p+(tail?s-n:0);}
int main(int argc,char**argv){
 if(argc!=3&&argc!=5)return 2; struct rlimit a={256ULL<<20,256ULL<<20},cpu={3,3},core={0,0};setrlimit(RLIMIT_AS,&a);setrlimit(RLIMIT_CPU,&cpu);setrlimit(RLIMIT_CORE,&core);
 FILE*f=fopen(argv[1],"rb");if(!f)return 2;fseek(f,0,SEEK_END);long n=ftell(f);if(n<0||n>16*1024*1024)return 2;rewind(f);void*b=guarded(n,1);if(fread(b,1,n,f)!=(size_t)n)return 2;fclose(f);
 size_t wc=argc==5?strtoull(argv[3],0,10):32<<20,oc=argc==5?strtoull(argv[4],0,10):256*256*4;if(wc>32<<20||oc>256*256*4)return 2;void*work=guarded(wc,0),*out=guarded(oc,1);memset(out,0xa5,oc);
 struct I i={0,0,0,0,oc,work,wc,0,atoi(argv[2]),0};struct timespec t,z;clock_gettime(CLOCK_MONOTONIC,&t);int r=JxlVarDctThumbDC(b,n,out,&i);clock_gettime(CLOCK_MONOTONIC,&z);fprintf(stderr,"rc=%d stage=%u src=%ux%u out=%ux%u ms=%.3f workneed=%llu\n",r,i.stage,i.sw,i.sh,i.w,i.h,(z.tv_sec-t.tv_sec)*1e3+(z.tv_nsec-t.tv_nsec)*1e-6,(unsigned long long)i.need);
 size_t len=0;if(r==1){len=(size_t)i.w*i.h*4;if(len>oc)return 3;fwrite(out,1,len,stdout);}for(size_t j=len;j<oc;j++)if(((unsigned char*)out)[j]!=0xa5)return 3;return r==1?0:1;
}
