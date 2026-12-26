#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#include <unistd.h>
#define WIN __attribute__((ms_abi))
#define N 1048576u
#define SIZE 384
#define MAXB 268435456ull
uint8_t *entries;
uint32_t count,readyCount,scanQuiesce,paintActive,queueCount,visStart,visEnd,windowGen;
uint64_t cacheBytes,queueTicket,residentBits[N/64],workerWakeEvents[16],lastEvictLogTick,visitsOld,visitsNew;
char szFmtEvict[1];
static unsigned freed, sequence[4096];
static _Atomic unsigned repeatDelete;
static _Atomic int concurrent;
static int *live;
uint64_t WIN GetTickCount64(void){return 0;}
void WIN LogFmt4(void){}
int WIN DeleteObject(uint64_t h){
 assert(h && h<=N);
 if(atomic_load(&concurrent)){if(__atomic_exchange_n(&live[h-1],0,__ATOMIC_SEQ_CST)!=1) repeatDelete++;}
 else {assert(freed<4096);sequence[freed++]=h-1;}
 return 1;
}
void WIN EvictThumbs(void),WIN EvictOld(void),WIN EvictThumbsTimed(void),WIN EvictOldTimed(void),WIN ResidentReset(void),WIN WorkerWakeInit(void),WIN WorkerWakeAll(void),WIN WorkerWait(unsigned);
void WIN PublishQueueBounds(unsigned,unsigned),WIN PublishResident(void*,uint64_t);
int WIN ResidentNext(unsigned),WIN ClaimQueueIndex(void);
static inline uint32_t *state(unsigned i){return (uint32_t*)(entries+(size_t)i*SIZE);}
static inline uint64_t *thumb(unsigned i){return (uint64_t*)(entries+(size_t)i*SIZE+8);}
static void seed(unsigned i,unsigned wh){
 unsigned char *p=entries+(size_t)i*SIZE; *thumb(i)=i+1;
 *(uint32_t*)(p+328)=wh;*(uint32_t*)(p+332)=wh;
 PublishResident(p,i);
}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
static void setup(unsigned n,unsigned mode){
 count=queueCount=n;visStart=n-1100;visEnd=n-1036;
 readyCount=cacheBytes=0;freed=visitsOld=visitsNew=0;ResidentReset();
 unsigned residents=mode==0?2049:mode==1?2048:2048;
 for(unsigned i=n-residents;i<n;i++)seed(i,mode==1?256:64);
 if(mode==2){/* 2048 thumbnails, no pressure. */}
 if(mode==3){/* RAM pressure only, almost all residents protected by window. */
  visStart=n-2048;visEnd=n-512;
  for(unsigned i=n-residents;i<n;i++){*(uint32_t*)(entries+(size_t)i*SIZE+328)=256;*(uint32_t*)(entries+(size_t)i*SIZE+332)=256;}
  cacheBytes=(uint64_t)residents*256*256*4;
 }
}
static void compare(unsigned n,unsigned mode){
 double sum[2]={0};uint64_t visits[2]={0};unsigned expected[4096],num=0,rc=0;uint64_t bytes=0;
 for(unsigned rep=0;rep<14;rep++){
  unsigned k=rep&1;setup(n,mode);
  if(rep<2){if(k) EvictThumbs();else EvictOld();visits[k]=k?visitsNew:visitsOld;}
  else {double t=now();if(k)EvictThumbsTimed();else EvictOldTimed();sum[k]+=now()-t;}
  if(!k){num=freed;memcpy(expected,sequence,num*4);rc=readyCount;bytes=cacheBytes;}
  else {assert(num==freed&&!memcmp(expected,sequence,num*4));assert(rc==readyCount&&bytes==cacheBytes);
   unsigned actual=0;
   for(unsigned i=n-2049;i<n;i++) {unsigned has=(*state(i)==1);actual+=has;assert(has==!!(residentBits[i/64]&(1ull<<(i%64))));if(i>=visStart&&i<visEnd)assert(has);}
   assert(actual==readyCount);
  }
  /* Clear prior entries before next same geometry without counting as eviction. */
  memset(entries+(size_t)(n-2049)*SIZE,0,2049*SIZE);
 }
 printf("N=%u mode=%u old %.3f ms new %.3f ms candidate visits %lu -> %lu evicted %u (timing uninstrumented)\n",n,mode,sum[0]/6,sum[1]/6,visits[0],visits[1],num);
}
typedef struct {pthread_mutex_t m;pthread_cond_t c;int signal;} Event;
static Event events[12];static int created;static _Atomic unsigned waits[12],wakes[12],sleepCalls;
static int injectFail;
static _Atomic int waitFail;
uint64_t WIN CreateEventA(void *a,int manual,int initial,void *name){
 assert(!a&&!manual&&!initial&&!name);
 unsigned i=created++;
 if(injectFail&&i==2)return 0;
 pthread_mutex_init(&events[i].m,0);pthread_cond_init(&events[i].c,0);events[i].signal=0;
 return i+1;
}
int WIN SetEvent(uint64_t h){Event *e=&events[h-1];pthread_mutex_lock(&e->m);e->signal=1;pthread_cond_signal(&e->c);pthread_mutex_unlock(&e->m);return 1;}
uint32_t WIN WaitForSingleObject(uint64_t h,unsigned ms){
 if(waitFail)return UINT32_MAX;
 Event *e=&events[h-1];struct timespec ts;clock_gettime(CLOCK_REALTIME,&ts);ts.tv_nsec+=ms*1000000ull;ts.tv_sec+=ts.tv_nsec/1000000000;ts.tv_nsec%=1000000000;
 pthread_mutex_lock(&e->m);waits[h-1]++;while(!e->signal){if(pthread_cond_timedwait(&e->c,&e->m,&ts))break;}
 int got=e->signal;e->signal=0;pthread_mutex_unlock(&e->m);if(got) wakes[h-1]++;return got?0:258;
}
void WIN Sleep(unsigned ms){sleepCalls++;usleep(ms*1000);}
static _Atomic int running;
static _Atomic unsigned claims;
static _Atomic uint64_t firstClaimNs;
static _Atomic unsigned idleOld,oldPoll;
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return 1000000000ull*t.tv_sec+t.tv_nsec;}
static double cpu(void){struct timespec t;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
static void *consumer(void *arg){unsigned id=(uintptr_t)arg;while(atomic_load(&running)){
 int i=ClaimQueueIndex();
 if(i<0){if(idleOld){oldPoll++;Sleep(5);}else WorkerWait(id);continue;}
 uint64_t zero=0,n=ns();atomic_compare_exchange_strong(&firstClaimNs,&zero,n);claims++;
 }return 0;}
static int sortDouble(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
static void waittest(int old){
 pthread_t th[12];count=0;queueCount=0;visStart=visEnd=0;queueTicket=0;claims=0;
 idleOld=old;oldPoll=0;running=1;for(unsigned i=0;i<12;i++){waits[i]=wakes[i]=0;pthread_create(&th[i],0,consumer,(void*)(uintptr_t)i);}
 double c0=cpu();usleep(1000000);double c1=cpu();
 unsigned idleCalls=old?oldPoll:0;if(!old)for(unsigned i=0;i<12;i++)idleCalls+=waits[i];
 double delays[24],drain[24];
 for(unsigned j=0;j<24;j++){
  usleep(1000+(j*1517)%5000);
  firstClaimNs=0;claims=0;count=100;
  uint64_t t=ns();PublishQueueBounds(0,100);
  while(claims<100){assert(ns()-t<500000000);usleep(50);}
  delays[j]=(firstClaimNs-t)/1e6;drain[j]=(ns()-t)/1e6;
 }
 running=0;WorkerWakeAll();for(unsigned i=0;i<12;i++)pthread_join(th[i],0);
 qsort(delays,24,sizeof(double),sortDouble);qsort(drain,24,sizeof(double),sortDouble);
 printf("%s idle 1s: %u waits/polls, CPU %.3f ms; n=24 first claim median %.3f p95 %.3f ms, full queue median %.3f p95 %.3f ms\n",old?"Sleep(5)":"events",idleCalls,c1-c0,(delays[11]+delays[12])/2,delays[22],(drain[11]+drain[12])/2,drain[22]);
 if(!old)for(unsigned i=0;i<12;i++)assert(wakes[i]>=1);
}
static void *producer(void *arg){
 unsigned id=(uintptr_t)arg;
 for(unsigned k=0;k<20000;k++){
  unsigned i=(id*8192)+(k%8192); uint32_t e=0;
  if(!__atomic_compare_exchange_n(state(i),&e,3,0,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST))continue;
  assert(__atomic_exchange_n(&live[i],1,__ATOMIC_SEQ_CST)==0);seed(i,160);
 }
 return 0;
}
int main(void){
 entries=calloc(N,SIZE);live=calloc(N,sizeof(int));assert(entries&&live);
 /* Populate metadata throughout the inventory, committing every entry page. */
 for(unsigned i=0;i<N;i++) *(uint64_t*)(entries+(size_t)i*SIZE+16)=i+1;
 for(unsigned mode=0;mode<4;mode++)for(unsigned n=38000;n<=N;n=n==38000?250000:n==250000?N:N+1)compare(n,mode);
 /* concurrent publishers cannot reuse a handle before UI clears its bit and state. */
 count=queueCount=32768;visStart=10000;visEnd=10100;readyCount=cacheBytes=0;ResidentReset();concurrent=1;
 pthread_t t[4];for(unsigned i=0;i<4;i++)pthread_create(&t[i],0,producer,(void*)(uintptr_t)i);
 for(unsigned i=0;i<500;i++){EvictThumbs();usleep(20);}
 for(unsigned i=0;i<4;i++)pthread_join(t[i],0);
 EvictThumbs();unsigned n=0;uint64_t b=0;
 for(unsigned i=0;i<count;i++){int r=*state(i)==1;assert(r==live[i]);assert(r==!!(residentBits[i/64]&(1ull<<(i%64))));n+=r;b+=r*160*160*4;}
 assert(n==readyCount&&b==cacheBytes&&!repeatDelete);
 ResidentReset();assert(ResidentNext(0)==N);
 residentBits[0]=1ull|(1ull<<63);residentBits[1]=1;residentBits[N/64-1]=1ull<<63;
 assert(ResidentNext(0)==0&&ResidentNext(1)==63&&ResidentNext(63)==63&&ResidentNext(64)==64&&ResidentNext(65)==N-1&&ResidentNext(N-1)==N-1&&ResidentNext(N)==N);
 ResidentReset();assert(ResidentNext(0)==N);
 scanQuiesce=1;readyCount=2049;cacheBytes=MAXB+1;visitsNew=0;EvictThumbs();assert(!visitsNew&&!paintActive);scanQuiesce=0;
 printf("publication/eviction 4x20000 attempts, %u live, exact bitmap/counter/bytes, no double delete\n",n);
 WorkerWakeInit();for(unsigned i=0;i<12;i++)assert(workerWakeEvents[i]);
 waittest(1);waittest(0);WorkerWakeAll();for(unsigned i=0;i<12;i++){double t0=now();WorkerWait(i);assert(now()-t0<100);}
 /* Failure fallback independently: missing slot stays responsive with old poll. */
 uint64_t save=workerWakeEvents[2];workerWakeEvents[2]=0;unsigned before=sleepCalls;WorkerWait(2);assert(sleepCalls==before+1);workerWakeEvents[2]=save;
 waitFail=1;before=sleepCalls;WorkerWait(2);assert(sleepCalls==before+1);waitFail=0;
 puts("stored signals, twelve independent waits and missing event and WAIT_FAILED fallback OK");
}
