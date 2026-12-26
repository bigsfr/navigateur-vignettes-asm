#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#define MS __attribute__((ms_abi))
extern MS uint32_t TestPredict(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
extern MS uint32_t TestPredictOld(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return 1000000000ull*t.tv_sec+t.tv_nsec;}
static uint32_t rng=0x9e3779b9;static uint32_t next(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static uint32_t ref(uint32_t L,uint32_t T,uint32_t TL,unsigned m){uint32_t ans=0;int dl=0,dt=0;for(int k=0;k<32;k+=8){int l=(L>>k)&255,t=(T>>k)&255,tl=(TL>>k)&255,a=(l+t)/2;dl+=abs(t-tl);dt+=abs(l-tl);int v=m==12?l+t-tl:a+(a-tl)/2;if(v<0)v=0;if(v>255)v=255;ans|=(uint32_t)v<<k;}return m==11?(dl<dt?L:T):ans;}
int main(void){
 enum{N=1000000};uint32_t (*p)[3]=malloc(N*12ull);assert(p);for(int i=0;i<N;i++){for(int k=0;k<3;k++)p[i][k]=next();}
 for(unsigned m=11;m<=13;m++){
  for(int i=0;i<N;i++){uint32_t v=ref(p[i][0],p[i][1],p[i][2],m);assert(TestPredict(p[i][0],p[i][1],p[i][2],0,m)==v);assert(TestPredictOld(p[i][0],p[i][1],p[i][2],0,m)==v);}
  for(int l=0;l<=255;l+=17)for(int t=0;t<=255;t+=17)for(int tl=0;tl<=255;tl+=17){uint32_t a=l*0x01010101u,b=t*0x01010101u,c=tl*0x01010101u;assert(TestPredict(a,b,c,0,m)==ref(a,b,c,m));}
  for(int r=0;r<5;r++)for(int k=0;k<2;k++){int mode=(r+k)&1;uint64_t start=ns();uint32_t hash=0;for(int i=0;i<N;i++)hash+=mode?TestPredict(p[i][0],p[i][1],p[i][2],0,m):TestPredictOld(p[i][0],p[i][1],p[i][2],0,m);printf("mode %u %s %.3f ms hash %08x\n",m,mode?"new":"old",(ns()-start)/1e6,hash);}
 }
 free(p);puts("3,000,000 random + 12,288 edge channel cases exact");return 0;
}
