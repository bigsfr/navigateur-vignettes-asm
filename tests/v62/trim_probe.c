#define main profile_main
#define VirtualAlloc oldVirtualAlloc
#define VirtualFree oldVirtualFree
#define GetTickCount64 oldGetTickCount64
#include "../profile/probe.c"
#undef main
#undef VirtualAlloc
#undef VirtualFree
#undef GetTickCount64
#include <sys/mman.h>
extern void *threadWorkPtr[4],*threadPixPtr[4],*threadFileBufPtr[4];
extern MS uint64_t MaybeTrimWorkerBuffers(uint32_t,uint64_t);
extern MS void TrimWorkerBuffers(uint32_t);
extern MS int EnsureThreadBuffers(void*),GrowBuffer(void*,uint32_t,uint64_t);
extern MS void*FileBufEnsure(void*,uint64_t);
static uint64_t mocktick;static void *failfree;
static struct {void*p;size_t n;} slots[128];static uint64_t committed;
MS void *VirtualAlloc(void*a,size_t n,unsigned type,unsigned prot){(void)a;(void)type;(void)prot;size_t k;for(k=0;k<128&&slots[k].p;k++);assert(k<128);void*p=mmap(NULL,n,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);if(p==MAP_FAILED)return NULL;slots[k].p=p;slots[k].n=n;committed+=n;return p;}
MS int VirtualFree(void*p,size_t n,unsigned type){assert(!n&&type==0x8000);if(p==failfree)return 0;for(int k=0;k<128;k++)if(slots[k].p==p){assert(!munmap(p,slots[k].n));committed-=slots[k].n;slots[k].p=NULL;slots[k].n=0;return 1;}assert(0);return 0;}
MS uint64_t GetTickCount64(void){return mocktick?mocktick:oldGetTickCount64();}
static void e_init(uint8_t*e,const char*path,unsigned slot){struct stat st;assert(!stat(path,&st));memset(e,0,384);assert(strlen(path)<260);strcpy((char*)e+32,path);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,160);p32(e,296,generation);p32(e,4,TestRoute(path));p32(e,340,slot);}
int main(int argc,char**argv){
 assert(argc==4);setvbuf(stdout,NULL,_IONBF,0);generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;BuildExtHash();
 uint8_t e[384]={0};e_init(e,argv[2],0);struct B*b=TestDecode(e,0);assert(b);size_t n=b->w*b->h*4;uint8_t *saved=malloc(n);assert(saved);memcpy(saved,b->p,n);
 /* BMP actually grows pixel arena; seed work and file high water via exact production allocators (other large formats). */
 assert(GrowBuffer(e,0,33554432));assert(FileBufEnsure(e,8388608));
 e_init(e,argv[3],1);struct B*small=TestDecode(e,1);assert(small);size_t sn=small->w*small->h*4;uint8_t*sp=malloc(sn);assert(sp);memcpy(sp,small->p,sn);
 printf("actual BMP and seeded work/file high-water allocations before trim, work=%llu pix=%llu file=%llu committed=%llu\n",(unsigned long long)threadWorkCap[0],(unsigned long long)threadPixCap[0],(unsigned long long)threadFileBufCap[0],(unsigned long long)committed);
 assert(threadWorkCap[0]>16777216&&threadPixCap[0]>4194304&&threadFileBufCap[0]>1048576);uint64_t before=committed,other=threadWorkCap[1]+threadPixCap[1]+threadFileBufCap[1];void*bigptr=threadWorkPtr[0];
 mocktick=10000;uint64_t start=MaybeTrimWorkerBuffers(0,0);assert(start==10000&&committed==before);mocktick=11999;assert(MaybeTrimWorkerBuffers(0,start)==start&&committed==before);
 failfree=threadWorkPtr[0];mocktick=12000;assert(!MaybeTrimWorkerBuffers(0,start));assert(threadWorkPtr[0]==bigptr&&threadWorkCap[0]>16777216&&!threadPixPtr[0]&&!threadFileBufPtr[0]);assert(!memcmp(saved,b->p,n));assert(!memcmp(sp,small->p,sn));assert(threadWorkCap[1]+threadPixCap[1]+threadFileBufCap[1]==other);
 failfree=NULL;mocktick=12001;start=MaybeTrimWorkerBuffers(0,0);assert(start==12001);mocktick=14000;assert(MaybeTrimWorkerBuffers(0,start)==start);mocktick=14001;assert(!MaybeTrimWorkerBuffers(0,start));assert(!threadWorkPtr[0]&&!threadWorkCap[0]&&!threadPixCap[0]&&!threadFileBufCap[0]&&committed==other);
 printf("after 2s exact grace and release, committed=%llu (large slot freed, other slot intact)\n",(unsigned long long)committed);assert(!MaybeTrimWorkerBuffers(1,0));assert(!MaybeTrimWorkerBuffers(4,0));
 mocktick=0;e_init(e,argv[3],0);struct B*s=TestDecode(e,0);assert(s&&s->w==small->w&&s->h==small->h&&!memcmp(s->p,sp,sn));assert(FileBufEnsure(e,4096));assert(threadWorkCap[0]==16777216&&threadPixCap[0]==4194304&&threadFileBufCap[0]==1048576);
 printf("small next job reallocated baseline only: committed=%llu\n",(unsigned long long)committed);assert(!memcmp(saved,b->p,n));e_init(e,argv[2],0);struct B*again=TestDecode(e,0);assert(again&&again->w==b->w&&again->h==b->h&&!memcmp(saved,again->p,n));
 printf("large next job exact, re-grown committed=%llu\n",(unsigned long long)committed);for(int k=0;k<4;k++)TrimWorkerBuffers(k);assert(!memcmp(saved,b->p,n));assert(!memcmp(sp,s->p,sn));
 DeleteObject(b);DeleteObject(small);DeleteObject(s);DeleteObject(again);free(saved);free(sp);puts("grace, no churn baseline, failed free, retry, other slot, published bitmap and re-decode exact");return 0;
}
