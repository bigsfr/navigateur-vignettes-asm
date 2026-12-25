#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define M __attribute__((ms_abi))
extern M int JxlE_InitReader(void*,const void*,uint64_t);
extern M int JxlE_SetWork(void*,void*,uint64_t);
extern M int JxlE_SetWindow(void*,void*,uint64_t);
extern M int JxlVAcGlobal(void*,void*);
struct A {uint32_t groups,ctx;uint32_t*lehmer;uint64_t cap;void*code;uint32_t hist,orders;uint64_t next;uint32_t stage;};
int main(int argc,char**argv){
 if(argc!=4&&argc!=5)return 2;FILE*f=fopen(argv[1],"rb");if(!f)return 2;fseek(f,0,SEEK_END);long n=ftell(f);if(n<1||n>32*1024*1024)return 2;rewind(f);uint8_t*b=malloc(n);if(!b||fread(b,1,n,f)!=(size_t)n)return 2;
 size_t off=atoi(argv[2]),len=atoi(argv[3]);if(off>n||len>n-off)return 2;
 uint8_t st[256]={0},code[512]={0};uint32_t*lh=calloc(393984,4);void*w=calloc(1,32<<20),*win=calloc(1,1<<20);if(!lh||!w||!win)return 2;
 JxlE_InitReader(st,b+off,len);JxlE_SetWork(st,w,32<<20);JxlE_SetWindow(st,win,1<<18);
 struct A a={2,15,lh,393984,code,0,0,0,0};int r=JxlVAcGlobal(st,&a);uint64_t bp;memcpy(&bp,st+16,8);
 printf("rc %d hist %u orders %x stage %u bitpos %llu next %llu\n",r,a.hist,a.orders,a.stage,(unsigned long long)bp,(unsigned long long)a.next);
 printf("clusters %u substage %u\n",*(uint32_t*)(code+8),*(uint32_t*)(st+104));if(argc==5&&r==0)fwrite(lh,4,393984,stdout);return 0;
}
