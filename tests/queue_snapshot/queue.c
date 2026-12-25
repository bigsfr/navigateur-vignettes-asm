#include <stdint.h>
#include <stdatomic.h>
#include <assert.h>
#include <stdio.h>
#include <pthread.h>
#define MS __attribute__((ms_abi))
extern uint32_t MS ClaimQueueIndex(void);
extern void MS PublishQueueBounds(uint32_t,uint32_t);
extern uint32_t count,visStart,visEnd,windowGen;
extern _Atomic uint64_t queueTicket;
#if INJECT
extern uint32_t raceOnce;
#endif
static _Atomic unsigned seen[2000];
static void *drain(void *arg){
    (void)arg;
    for(;;){uint32_t x=ClaimQueueIndex();if(x==UINT32_MAX)return NULL;assert(x<2000);assert(atomic_fetch_add(&seen[x],1)==0);}
}
int main(void){
    count=20;PublishQueueBounds(8,12);
    const uint32_t expected[]={8,9,10,11,12,7,13,6,14,5,15,4,16,3,17,2,18,1,19,0};
    for(uint32_t i=0;i<20;i++)assert(ClaimQueueIndex()==expected[i]);
    uint64_t exhausted=queueTicket;for(int i=0;i<10000;i++)assert(ClaimQueueIndex()==UINT32_MAX);
    assert(queueTicket==exhausted);
    count=2000;PublishQueueBounds(400,464);assert(ClaimQueueIndex()==400);
#if INJECT
    raceOnce=1;assert(ClaimQueueIndex()==800);assert(ClaimQueueIndex()==801);
    puts("PASS: scroll injected just before CAS; no new cursor consumed using old bounds");
#endif
    PublishQueueBounds(1000,1064);
    pthread_t workers[4];for(int i=0;i<4;i++)assert(!pthread_create(&workers[i],NULL,drain,NULL));
    for(int i=0;i<4;i++)assert(!pthread_join(workers[i],NULL));
    for(int i=0;i<2000;i++)assert(seen[i]==(i>=872&&i<1192));
    for(uint32_t n=1;n<80;n++)for(uint32_t lo=0;lo<=n;lo++)for(uint32_t hi=lo;hi<=n;hi++){
        count=n;PublishQueueBounds(lo,hi);int left=(int)lo-1,right=(int)hi;
        for(uint32_t i=lo;i<hi;i++)assert(ClaimQueueIndex()==i);
        while(left>=0||right<(int)n){
            if(right<(int)n)assert(ClaimQueueIndex()==(unsigned)right++);
            if(left>=0)assert(ClaimQueueIndex()==(unsigned)left--);
        }
        assert(ClaimQueueIndex()==UINT32_MAX);
    }
    count=0;PublishQueueBounds(0,0);assert(ClaimQueueIndex()==UINT32_MAX);
    puts("PASS: visible-first, bounded idle, four concurrent consumers, empty window");
}
