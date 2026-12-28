#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <sys/mman.h>
#include <unistd.h>
#define MS __attribute__((ms_abi))
#define E_SIZE 384
#define MAXENT 1048576u
extern uint32_t closing,scanLock,scanQuiesce,scanAppendActive,scanInventoryReady,zoomApplyGen,scanReqAnchorValid,activeDecode;
extern uint32_t generation,finalPaintGen,scanGen,uiScanDoneGen,count,queueCount,visStart,visEnd,windowGen,thumbSize,scanThumbSize,scrollY,gridCols,gridStartX,doneCount,failCount,paintActive;
extern uint64_t queueTicket;
extern uint8_t *entries;
extern int MS PaintFinalSnapshot(void *);
extern int MS PaintFinalMatch(const void *,const void *);
extern int MS PaintFinalMayRetry(void);
static uint8_t inventory[2048*E_SIZE];
typedef struct {
 uint32_t gen,count,start,end,window,size,scroll,cols,gridx,done,fail,epoch;
 uintptr_t entries;
 uint32_t ready,refused;
} Snapshot;
_Static_assert(sizeof(Snapshot)==64,"snapshot layout");
static void put32(uint8_t*p,unsigned off,uint32_t v){memcpy(p+off,&v,4);}
static void put64(uint8_t*p,unsigned off,uint64_t v){memcpy(p+off,&v,8);}
static uint32_t get32(const uint8_t*p,unsigned off){uint32_t v;memcpy(&v,p+off,4);return v;}
static uint64_t get64(const uint8_t*p,unsigned off){uint64_t v;memcpy(&v,p+off,8);return v;}
static void row(unsigned i,unsigned state){
 uint8_t *p=inventory+i*E_SIZE;
 memset(p,0,E_SIZE);put32(p,0,state);put64(p,8,state==1?0x1234:0);
 put32(p,292,thumbSize);put32(p,296,generation);
 put32(p,328,state==1?64:0);put32(p,332,state==1?32:0);
}
static void setup(int big){
 closing=scanLock=scanQuiesce=scanAppendActive=zoomApplyGen=scanReqAnchorValid=activeDecode=0;
 scanInventoryReady=1;generation=scanGen=uiScanDoneGen=7;finalPaintGen=6;
 count=queueCount=big?2048:16;visStart=big?1033:3;visEnd=visStart+8;
 windowGen=11;thumbSize=scanThumbSize=128;scrollY=300;gridCols=4;gridStartX=8;
 doneCount=big?5:12;failCount=big?3:4;queueTicket=((uint64_t)12<<32)|5;entries=inventory;paintActive=0;
 for(unsigned i=visStart;i<visEnd;i++)row(i,i%3==0?2:1);
}
static int oracle(Snapshot *s){
 if(closing||scanLock||scanQuiesce||scanAppendActive||scanInventoryReady!=1||zoomApplyGen||scanReqAnchorValid||activeDecode||
    !generation||generation==finalPaintGen||scanGen!=generation||uiScanDoneGen!=generation||
    !count||count>MAXENT||count!=queueCount||visStart>=visEnd||visEnd>count||
    !thumbSize||scanThumbSize!=thumbSize||!gridCols||((queueTicket>>32)&1)||!entries||
    (count<=1024&&(uint64_t)doneCount+failCount<count)) return 0;
 uint32_t ready=0,refused=0;
 for(unsigned i=visStart;i<visEnd;i++){
  const uint8_t*p=entries+(size_t)i*E_SIZE;
  unsigned st=get32(p,0);
  if(st==1){
   if(!get64(p,8)||(int32_t)get32(p,328)<=0||(int32_t)get32(p,332)<=0)return 0;
   ready++;
  }else if(st==2)refused++;
  else return 0;
  if(get32(p,292)!=thumbSize||get32(p,296)!=generation)return 0;
 }
 *s=(Snapshot){generation,count,visStart,visEnd,windowGen,thumbSize,scrollY,gridCols,gridStartX,doneCount,failCount,(uint32_t)(queueTicket>>32),(uintptr_t)entries,ready,refused};
 return 1;
}
static unsigned checks=0;
static void check(void){
 Snapshot a,b;memset(&a,0xCC,sizeof a);memset(&b,0xDD,sizeof b);
 int x=oracle(&a),y=PaintFinalSnapshot(&b);
 if(x!=y||(x&&memcmp(&a,&b,sizeof a))){fprintf(stderr,"Mismatch %u expected=%d got=%d\n",checks,x,y);abort();}
 checks++;
}
static uint32_t rng=0x91f00d;
static uint32_t rand32(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
int main(void){
 /* Scalar gates incl. current UI completion, queue publication and large window. */
 uint32_t *bad[]={&closing,&scanLock,&scanQuiesce,&scanAppendActive,&scanInventoryReady,&zoomApplyGen,&scanReqAnchorValid,&activeDecode,&generation,&finalPaintGen,&scanGen,&uiScanDoneGen,&count,&queueCount,&visStart,&visEnd,&thumbSize,&scanThumbSize,&gridCols};
 uint32_t vals[]={1,1,1,1,0,7,1,1,0,7,6,6,0,15,100,99999,0,64,0};
 for(int big=0;big<2;big++){
  setup(big);check();assert(PaintFinalMayRetry()==1&&paintActive==0);
  for(unsigned k=0;k<sizeof bad/sizeof bad[0];k++){setup(big);*bad[k]=vals[k];check();}
  setup(big);queueTicket=13ull<<32;check();
  setup(big);entries=NULL;check();
  setup(big);doneCount=0;failCount=0;check(); /* small rejects, large accepts terminal window */
  for(unsigned i=0;i<8;i++){
   for(unsigned state=0;state<4;state++){setup(big);row(visStart+i,state);check();}
   setup(big);row(visStart+i,1);put64(inventory+(visStart+i)*E_SIZE,8,0);check();
   setup(big);row(visStart+i,1);put32(inventory+(visStart+i)*E_SIZE,328,0);check();
   setup(big);row(visStart+i,1);put32(inventory+(visStart+i)*E_SIZE,332,0xffffffff);check();
   setup(big);put32(inventory+(visStart+i)*E_SIZE,292,96);check();
   setup(big);put32(inventory+(visStart+i)*E_SIZE,296,6);check();
  }
  setup(big);for(unsigned i=visStart;i<visEnd;i++)row(i,2);check(); /* all refusals admissible */
 }
 /* Randomized/adversarial single/multiple scalar and viewport states. */
 for(unsigned k=0;k<50000;k++){
  int big=(int)(rand32()&1);setup(big);
  unsigned mode=rand32()%12;
  if(mode<5){
   unsigned j=rand32()%(sizeof bad/sizeof bad[0]);
   *bad[j]=vals[j];
  }else if(mode<8){
   unsigned j=visStart+rand32()%8;
   if(mode==5)row(j,rand32()%4);
   if(mode==6)put32(inventory+j*E_SIZE,296,rand32()%10);
   if(mode==7)queueTicket^=1ull<<32;
  }else if(mode==8){doneCount=rand32()%20;failCount=rand32()%10;}
  else if(mode==9){scrollY=rand32();windowGen=rand32();}
  check();
 }
 /* Post-snapshot comparison must not accept any change. */
 setup(0);Snapshot a,b;assert(PaintFinalSnapshot(&a)==1);
 assert(PaintFinalSnapshot(&b)==1&&PaintFinalMatch(&a,&b)==1);
 for(unsigned off=0;off<sizeof b;off++){b=a;((uint8_t*)&b)[off]^=1;assert(PaintFinalMatch(&a,&b)==0);checks++;}
 setup(0);assert(PaintFinalSnapshot(&a)==1);
 generation=scanGen=uiScanDoneGen=8;for(unsigned i=visStart;i<visEnd;i++)row(i,1);
 assert(PaintFinalSnapshot(&b)==1&&!PaintFinalMatch(&a,&b));checks++;
 setup(1);assert(PaintFinalSnapshot(&a)==1);windowGen++;queueTicket+=2ull<<32;
 assert(PaintFinalSnapshot(&b)==1&&!PaintFinalMatch(&a,&b));checks++;
 setup(1);assert(PaintFinalSnapshot(&a)==1);doneCount++;
 assert(PaintFinalSnapshot(&b)==1&&!PaintFinalMatch(&a,&b));checks++;
 setup(1);assert(PaintFinalSnapshot(&a)==1);row(visStart,0);
 assert(PaintFinalSnapshot(&b)==0);checks++;
 /* Guard page: never dereference entries with transition/empty gates. */
 void *guard=mmap(NULL,(size_t)sysconf(_SC_PAGESIZE),PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
 assert(guard!=MAP_FAILED);
 setup(0);entries=guard;count=queueCount=MAXENT+1;
 assert(!PaintFinalSnapshot(&a)&&!PaintFinalMayRetry()&&paintActive==0);checks++;
 setup(0);entries=guard;scanQuiesce=1;
 assert(!PaintFinalSnapshot(&a)&&!PaintFinalMayRetry()&&paintActive==0);checks++;
 setup(0);entries=guard;scanLock=1;paintActive=5;
 assert(!PaintFinalMayRetry()&&paintActive==5);checks++;
 setup(0);entries=guard;uiScanDoneGen=6;
 assert(!PaintFinalSnapshot(&a)&&!PaintFinalMayRetry()&&paintActive==0);checks++;
 setup(0);entries=guard;finalPaintGen=generation;
 assert(!PaintFinalSnapshot(&a)&&!PaintFinalMayRetry());checks++;
 munmap(guard,(size_t)sysconf(_SC_PAGESIZE));
 /* One million virtual inventory slots; ONLY last eight are mapped.
    An accidental global scan (or reading preloading entries) would fault. */
 size_t page=(size_t)sysconf(_SC_PAGESIZE),bytes=(size_t)MAXENT*E_SIZE;
 uint8_t *large=mmap(NULL,bytes,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
 assert(large!=MAP_FAILED);
 size_t start=((size_t)(MAXENT-8)*E_SIZE/page)*page;
 assert(mprotect(large+start,bytes-start,PROT_READ|PROT_WRITE)==0);
 setup(1);entries=large;count=queueCount=MAXENT;visStart=MAXENT-8;visEnd=MAXENT;doneCount=5;failCount=3;
 for(unsigned i=visStart;i<visEnd;i++){
  uint8_t *p=large+(size_t)i*E_SIZE;put32(p,0,i%2?1:2);
  put64(p,8,i%2?0x1234:0);put32(p,292,thumbSize);put32(p,296,generation);
  put32(p,328,i%2?64:0);put32(p,332,i%2?32:0);
 }
 assert(PaintFinalSnapshot(&a)==1&&a.ready==4&&a.refused==4);
 assert(PaintFinalMayRetry()==1&&paintActive==0);checks++;
 munmap(large,bytes);
 setup(1);paintActive=5;assert(PaintFinalMayRetry()==1&&paintActive==5);checks++;
 printf("PAINT_FINAL91 PASS %u checks, 50000 random states, both inventory sizes, refusals, pre/post, guard pages, balanced paintActive\n",checks);
 return 0;
}
