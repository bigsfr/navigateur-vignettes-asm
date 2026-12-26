#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
typedef struct{uint32_t sw,sh,w,h;void*p,*work;uint64_t wc;uint32_t scale,fmt;uint64_t cap,wn;uint32_t detail,pad;int64_t budget;uint64_t deadline,diag0,diag1;uint8_t reserved[24];}Info;
typedef int (__attribute__((ms_abi))*Fn)(const void*,uint64_t,uint32_t,Info*);
extern int __attribute__((ms_abi)) DecodeOtb78(const void*,uint64_t,uint32_t,Info*),DecodeDcx78(const void*,uint64_t,uint32_t,Info*);
static uint8_t* guarded(uint64_t n,void**base,size_t*total){size_t page=sysconf(_SC_PAGESIZE);size_t inner=(n+page-1)/page*page;*total=inner+2*page;*base=mmap(0,*total,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);if(*base==MAP_FAILED)abort();if(inner&&mprotect((uint8_t*)*base+page,inner,PROT_READ|PROT_WRITE))abort();return(uint8_t*)*base+page+inner-n;}
int decode(int mode,const void*src,uint64_t sz,void*out,uint64_t cap,int64_t budget,uint32_t*hdr){
 Fn f[]={DecodeOtb78,DecodeDcx78};
 if(mode<0||mode>1||sz>1<<20||cap>1<<22)return -1;
 void*ib,*ob,*wb;size_t il,ol,wl;uint8_t*i=guarded(sz,&ib,&il),*o=guarded(cap,&ob,&ol);memcpy(i,src,sz);
 uint8_t *w=guarded(1<<20,&wb,&wl); Info inf={0};inf.work=w;inf.wc=1<<20;inf.p=o;inf.cap=cap;inf.budget=budget;
 int rc=f[mode](i,sz,160,&inf);
 hdr[0]=inf.sw;hdr[1]=inf.sh;hdr[2]=inf.detail;hdr[3]=inf.fmt;
 if(rc==1){uint64_t n=(uint64_t)inf.w*inf.h*4;if(n>cap)abort();memcpy(out,o,n);}
 munmap(ib,il);munmap(ob,ol);munmap(wb,wl);return rc;}
