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
#define N 2000
#ifndef SLOTS
#define SLOTS 128
#endif
extern MS int CacheAsyncPush(void*,void*);
extern MS void* CacheAsyncTake(void);
extern MS void CacheAsyncRelease(void*),CacheAsyncTrim(void);
extern _Atomic uint64_t cacheAsyncBytes;
extern _Atomic unsigned cacheAsyncAllocFails;
static _Atomic unsigned fail_alloc;
MS void*VirtualAlloc(void*p,size_t n,unsigned t,unsigned prot){(void)p;(void)t;(void)prot;if(atomic_exchange(&fail_alloc,0))return NULL;return malloc(n);}
MS int VirtualFree(void*p,size_t n,unsigned t){(void)n;(void)t;free(p);return 1;}
extern MS void CacheNormalPackCRC(void*,size_t);
extern MS int CacheNormalValidateCRC(void*,size_t);
extern _Atomic unsigned cacheAsyncQueued,cacheAsyncDrops;
static _Atomic unsigned done, processed, stale, gen=1, accepted, normal, dc;
static unsigned char seen[4*N];
static uint32_t get32(void *p,int i){uint32_t x;memcpy(&x,(char*)p+i,4);return x;}
static void put32(void *p,int i,uint32_t x){memcpy((char*)p+i,&x,4);}
static void *producer(void *arg){
 unsigned t=(uintptr_t)arg;uint8_t e[384]={0},pixels[270336];uint32_t *bg=(void*)(pixels+32);
 for(unsigned i=0;i<N;i++){
  unsigned k=t*N+i,w=1+(k%256),h=1+((k*17)%256);
  put32(e,288,k);put32(e,292,160);put32(e,296,atomic_load(&gen));
  put32(e,328,w);put32(e,332,h);put32(e,376,k%2?0x4a584c44:0);
  for(unsigned j=0;j<w*h;j++)bg[j]=(k^j)*0x1020304u;
  if(CacheAsyncPush(e,pixels))atomic_fetch_add(&accepted,1);
  // immediately recycle both source allocations: writer may not use them
  memset(e,0xCC,sizeof e);memset(pixels,0xCC,sizeof pixels);
  if(i==N/2&&t==1)atomic_store(&gen,2);
  if(i%37==0)usleep(20);
 }
 atomic_fetch_add(&done,1);return NULL;
}
static void *consumer(void *unused){
 (void)unused;
 for(;;){
   char *slot=CacheAsyncTake();
   if(!slot){if(atomic_load(&done)==4){slot=CacheAsyncTake();if(!slot)break;}else{usleep(20);continue;}}
   char *e=slot+64;uint32_t *bg=(void*)(*(char**)(slot+8)+32);
   unsigned k=get32(e,288),w=get32(e,328),h=get32(e,332);
   assert(k<4*N&&w==1+k%256&&h==1+(k*17)%256&&!seen[k]++);
   for(unsigned j=0;j<w*h;j++)assert(bg[j]==(k^j)*0x1020304u);
   assert(get32(e,376)==(k%2?0x4a584c44:0));
   if(get32(e,296)!=atomic_load(&gen))atomic_fetch_add(&stale,1);
   else if(k%2)atomic_fetch_add(&dc,1);
   else atomic_fetch_add(&normal,1);
   usleep(100); // simulated I/O, not physical disk
   if(!(k%31))CacheAsyncTrim();
   CacheAsyncRelease(slot);atomic_fetch_add(&processed,1);
 }
 return NULL;
}
static double sec(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
int main(void){
 uint8_t e[384]={0},p[270336]={0};put32(e,328,256);put32(e,332,256);
 for(int i=0;i<SLOTS;i++)assert(CacheAsyncPush(e,p));
 assert(!CacheAsyncPush(e,p));for(int i=0;i<SLOTS;i++){void *q=CacheAsyncTake();assert(q);CacheAsyncRelease(q);}
 assert(!CacheAsyncTake());
 uint64_t peak=cacheAsyncBytes;assert(peak==128ull*266240);
 CacheAsyncTrim();assert(cacheAsyncBytes==8ull*266240);
 printf("maximum 128 slots %llu bytes, after idle trim %llu bytes\n",(unsigned long long)peak,(unsigned long long)cacheAsyncBytes);
 for(int i=0;i<8;i++){assert(CacheAsyncPush(e,p));}
 atomic_store(&fail_alloc,1);assert(!CacheAsyncPush(e,p)&&cacheAsyncAllocFails==1);
 for(int i=0;i<8;i++){void*q=CacheAsyncTake();assert(q);CacheAsyncRelease(q);}
 assert(!CacheAsyncTake());
 double begin=sec();for(int i=0;i<10000;i++){assert(CacheAsyncPush(e,p));void*q=CacheAsyncTake();assert(q);CacheAsyncRelease(q);}
 printf("256x256 owned snapshot + claim/release: %.3f us/op (single-thread hot synthetic, no I/O)\n",(sec()-begin)*100.0);
 memset(p,0,sizeof p);assert(CacheNormalValidateCRC(p,262176)); // legacy
 size_t record=262176;CacheNormalPackCRC(p,record);assert(CacheNormalValidateCRC(p,record));
 for(unsigned i=0;i<1000;i++){unsigned x=(i*1673u+31)%record;p[x]^=1;assert(!CacheNormalValidateCRC(p,record));p[x]^=1;}
 assert(!CacheNormalValidateCRC(p,record-1));assert(!CacheNormalValidateCRC(p,31));
 put32(e,328,257);assert(!CacheAsyncPush(e,p));
 atomic_store(&cacheAsyncQueued,0);atomic_store(&cacheAsyncDrops,0);
 pthread_t producers[4],writer;double start=sec();assert(!pthread_create(&writer,0,consumer,0));
 for(uintptr_t i=0;i<4;i++)assert(!pthread_create(&producers[i],0,producer,(void*)i));
 for(int i=0;i<4;i++){assert(!pthread_join(producers[i],0));}double prod=sec()-start;
 assert(!pthread_join(writer,0));double all=sec()-start;
 assert(accepted==processed&&accepted==cacheAsyncQueued&&accepted+cacheAsyncDrops==4*N);
 assert(stale+normal+dc==processed&&processed>0&&cacheAsyncDrops>0);
 printf("PASS %d slots + full drop, oversize refused, 4 producers: %u exact snapshots, %u bounded drops, %u stale dropped, %u normal/%u DC, producer %.3f s / drain %.3f s (simulated IO)\n",SLOTS,accepted,cacheAsyncDrops,stale,normal,dc,prod,all);
}
