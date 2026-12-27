/* Test-only Win64 ABI stub. Actual NASM logic called in the same order. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#define M __attribute__((ms_abi))
uint32_t count,gridCols,gridRows,gridPageRows,thumbSize,gridStartX,wheelStuckLogged,dirtyValid;
int32_t maxScrollY,scrollY;
uintptr_t hwndGrid,scrollPubHwnd;
uint32_t scrollPubWidth,scrollPubRange,scrollPubPage,scrollPubCount,scrollPubThumb,scrollPubCols,scrollPubPos;
extern M void HarnessUpdate(void);
extern M void HarnessApply(int64_t);
extern M void HarnessPaint(void);
typedef struct{int32_t left,top,right,bottom;} Rect;
typedef struct{uint32_t size,mask;int32_t lo,hi;uint32_t page;int32_t pos,track;} SI;
static Rect client;static SI published;
static uint32_t infos,poses,invalidations,gets,reentry;
static uint32_t rng=0x9ae813cb;
static uint32_t rand32(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static int32_t clamp(int32_t x){int32_t hi=published.hi-(int32_t)published.page+1;if(hi<published.lo)hi=published.lo;if(x<published.lo)return published.lo;if(x>hi)return hi;return x;}
M int GetClientRect(uintptr_t hwnd,Rect*r){assert(hwnd==hwndGrid);gets++;*r=client;return 1;}
M int SetScrollInfo(uintptr_t hwnd,int bar,const SI*s,int redraw){
    assert(hwnd==hwndGrid&&bar==1&&s->size==28&&s->mask==7&&redraw==1);
    infos++;
    int changed=published.hi!=s->hi||published.page!=s->page;
    published=*s;published.pos=clamp(s->pos);
    if(changed&&reentry){reentry=0;client.right=client.right>18?client.right-17:client.right;HarnessUpdate();}
    return published.pos;
}
M int SetScrollPos(uintptr_t hwnd,int bar,int pos,int redraw){assert(hwnd==hwndGrid&&bar==1&&redraw==1);poses++;int prev=published.pos;if(hwnd)published.pos=clamp(pos);return prev;}
M int InvalidateRect(uintptr_t hwnd,void*r,int erase){assert(hwnd==hwndGrid&&!r&&erase==0);invalidations++;return 1;}
static void row(unsigned caseid,unsigned op){
 printf("%u,%u,%u,%u,%u,%u,%d,%d,%u,%u,%d,%d,%u,%d,%u,%u,%u,%u\n",caseid,op,gridCols,gridRows,gridPageRows,gridStartX,maxScrollY,scrollY,wheelStuckLogged,dirtyValid,published.lo,published.hi,published.page,published.pos,invalidations,gets,infos,poses);
}
int main(void){
 const int dims[]={0,1,80,160,343,641,960,1264};
 puts("case,op,cols,rows,pgrows,startx,max,scroll,stuck,dirty,min,range,page,npos,invalidate,getrect,info,poscall");
 for(unsigned i=0;i<4096;i++){
  hwndGrid=(i%17)?1:0;client=(Rect){0,0,dims[rand32()%8],dims[rand32()%8]};
  count=rand32()%5000;thumbSize=64+(rand32()%13)*16;
  scrollY=(int32_t)(rand32()%500000)-100;maxScrollY=rand32()%500000;
  gridCols=2;gridRows=3;gridPageRows=4;gridStartX=8;
  wheelStuckLogged=1;dirtyValid=1;
  published=(SI){28,7,0,500000,600,0,0};
  scrollPubHwnd=0;scrollPubWidth=scrollPubRange=scrollPubPage=scrollPubCount=scrollPubThumb=scrollPubCols=scrollPubPos=0;
  reentry=0;
  if(i%4)HarnessUpdate();
  for(unsigned j=0;j<9;j++){
   if(j==3&&hwndGrid){client.right=dims[rand32()%8];client.bottom=dims[rand32()%8];count=rand32()%5000;reentry=(i%17)==0||i%19==0;}
   if(j==6){thumbSize=64+(rand32()%13)*16;count=rand32()%5000;}
   int64_t target;
   if(j==0)target=scrollY;
   else if(j==1)target=-1;
   else if(j==2)target=scrollY+600;
   else if(j==4)target=scrollY-10;
   else if(j==5)target=(int64_t)maxScrollY+10;
   else target=(int64_t)(rand32()%500000)-100;
   infos=poses=invalidations=gets=0;dirtyValid=1;wheelStuckLogged=1;
   HarnessApply(target);HarnessPaint();row(i,j);
  }
 }
}
