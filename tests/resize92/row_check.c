#define _GNU_SOURCE
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include <sys/mman.h>
#include <unistd.h>
#define M __attribute__((ms_abi))
typedef void(M *Row)(const uint32_t*,const uint32_t*,const uint32_t*,uint32_t*,unsigned,unsigned);
extern M void ThumbOpaqueRow92(const uint32_t*,const uint32_t*,const uint32_t*,uint32_t*,unsigned,unsigned);
static Row f[]={ThumbOpaqueRow92};static uint32_t rng=0x5bfc93;static unsigned rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static unsigned px(unsigned a,unsigned b,unsigned c,unsigned d,unsigned fx,unsigned fy){unsigned r=0xff000000;for(int i=0;i<24;i+=8){unsigned t=(((a>>i)&255)*(256-fx)+((b>>i)&255)*fx+128)>>8,bot=(((c>>i)&255)*(256-fx)+((d>>i)&255)*fx+128)>>8;r|=((t*(256-fy)+bot*fy+128)>>8)<<i;}return r;}
static void table(unsigned*tab,unsigned sw,unsigned tw){for(unsigned x=0;x<tw;x++){int64_t v=((int64_t)(2*x+1)*sw*128)/tw-128;if(v<0)v=0;if(v>(sw-1)*256LL)v=(sw-1)*256LL;tab[x]=v>>8;tab[x+256]=tab[x]+1<sw?tab[x]+1:tab[x];tab[x+512]=v&255;}}
static uint32_t* guard(unsigned n,void**base,size_t *len){size_t page=sysconf(_SC_PAGESIZE),sz=((size_t)n*4+page-1)/page*page;*len=sz+2*page;*base=mmap(NULL,*len,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(*base!=MAP_FAILED&&!mprotect((char*)*base+page,sz,PROT_READ|PROT_WRITE));return (uint32_t*)((char*)*base+page+sz-n*4);}
static void run(unsigned sw,unsigned tw,int loops){
 void*a0,*a1,*ao;size_t l0,l1,lo;uint32_t*s0=guard(sw,&a0,&l0),*s1=guard(sw,&a1,&l1),*out=guard(tw,&ao,&lo);unsigned t[768],ref[256];table(t,sw,tw);unsigned fy=rnd()&255;
 for(unsigned i=0;i<sw;i++){s0[i]=rnd();s1[i]=rnd();}for(unsigned x=0;x<tw;x++)ref[x]=px(s0[t[x]],s0[t[x+256]],s1[t[x]],s1[t[x+256]],t[x+512],fy);
 for(unsigned j=0;j<1;j++){f[j](s0,s1,t,out,tw,fy);if(memcmp(out,ref,tw*4)){fprintf(stderr,"mismatch sw%u tw%u fy%u variant%u\n",sw,tw,fy,j);abort();}}
 (void)loops;
 munmap(a0,l0);munmap(a1,l1);munmap(ao,lo);
}
int main(void){for(unsigned i=1;i<=256;i++)for(unsigned j=0;j<6;j++)run(j==0?1:j==1?i:j==2?i+1:j==3?16384:1+rnd()%4096,i,0);puts("1536 exact guarded row geometries, independent reference");return 0;}
