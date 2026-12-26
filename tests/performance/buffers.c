#include <stdint.h>
#include <stdlib.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define MS __attribute__((ms_abi))
void *threadWorkPtr[16],*threadPixPtr[16],*threadFileBufPtr[16];
uint64_t threadWorkCap[16],threadPixCap[16],threadFileBufCap[16];
static int allocfail,freefail,allocs,frees;
MS uint64_t GetTickCount64(void){return 1;}
MS void* VirtualAlloc(void *p,size_t n,unsigned type,unsigned prot){(void)p;(void)type;(void)prot;if(allocfail)return NULL;allocs++;return malloc(n);}
MS int VirtualFree(void*p,size_t n,unsigned type){(void)n;(void)type;if(freefail)return 0;frees++;free(p);return 1;}
extern MS int EnsureThreadBuffers(void*);
extern MS int GrowBuffer(void*,int,uint64_t);
extern MS void* FileBufEnsure(void*,uint64_t);
int main(void){
 uint8_t e[384]={0};
 assert(EnsureThreadBuffers(e)); assert(allocs==2);
 for(int i=0;i<10000;i++){assert(EnsureThreadBuffers(e));assert(GrowBuffer(e,0,1000));}
 assert(allocs==2);
 freefail=1;void*prev=threadWorkPtr[0];assert(!GrowBuffer(e,0,32<<20));assert(threadWorkPtr[0]==prev&&threadWorkCap[0]==16<<20);
 freefail=0;allocfail=1;assert(!GrowBuffer(e,0,32<<20));assert(!threadWorkPtr[0]&&!threadWorkCap[0]);assert(!EnsureThreadBuffers(e));
 allocfail=0;assert(EnsureThreadBuffers(e));assert(threadWorkPtr[0]&&threadWorkCap[0]==16<<20);
 assert(GrowBuffer(e,1,8<<20));assert(threadPixCap[0]==8<<20);
 assert(!GrowBuffer(e,0,UINT64_MAX));assert(!GrowBuffer(e,0,0));assert(threadWorkCap[0]==16<<20);
 assert(FileBufEnsure(e,650));prev=threadFileBufPtr[0];for(int i=0;i<10000;i++)assert(FileBufEnsure(e,650)==prev);
 freefail=1;assert(!FileBufEnsure(e,2<<20));assert(threadFileBufPtr[0]==prev);freefail=0;
 allocfail=1;assert(!FileBufEnsure(e,2<<20));assert(!threadFileBufPtr[0]&&!threadFileBufCap[0]);assert(!FileBufEnsure(e,650));allocfail=0;
 assert(FileBufEnsure(e,650));assert(!FileBufEnsure(e,UINT64_MAX));assert(!FileBufEnsure(e,0));
 for(int i=0;i<12;i++){memcpy(e+340,&i,4);assert(EnsureThreadBuffers(e));assert(FileBufEnsure(e,650));}
 for(int i=0;i<12;i++){assert(VirtualFree(threadWorkPtr[i],0,0));assert(VirtualFree(threadPixPtr[i],0,0));assert(VirtualFree(threadFileBufPtr[i],0,0));}
 assert(allocs==frees);printf("PASS 20000 reuse calls, failures on free/alloc, recovery, caps, 12 workers, %d allocations matched frees\n",allocs);
}
