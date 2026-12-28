#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#define MS __attribute__((ms_abi))
typedef uint32_t(MS *crc)(const void*,size_t);
extern uint32_t MS CRCSerial(const void*,size_t),DCCacheCRC(const void*,size_t);
static crc f[]={CRCSerial,DCCacheCRC};
static uint32_t ref(const uint8_t*p,size_t n){uint32_t x=~0u;while(n--){x^=*p++;for(int i=0;i<8;i++)x=(x>>1)^((x&1)*0x82f63b78u);}return ~x;}
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t);return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
static uint32_t rng=0x2468accd;static uint32_t next(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static volatile uint32_t sink;
static void cases(uint8_t*p,size_t n,uint32_t expected){for(unsigned j=0;j<sizeof f/sizeof f[0];j++){uint32_t r=f[j](p,n);if(r!=expected){fprintf(stderr,"FAIL %u n=%zu: %08x != %08x\n",j,n,r,expected);abort();}}}
static int cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
int main(void){
 size_t pg=sysconf(_SC_PAGESIZE),cap=((262500+pg-1)/pg)*pg;
 uint8_t*m=mmap(NULL,cap+pg*2,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(m!=MAP_FAILED&&!mprotect(m+pg,cap,PROT_READ|PROT_WRITE));
 uint8_t*p=m+pg;for(size_t i=0;i<cap;i++)p[i]=next();uint8_t *end=p+cap;
 assert(ref((uint8_t*)"123456789",9)==0xe3069283);
 cases(end,0,0);
 for(size_t n=1;n<8192;n++){cases(end-n,n,CRCSerial(end-n,n));if(n<256)cases(p,n,ref(p,n));}
 for(size_t n=1;n<262500;n+=193){cases(end-n,n,CRCSerial(end-n,n));cases(p,n,CRCSerial(p,n));}
 for(int i=0;i<300;i++){size_t n=next()%262500,o=next()%(cap-n+1);cases(p+o,n,ref(p+o,n));}
 puts("CRC32C production: all guard boundaries, 300 independent random oracles, 11000+ lengths exact");
 const size_t lens[]={64,512,1535,1536,3072,16384,160*106*4+32,160*160*4+32,256*256*4+32};
 for(unsigned k=0;k<sizeof lens/sizeof lens[0];k++){
  size_t n=lens[k],iters=150000000/n;if(iters<1000)iters=1000;double med[2][9];
  for(int r=0;r<9;r++)for(int x=0;x<2;x++){
   int j=(r&1)?1-x:x;crc fn=f[j];uint64_t a=ns();uint32_t h=0;
   for(size_t i=0;i<iters;i++){h^=fn(p+(i&63),n);}
   uint64_t b=ns();sink=h;med[j][r]=(double)(b-a)/iters;
  }
  printf("%zu bytes:",n);for(int j=0;j<2;j++){qsort(med[j],9,sizeof(double),cmp);printf(" %9.2f",med[j][4]);}puts(" ns [serial/production]");fflush(stdout);
 }
 assert(!munmap(m,cap+pg*2));return 0;
}
