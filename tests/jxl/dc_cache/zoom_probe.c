#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#define MS __attribute__((ms_abi))
extern MS uint64_t AnchorPair(uint32_t,uint32_t,uint32_t,uint32_t);
extern MS uint32_t ThumbZoomScroll(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
extern MS uint32_t ThumbZoomCanReuse(uint32_t,uint32_t,char*,char*);
extern MS void ThumbZoomResetEntry(void*);
extern MS uint32_t ThumbJobMatches(void*,uint32_t,uint32_t);
static double tm(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static uint32_t rng=44;static uint32_t rnd(void){rng=rng*1664525u+1013904223u;return rng;}
int main(void){
 char dir[260]="C:\\fixture",other[260]="C:\\other",casechange[260]="c:\\fixture";
 assert(ThumbZoomCanReuse(1,1,dir,dir)==1&&!ThumbZoomCanReuse(0,1,dir,dir)&&!ThumbZoomCanReuse(1,0,dir,dir)&&!ThumbZoomCanReuse(1,1,dir,other)&&!ThumbZoomCanReuse(1,1,dir,casechange));
 memset(other,'X',260);assert(!ThumbZoomCanReuse(1,1,other,other));
 for(int i=0;i<10000;i++){uint32_t count=1+rnd()%1048576,oldh=104+(rnd()%13)*16,newh=104+(rnd()%13)*16,oldcols=1+rnd()%32,newcols=1+rnd()%32;
  uint32_t scroll=rnd()%(((count+oldcols-1)/oldcols)*oldh);uint64_t q=AnchorPair(scroll,oldcols,oldh,count);
  uint32_t ix=scroll/oldh*oldcols,off=scroll%oldh;if(ix>=count){ix=count-1;off=0;}
  assert((uint32_t)q==ix&&(uint32_t)(q>>32)==off);
  assert(ThumbZoomScroll(ix,newcols,off,oldh,newh)==ix/newcols*newh+off*newh/oldh);
 }
 assert((uint32_t)AnchorPair((1048576u-1)*296u,1,296,1048576)==1048575u);
 assert(ThumbZoomScroll(1048575u,1,295,296,296)==1048576u*296u-1);
 assert(!AnchorPair(1,0,100,100)&&!AnchorPair(1,5,0,100)&&!AnchorPair(1,5,100,0));
 uint8_t sample[384];for(int i=0;i<384;i++)sample[i]=i%255+1;
 uint8_t orig[384];memcpy(orig,sample,384);ThumbZoomResetEntry(sample);
 for(int i=0;i<384;i++){int cleared=(i<4)||(i>=8&&i<16)||(i>=292&&i<300)||(i>=320&&i<344)||(i>=348);assert(sample[i]==(cleared?0:orig[i]));}
 assert(!ThumbJobMatches(sample,7,160));
 size_t total=16384*384;uint8_t*a=malloc(total);memset(a,0x55,total);
 double t=tm();for(int rep=0;rep<100;rep++)for(int i=0;i<16384;i++)ThumbZoomResetEntry(a+i*384);
 printf("10000 anchor pairs up to 1048576, last index at single column, reuse gates, stale reset/metadata preservation; 16384 entries reset %.3f ms/run (100 runs, memory only, excludes GDI/quiescence/UI)\n",(tm()-t)/100);free(a);
}
