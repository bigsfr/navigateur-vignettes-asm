#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define M __attribute__((ms_abi))
extern M int JxlE_InitReader(void*,const void*,uint64_t);
extern M int JxlE_SetWork(void*,void*,uint64_t);
extern M int JxlE_SetWindow(void*,void*,uint64_t);
extern M int JxlVAcGlobal(void*,void*);
extern M int JxlVAcGroup(void*,void*,void*);
struct A {uint32_t groups,ctx;uint32_t*lehmer;uint64_t cap;void*code;uint32_t hist,orders;uint64_t next;uint32_t stage;};
struct B {void*records;uint32_t n,ctx;int32_t*out;uint64_t cap,produced;uint32_t block,channel,nzero,scan;uint64_t next;void*scratch;};
int main(int argc,char**argv){
 if(argc!=7)return 2;FILE*f=fopen(argv[1],"rb");if(!f)return 2;fseek(f,0,SEEK_END);long n=ftell(f);if(n<1||n>32*1024*1024)return 2;rewind(f);uint8_t*b=malloc(n);if(!b||fread(b,1,n,f)!=(size_t)n)return 2;
 size_t off=atoi(argv[2]),len=atoi(argv[3]),go=atoi(argv[4]),gn=atoi(argv[5]);if(off>n||len>n-off||go>n||gn>n-go)return 2;
 f=fopen(argv[6],"rb");if(!f)return 2;fseek(f,0,SEEK_END);long rn=ftell(f);rewind(f);if(rn<32||rn>32768||rn%32)return 2;void*rec=malloc(rn);if(!rec||fread(rec,1,rn,f)!=(size_t)rn)return 2;
 uint8_t st[256]={0},gs[256]={0},code[512]={0};uint32_t*lh=calloc(393984,4);void*w=calloc(1,32<<20),*win=calloc(1,1<<20);int32_t*out=calloc(3*65536,4),*scratch=calloc(3072,4);if(!lh||!w||!win||!out||!scratch)return 2;
 JxlE_InitReader(st,b+off,len);JxlE_SetWork(st,w,32<<20);JxlE_SetWindow(st,win,1<<18);
 struct A a={2,15,lh,393984,code,0,0,0,0};int r=JxlVAcGlobal(st,&a);if(r){fprintf(stderr,"AC Global error %d\n",r);return 3;}
 JxlE_InitReader(gs,b+go,gn);struct B q={rec,rn/32,15,out,3*65536,0,0,0,0,0,0,scratch};
 r=JxlVAcGroup(gs,code,&q);
 uint64_t bp;memcpy(&bp,gs+16,8);
 fprintf(stderr,"AC Group rc %d, block %u, channel %u, nzero %u, scan %u, produced %llu, bit %llu/%llu\n",r,q.block,q.channel,q.nzero,q.scan,(unsigned long long)q.produced,(unsigned long long)bp,(unsigned long long)gn*8);
 if(!r)fwrite(out,4,q.produced,stdout);return 0;
}
