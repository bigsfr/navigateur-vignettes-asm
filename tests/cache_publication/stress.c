#include <stdatomic.h>
#include <stdint.h>
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#define MS __attribute__((ms_abi))
#define RUNS 200000
extern void MS PublishReady(void*), MS ReleaseReady(void*);
extern _Atomic uint32_t readyCount,doneCount;
extern _Atomic uint64_t cacheBytes,residentBits;
_Alignas(64) static unsigned char entry[384];
#define STATE ((_Atomic uint32_t*)(entry+E_STATE))
static void *producer(void *arg){
    (void)arg;
    for(unsigned i=0;i<RUNS;i++){
        while(atomic_load_explicit(STATE,memory_order_acquire)!=0){}
        atomic_store_explicit(STATE,3,memory_order_relaxed);
        uint32_t w=112,h=96; uint64_t hbitmap=1;
        memcpy(entry+328,&w,4); memcpy(entry+332,&h,4);
        memcpy(entry+E_THUMB,&hbitmap,8);
        PublishReady(entry);
    }
    return NULL;
}
static void *consumer(void *arg){
    (void)arg;
    for(unsigned i=0;i<RUNS;i++){
        while(atomic_load_explicit(STATE,memory_order_acquire)!=1){}
        assert(atomic_load(&readyCount)==1);
        assert(atomic_load(&residentBits)==1);
        assert(atomic_load(&cacheBytes)==112u*96u*4u);
        ReleaseReady(entry);
    }
    return NULL;
}
int main(void){
    pthread_t p,c; assert(!pthread_create(&p,NULL,producer,NULL)); assert(!pthread_create(&c,NULL,consumer,NULL));
    assert(!pthread_join(p,NULL)); assert(!pthread_join(c,NULL));
    assert(!atomic_load(STATE)&&!atomic_load(&readyCount)&&!atomic_load(&cacheBytes));
    assert(atomic_load(&doneCount)==RUNS);
    assert(!atomic_load(&residentBits));
    puts("PASS: 200000 publication/release rounds, consistent counts and ownership.");
}
