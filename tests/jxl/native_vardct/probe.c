#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>
struct Info {uint32_t w,h;uint64_t cap;void*work;uint64_t workcap,need;uint32_t stage;};
extern __attribute__((ms_abi)) int JxlVarDctDecodeRaw(void*,uint64_t,void*,struct Info*);
static void* guarded(size_t n,int tail){size_t p=sysconf(_SC_PAGESIZE),s=(n+p-1)/p*p;if(!s)s=p;char*m=mmap(NULL,s+2*p,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);if(m==MAP_FAILED||mprotect(m+p,s,PROT_READ|PROT_WRITE))exit(2);return m+p+(tail?s-n:0);}
int main(int argc,char**argv){
 if(argc!=2&&argc!=4)return 2;
 struct rlimit a={256ULL<<20,256ULL<<20},cpu={3,3},core={0,0};setrlimit(RLIMIT_AS,&a);setrlimit(RLIMIT_CPU,&cpu);setrlimit(RLIMIT_CORE,&core);
 FILE*f=fopen(argv[1],"rb");if(!f)return 2;fseek(f,0,SEEK_END);long n=ftell(f);if(n<0||n>16*1024*1024)return 2;rewind(f);void*b=guarded(n,1);if(fread(b,1,n,f)!=(size_t)n)return 2;fclose(f);
 size_t wcap=argc==4?strtoull(argv[2],0,10):48<<20,ocap=argc==4?strtoull(argv[3],0,10):512*512*4;
 if(wcap>48<<20||ocap>512*512*4)return 2;
 void*work=guarded(wcap,0),*out=guarded(ocap,1);memset(out,0xa5,ocap);
 struct Info i={0,0,ocap,work,wcap,0,0};
 struct timespec a0,z;clock_gettime(CLOCK_MONOTONIC,&a0);
 int rc=JxlVarDctDecodeRaw(b,n,out,&i);clock_gettime(CLOCK_MONOTONIC,&z);
 fprintf(stderr,"rc %d, stage %u, %u x %u, seconds %.6f\n",rc,i.stage,i.w,i.h,z.tv_sec-a0.tv_sec+(z.tv_nsec-a0.tv_nsec)*1e-9);
 if(rc==1){size_t len=(size_t)i.w*i.h*4;if(len>ocap)return 3;fwrite(out,1,len,stdout);for(size_t j=len;j<ocap;j++)if(((unsigned char*)out)[j]!=0xa5)return 3;}
 else {for(size_t j=0;j<ocap;j++)if(((unsigned char*)out)[j]!=0xa5)return 3;}
 return rc==1?0:1;
}
