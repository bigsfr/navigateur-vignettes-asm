#define _GNU_SOURCE
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <assert.h>
#include <sys/mman.h>
#include <unistd.h>
#include <sched.h>
#define MAX 1048576u
#define ES 384u
#define MS __attribute__((ms_abi))
MS void resetNew(unsigned),resetOld(unsigned),republishZero(void*);
uint32_t count;
unsigned char *entries;
uint64_t residentBits[MAX/64];
static uint32_t seq[MAX],expected[MAX],calls,nown;
static int checks;
MS int DeleteObject(uintptr_t h){
 if(h==0||h>MAX||calls>=MAX) abort();
 seq[calls++]=h;
 return 1;
}
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC_RAW,&t);return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
static uint32_t rng=123;
static uint32_t r(void){rng^=rng<<13;rng^=rng>>17;return rng^=rng<<5;}
static void paint(unsigned n,unsigned own,unsigned seed,int fullcheck){
 rng=seed;
 count=n;calls=0;nown=0;memset(residentBits,0,sizeof(residentBits));
 if(n){memset(entries,0xad,(size_t)n*ES);for(unsigned i=0;i<n;i++){
   unsigned char*p=entries+(size_t)i*ES;
   *(uint32_t*)p=r()&1?0:2;*(uint64_t*)(p+8)=0;
 }}
 while(nown<own){unsigned idx=r()%n;uint64_t bit=1ull<<(idx%64);
  if(residentBits[idx/64]&bit)continue;
  residentBits[idx/64]|=bit;unsigned char*p=entries+(size_t)idx*ES;
  *(uint32_t*)p=1; *(uint64_t*)(p+8)=idx+1;nown++;
 }
 if(fullcheck){
 unsigned k=0;
 for(unsigned i=0;i<n;i++)if(*(uint64_t*)(entries+(size_t)i*ES+8))expected[k++]=i+1;
 assert(k==own);
 }
 if(n<MAX&&n%64)residentBits[n/64]|=1ull<<(n%64); // forbidden sentinel in tail
}
static void check(unsigned n,int reuse,int new){
 assert(calls==nown);for(unsigned j=0;j<calls;j++)assert(seq[j]==expected[j]);
 assert(count==(reuse?n:0));for(unsigned j=0;j<MAX/64;j++)assert(residentBits[j]==0);
 if(!reuse){
  // Already-deleted handles cannot survive physically; all other discarded
  // fields are unreachable. New publish starts from production AddFile.zero.
  for(unsigned j=0;j<calls;j++)assert(!*(uint64_t*)(entries+(size_t)(seq[j]-1)*ES+8));
  unsigned m=n<73?n:73;for(unsigned i=0;i<m;i++){
   unsigned idx=m>1?(unsigned)((uint64_t)i*(n-1)/(m-1)):0;
   unsigned char*p=entries+(size_t)idx*ES;republishZero(p);
   for(unsigned j=0;j<ES;j++)assert(p[j]==0);
  }
 }else{
 for(unsigned i=0;i<n;i++){unsigned char*p=entries+(size_t)i*ES;
  for(unsigned j=0;j<ES;j++){int cleared=j<4||(j>=8&&j<16)||(j>=292&&j<300)||(j>=320&&j<344)||j>=348;assert(p[j]==(cleared?0:0xad));}
 }}
 (void)new;checks++;
}
static void alloc(unsigned n){
 long pg=sysconf(_SC_PAGESIZE);size_t l=(size_t)n*ES, a=(l+pg-1)/pg*pg;
 // Last valid descriptor immediately precedes a no-access page.
 unsigned char*b=mmap(0,a+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(b!=MAP_FAILED);
 if(a){assert(mprotect(b+pg,a,PROT_READ|PROT_WRITE)==0);}
 entries=b+pg+a-l;
}
static void release(unsigned n){long pg=sysconf(_SC_PAGESIZE);size_t l=(size_t)n*ES,a=(l+pg-1)/pg*pg;assert(!munmap(entries-pg-a+l,a+2*pg));entries=0;}
static void casecheck(unsigned n,unsigned own,unsigned seed){
 alloc(n);for(int reuse=0;reuse<2;reuse++)for(int new=0;new<2;new++){
  paint(n,own,seed,1);(new?resetNew:resetOld)(reuse);check(n,reuse,new);
 }release(n);
}
int main(void){
 // Pin the comparative test, respecting the cloud affinity mask.
 cpu_set_t avail,one;CPU_ZERO(&avail);assert(sched_getaffinity(0,sizeof(avail),&avail)==0);
 int cpu=0;while(cpu<CPU_SETSIZE&&!CPU_ISSET(cpu,&avail))cpu++;assert(cpu<CPU_SETSIZE);
 CPU_ZERO(&one);CPU_SET(cpu,&one);assert(sched_setaffinity(0,sizeof(one),&one)==0);
 unsigned edges[]={0,1,2,63,64,65,127,128,129,300,1024,8128,16385};
 for(unsigned k=0;k<sizeof(edges)/sizeof(edges[0]);k++){
  unsigned n=edges[k];casecheck(n,0,213+k);casecheck(n,n,982+k);casecheck(n,n/9,71+k);
 }
 for(unsigned i=0;i<80;i++){unsigned n=(i*383+3)%4096;casecheck(n,i%(n+1),88234+i);}
 casecheck(MAX,512,836); // highest valid index checked during zoom, guarded tail
 fprintf(stderr,"PASS %d reset/state/deletion cases; pinned CPU %d; OS/GDI mocked, no display or window measurement\n",checks,cpu);
 puts("count,residents,pair,variant,elapsed_ns,deletes");
 unsigned nsizes[]={16,300,10000,100000,500000},owns[]={8,64,128,512,512};
 for(unsigned k=0;k<5;k++){unsigned n=nsizes[k],own=owns[k];alloc(n);
 for(unsigned pair=0;pair<13;pair++)for(unsigned side=0;side<2;side++){
  unsigned new=(side+pair)&1;paint(n,own,619+pair,0);
  uint64_t t=ns();(new?resetNew:resetOld)(0);uint64_t dt=ns()-t;
  assert(calls==own);printf("%u,%u,%u,%s,%llu,%u\n",n,own,pair,new?"new":"old",(unsigned long long)dt,calls);
 }release(n);}
 return 0;
}
