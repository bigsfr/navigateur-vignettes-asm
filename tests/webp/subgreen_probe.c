#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include <sys/mman.h>
extern __attribute__((ms_abi)) void WlInverseSubtractGreen(void*,uint64_t),Scalar(void*,uint64_t);
static uint32_t rng=42;static uint32_t next(){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return 1e3*t.tv_sec+t.tv_nsec/1e6;}
static int cmpd(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return(x>y)-(x<y);}
int main(){uint8_t *m=mmap(NULL,12288,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(m!=MAP_FAILED&&!mprotect(m+4096,4096,PROT_READ|PROT_WRITE));uint8_t a[1024],b[1024];
 for(int n=0;n<128;n++)for(int shift=0;shift<32;shift++){uint8_t*e=m+8192-n*4-shift;for(int j=0;j<n*4;j++)e[j]=next();memcpy(a,e,n*4);memcpy(b,e,n*4);Scalar(a,n);WlInverseSubtractGreen(e,n);assert(!memcmp(e,a,n*4));for(int j=0;j<n;j++){unsigned g=b[j*4+1];assert(e[j*4]==(uint8_t)(b[j*4]+g)&&e[j*4+2]==(uint8_t)(b[j*4+2]+g)&&e[j*4+1]==g&&e[j*4+3]==b[j*4+3]);}}
 munmap(m,12288);size_t n=3840u*2160u;uint32_t*x=malloc(n*4),*y=malloc(n*4);assert(x&&y);for(size_t i=0;i<n;i++)x[i]=next();double old[9],fast[9];for(int i=0;i<9;i++){memcpy(y,x,n*4);double t=now();Scalar(y,n);old[i]=now()-t;memcpy(y,x,n*4);t=now();WlInverseSubtractGreen(y,n);fast[i]=now()-t;}qsort(old,9,sizeof(double),cmpd);qsort(fast,9,sizeof(double),cmpd);printf("4096 guarded/alignment/tail cases exact; 4K transform scalar %.3f ms vs AVX2 %.3f ms (%.2fx), 9 alternating\n",old[4],fast[4],old[4]/fast[4]);free(x);free(y);}
