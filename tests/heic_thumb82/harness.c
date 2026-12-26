#define _GNU_SOURCE
#include <sys/mman.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <assert.h>
typedef struct { uint32_t srcW,srcH,outW,outH; void*outPtr; void*workPtr; uint64_t workSize;
  uint32_t scale,fmt; uint64_t outCap,workNeeded; uint32_t detail; uint32_t reserved[15]; } Info;
typedef __attribute__((ms_abi)) int(*Fn)(const void*,uint64_t,uint32_t,Info*);
__attribute__((ms_abi)) int DecodeJpegNative(const void*,uint64_t,uint32_t,Info*);
__attribute__((ms_abi)) int DecodeHeifStill82(const void*,uint64_t,uint32_t,Info*);
static unsigned char*guard(size_t n){
 const size_t page=4096,rounded=(n+page-1)/page*page;
 unsigned char*p=mmap(0,rounded+2*page,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(p!=MAP_FAILED);
 assert(!mprotect(p+page,rounded,PROT_READ|PROT_WRITE));return p+page+rounded-n;
}
int main(int argc,char**argv){
 assert(argc>=4);FILE*f=fopen(argv[2],"rb");assert(f);fseek(f,0,2);size_t len=ftell(f);rewind(f);
 unsigned char*buf=guard(len?len:1);assert(fread(buf,1,len,f)==len);fclose(f);
 unsigned long thumb=strtoul(argv[3],0,10),outcap=argc>4?strtoull(argv[4],0,10):16<<20,work=argc>5?strtoull(argv[5],0,10):32<<20;
 Info a={0};a.outPtr=guard(outcap);a.workPtr=guard(work);a.outCap=outcap;a.workSize=work;
 if(argc>6){int64_t budget=strtoll(argv[6],0,10);memcpy((char*)&a+72,&budget,8);}
 Fn fn=argv[1][0]=='h'?DecodeHeifStill82:DecodeJpegNative;
 int rc=fn(buf,len,thumb,&a);
 uint32_t head[8]={rc,a.srcW,a.srcH,a.outW,a.outH,a.scale,a.detail,0};
 fwrite(head,4,8,stdout);
 if(rc==1){size_t n=a.outW*(size_t)a.outH*4;assert(n<=outcap);fwrite(a.outPtr,1,n,stdout);}
 return 0;
}
