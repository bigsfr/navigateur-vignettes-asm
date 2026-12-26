#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdatomic.h>
#include <assert.h>
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define MS __attribute__((ms_abi))
#define N 300
#define LIMIT (128ull*266240)
extern MS int CacheAsyncPush(void*,void*);
extern MS void* CacheAsyncTake(void);
extern MS void CacheAsyncRelease(void*),CacheAsyncTrim(void);
extern _Atomic uint64_t cacheAsyncBytes;
extern _Atomic unsigned cacheAsyncQueued,cacheAsyncDrops,cacheAsyncAllocFails;
static _Atomic unsigned fail;
MS void*VirtualAlloc(void*p,size_t n,unsigned t,unsigned prot){(void)p;(void)t;(void)prot;assert(cacheAsyncBytes<=LIMIT);if(atomic_exchange(&fail,0))return NULL;return malloc(n);}
MS int VirtualFree(void*p,size_t n,unsigned t){(void)n;(void)t;free(p);return 1;}
static _Atomic unsigned next,finished,accepted,found;
static unsigned char hits[N];
static unsigned workers;
static unsigned W,H;
static char path[512];
static void put32(void *p,int i,uint32_t x){memcpy((char*)p+i,&x,4);}
static uint32_t get32(void *p,int i){uint32_t x;memcpy(&x,(char*)p+i,4);return x;}
static uint32_t pattern(unsigned k,unsigned j){ return (k+1)*0x1020304u ^ (j*7u); }
static void *producer(void *a){
 uint8_t e[384]={0},pixels[270336];uint32_t *bg=(void*)(pixels+32);
 for(;;){unsigned k=atomic_fetch_add(&next,1);if(k>=N)break;
  put32(e,288,k);put32(e,292,160);put32(e,296,1);put32(e,328,W);put32(e,332,H);put32(e,340,(uintptr_t)a);
  for(unsigned j=0;j<W*H;j++)bg[j]=pattern(k,j);
  if(CacheAsyncPush(e,pixels))accepted++;
  memset(e,0xCC,sizeof e);memset(pixels,0xCC,sizeof pixels);
  assert(cacheAsyncBytes<=LIMIT);
 }
 finished++;return NULL;
}
static void *consumer(void *a){(void)a;for(;;){char *q=CacheAsyncTake();if(!q){if(finished==workers){q=CacheAsyncTake();if(!q)break;}else{usleep(50);continue;}}
  char *e=q+64;unsigned k=get32(e,288);assert(k<N&&get32(e,328)==W&&get32(e,332)==H);
  uint32_t *bg=(void*)(*(char**)(q+8)+32);for(unsigned j=0;j<W*H;j++)assert(bg[j]==pattern(k,j));
  assert(!hits[k]++);char name[1024];snprintf(name,sizeof name,"%s/%u",path,k);FILE*f=fopen(name,"wb");assert(f&&fwrite(bg,4,W*H,f)==W*H&&!fclose(f));
  usleep(1800);CacheAsyncRelease(q);found++;
 }return NULL;}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
int main(int argc,char**argv){assert(argc==3);strncpy(path,argv[2],sizeof path-1);int v75=!strcmp(argv[1],"V75");W=160;H=90;
 uint8_t e[384]={0},p[270336]={0};put32(e,328,256);put32(e,332,256);unsigned cap=0;
 for(;CacheAsyncPush(e,p);cap++){assert(cap<512);}assert(cap==128&&cacheAsyncBytes==LIMIT);
 for(unsigned i=0;i<cap;i++){void*q=CacheAsyncTake();assert(q);CacheAsyncRelease(q);}CacheAsyncTrim();assert(cacheAsyncBytes==8ull*266240);
 // failure on ninth slot after reserve; rollback + accounting exact
 for(unsigned i=0;i<8;i++)assert(CacheAsyncPush(e,p));
 uint64_t before=cacheAsyncBytes;fail=1;assert(!CacheAsyncPush(e,p)&&cacheAsyncBytes==before&&cacheAsyncAllocFails==1);
 for(unsigned i=0;i<8;i++){void*q=CacheAsyncTake();assert(q);CacheAsyncRelease(q);}
 for(unsigned w=4;w<=12;w+=2)for(unsigned repeat=0;repeat<3;repeat++){
  workers=w;next=finished=accepted=found=0;memset(hits,0,sizeof hits);CacheAsyncTrim();
  pthread_t t[12],wr;double start=now();assert(!pthread_create(&wr,0,consumer,0));
  for(unsigned i=0;i<w;i++)assert(!pthread_create(t+i,0,producer,(void*)(uintptr_t)i));
  for(unsigned i=0;i<w;i++)assert(!pthread_join(t[i],0));
  double prod=now()-start;assert(!pthread_join(wr,0));double total=now()-start;
  assert(found==accepted && !CacheAsyncTake() && cacheAsyncBytes<=LIMIT);
  unsigned reopen=0;
  for(unsigned k=0;k<N;k++){char name[1024];snprintf(name,sizeof name,"%s/%u",path,k);if(!hits[k])continue;FILE*f=fopen(name,"rb");assert(f);for(unsigned j=0;j<W*H;j++){uint32_t x;assert(fread(&x,4,1,f)==1&&x==pattern(k,j));}assert(fgetc(f)==EOF&&!fclose(f));assert(!unlink(name));reopen++;}
  assert(reopen==accepted);if(v75)assert(accepted==N);else assert(accepted<N);
  printf("%s %2u lanes run %u: accepted=%u reopens=%u producer=%.2f ms drain=%.2f ms peak_reserved=%llu\n",argv[1],w,repeat+1,accepted,reopen,prod*1000,total*1000,(unsigned long long)cacheAsyncBytes);
 }
 CacheAsyncTrim();assert(cacheAsyncBytes<=8ull*266240);puts("max payload ceiling / allocation failure rollback / exact all reopens / trim PASS");
}
