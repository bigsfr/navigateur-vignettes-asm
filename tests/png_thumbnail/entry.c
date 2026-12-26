#define _GNU_SOURCE
#include <signal.h>
#include <ucontext.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#define MS __attribute__((ms_abi))
uint32_t generation=1,thumbSize=160;
void *threadWorkPtr[4],*threadPixPtr[4],*threadFileBufPtr[4];uint64_t threadWorkCap[4],threadPixCap[4],threadFileBufCap[4],threadBudgetUnits[4],threadBudgetDeadline[4],usResize,resizeCount;
uint8_t scratch[4*270336];static uint8_t gdi[256*256*4];static uint32_t gw,gh;
extern MS void* DirectDecode(const void*,size_t,void*);
MS void *VirtualAlloc(void*a,size_t n,unsigned type,unsigned prot){(void)a;(void)type;(void)prot;return malloc(n);}
MS int VirtualFree(void*p,size_t n,unsigned type){(void)n;(void)type;free(p);return 1;}
MS int lstrlenA(const char*s){return (int)strlen(s);}
MS uint64_t NowUs(void){return 0;}
MS uint64_t GetTickCount64(void){return 1;}
MS void SetPhase(void*a,unsigned p){(void)a;(void)p;}
MS void *GetDC(void*a){(void)a;return (void*)1;}
MS void *CreateCompatibleBitmap(void*a,unsigned w,unsigned h){(void)a;assert(w&&h&&w<=256&&h<=256);gw=w;gh=h;return (void*)2;}
MS int SetDIBits(void*a,void*b,unsigned start,unsigned h,void*px,void*hdr,unsigned use){(void)a;(void)b;(void)start;(void)hdr;(void)use;assert(h==gh);memcpy(gdi,px,gw*gh*4);return h;}
MS int DeleteObject(void*a){(void)a;return 1;}
MS int ReleaseDC(void*a,void*b){(void)a;(void)b;return 1;}
static void p32(void*p,int off,uint32_t x){memcpy((char*)p+off,&x,4);}
static uint32_t g32(void*p,int off){uint32_t x;memcpy(&x,(char*)p+off,4);return x;}
static void trap(int sig,siginfo_t*si,void*u){ucontext_t*c=u;fprintf(stderr,"fault %p RIP %llx RAX %llx RCX %llx RDX %llx R8 %llx RSP %llx\n",si->si_addr,(unsigned long long)c->uc_mcontext.gregs[REG_RIP],(unsigned long long)c->uc_mcontext.gregs[REG_RAX],(unsigned long long)c->uc_mcontext.gregs[REG_RCX],(unsigned long long)c->uc_mcontext.gregs[REG_RDX],(unsigned long long)c->uc_mcontext.gregs[REG_R8],(unsigned long long)c->uc_mcontext.gregs[REG_RSP]);_Exit(128+sig);}
int main(int argc,char**argv){
 struct sigaction sa={.sa_sigaction=trap,.sa_flags=SA_SIGINFO};sigaction(SIGSEGV,&sa,NULL);
 assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);size_t n=ftell(f);rewind(f);uint8_t *src=malloc(n);assert(fread(src,1,n,f)==n);fclose(f);
 unsigned w=src[16]<<24|src[17]<<16|src[18]<<8|src[19],h=src[20]<<24|src[21]<<16|src[22]<<8|src[23];uint8_t a[384]={0},b[384]={0},old[256*256*4];
 strcpy((char*)a+32,"C:\\synthetic\\test.PNG");strcpy((char*)b+32,"C:\\synthetic\\test.bin");p32(a,340,0);p32(b,340,1);
 for(unsigned target=64;target<=256;target+=64){
  memset(threadBudgetUnits,0,sizeof threadBudgetUnits);memset(threadBudgetDeadline,0,sizeof threadBudgetDeadline);
  thumbSize=target;generation++;p32(a,292,target);p32(a,296,generation);p32(b,292,target);p32(b,296,generation);
  assert(DirectDecode(src,n,b)==(void*)2);size_t z=gw*gh*4;memcpy(old,gdi,z);assert(!memcmp(scratch+270336+32,old,z));
  assert(DirectDecode(src,n,a)==(void*)2);assert(z==gw*gh*4&&!memcmp(old,gdi,z)&&!memcmp(scratch+32,old,z));
  assert(g32(a,320)==w&&g32(a,324)==h&&g32(b,320)==w&&g32(b,324)==h);
  assert(g32(a,328)==g32(b,328)&&g32(a,332)==g32(b,332)&&!g32(a,380)&&!g32(b,380));
  assert(g32(a,376)==0x504e4754&&g32(b,376)!=0x504e4754);
  // stale generation must refuse before decode.
  p32(a,296,generation-1);assert(!DirectDecode(src,n,a));
 }
 printf("entry %ux%u exact 64/128/192/256: allocated BGRA worker fast %llu bytes vs legacy %llu bytes; work %llu vs %llu\n",w,h,(unsigned long long)threadPixCap[0],(unsigned long long)threadPixCap[1],(unsigned long long)threadWorkCap[0],(unsigned long long)threadWorkCap[1]);
 for(int i=0;i<4;i++){free(threadPixPtr[i]);free(threadWorkPtr[i]);}free(src);
}
