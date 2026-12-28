#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#define M __attribute__((ms_abi))
extern M unsigned Exr93Adler(const uint8_t*,size_t);
extern M void Exr93Unpredict(uint8_t*,size_t),Exr93Unshuffle(const uint8_t*,size_t,uint8_t*);
static uint32_t rng=0x9329ac87;static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static unsigned adler(const uint8_t*p,size_t n){unsigned a=1,b=0;for(size_t i=0;i<n;i++){a=(a+p[i])%65521;b=(b+a)%65521;}return b<<16|a;}
static void pred(uint8_t*p,size_t n){for(size_t i=1;i<n;i++)p[i]+=p[i-1]-128;}
static void shuffle(const uint8_t*p,size_t n,uint8_t*out){for(size_t i=0;i<n/2;i++){out[2*i]=p[i];out[2*i+1]=p[n/2+i];}}
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
static int cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
int main(void){size_t pg=sysconf(_SC_PAGESIZE),cap=1024*1024;uint8_t *im=mmap(NULL,cap+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0),*om=mmap(NULL,cap+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(im!=MAP_FAILED&&om!=MAP_FAILED&&!mprotect(im+pg,cap,PROT_READ|PROT_WRITE)&&!mprotect(om+pg,cap,PROT_READ|PROT_WRITE));uint8_t *ref=malloc(cap),*expected=malloc(cap);assert(ref&&expected);unsigned cases=0;
 for(int k=0;k<12000;k++){size_t n=k<10000?(size_t)k:(rnd()%cap+1);uint8_t*p=im+pg+cap-n,*out=om+pg+cap-n;for(size_t i=0;i<n;i++)p[i]=k%4==0?255:k%4==1?0:rnd();assert(Exr93Adler(p,n)==adler(p,n));memcpy(ref,p,n);pred(ref,n);Exr93Unpredict(p,n);assert(!memcmp(p,ref,n));if(!(n&1)){shuffle(ref,n,expected);Exr93Unshuffle(p,n,out);assert(!memcmp(out,expected,n));}cases++;}
 printf("PASS %u guarded boundary/random lengths, exact independent Adler32/delta/reorder oracles\n",cases);fflush(stdout);
 for(size_t n=368640;n<=737280;n*=2){uint8_t*p=im+pg+cap-n,*out=om+pg+cap-n;for(size_t i=0;i<n;i++)p[i]=rnd();memcpy(ref,p,n);double t[2][9];unsigned count=100;for(int rep=0;rep<9;rep++)for(int j=0;j<2;j++){int mode=(j+rep)&1;uint64_t start=ns();unsigned volatile h=0;for(unsigned i=0;i<count;i++){memcpy(p,ref,n);if(mode){h^=Exr93Adler(p,n);Exr93Unpredict(p,n);Exr93Unshuffle(p,n,out);}else{h^=adler(p,n);pred(p,n);shuffle(p,n,out);}}t[mode][rep]=(ns()-start)/(1000.0*count);(void)h;}for(int j=0;j<2;j++)qsort(t[j],9,sizeof(double),cmp);printf("%zu raw bytes: independent scalar oracle %.2f us / production SIMD %.2f us\n",n,t[0][4],t[1][4]);fflush(stdout);}return 0;}
