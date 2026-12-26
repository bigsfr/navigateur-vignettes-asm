#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#define MS __attribute__((ms_abi))
extern MS void WlInverseCrossColor(void*,uint64_t,uint32_t);
static uint32_t rng=0x9e3779b9;static uint32_t next(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static void ref(uint32_t*p,size_t n,uint32_t t){for(size_t i=0;i<n;i++){uint32_t x=p[i];int g=(int8_t)(x>>8),r=((x>>16)+(((int8_t)t*g)>>5))&255;int b=(x+(((int8_t)(t>>8)*g)>>5)+(((int8_t)(t>>16)*(int8_t)r)>>5))&255;p[i]=(x&0xff00ff00u)|(uint32_t)r<<16|b;}}
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return 1000000000ull*t.tv_sec+t.tv_nsec;}
int main(void){
 size_t pg=4096;uint8_t *base=mmap(NULL,pg*3,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(base!=MAP_FAILED);assert(!mprotect(base+pg,pg,PROT_READ|PROT_WRITE));uint32_t expected[257];
 for(unsigned n=0;n<=257;n++)for(int k=0;k<64;k++){uint32_t*p=(uint32_t*)(base+2*pg-n*4),t=next();for(unsigned i=0;i<n;i++)expected[i]=p[i]=next();ref(expected,n,t);WlInverseCrossColor(p,n,t);assert(!memcmp(p,expected,n*4));}
 assert(!munmap(base,pg*3));puts("16512 guarded lengths/coefficient tests exact (0..257)");
 const size_t n=3840ull*2160;uint32_t *a=malloc(n*4),*b=malloc(n*4),*src=malloc(n*4);assert(a&&b&&src);for(size_t i=0;i<n;i++)src[i]=next();uint32_t coeff=0x80597f;
 for(int k=0;k<5;k++)for(int j=0;j<2;j++){int mode=(j+k)&1;uint32_t *p=mode?b:a;memcpy(p,src,n*4);uint64_t t=ns();for(size_t i=0;i<n;i+=32){if(mode)WlInverseCrossColor(p+i,32,coeff);else ref(p+i,32,coeff);}printf("cross %s %.3f ms\n",mode?"new":"reference-C",(ns()-t)/1e6);if(j)assert(!memcmp(a,b,n*4));}
 free(a);free(b);free(src);
}
