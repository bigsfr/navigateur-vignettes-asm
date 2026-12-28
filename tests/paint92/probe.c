/* Exercise the actual PaintGrid and PaintFinalMayRetry in full main.asm.
 * This is deterministic Win64-ABI GDI emulation, NOT a Windows GUI test. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#define M __attribute__((ms_abi))
typedef uintptr_t U;
typedef uint32_t D;
typedef struct {int32_t l,t,r,b;} Rect;
extern M void ProbePaint(U);
extern M unsigned ProbeRetry(void);
extern U entries,queueTicket,backDC,backBmp,backOld,thumbDC,hwndGrid,hwndNames,hLog,qpcFreq,selBrush,scrollPubHwnd;
extern D count,generation,scanGen,thumbSize,scanThumbSize,uiScanDoneGen,finalPaintGen,scanLock,scanQuiesce,scanAppendActive,scanInventoryReady,scanReqAnchorValid,zoomApplyGen,closing,activeDecode,doneCount,failCount,queueCount,windowGen,visStart,visEnd,gridCols,gridStartX,scrollY,paintActive,paintRetry,paintVisReady,paintVisTotal,backW,backH,selIndex,paintForce,paintedW,paintedH,paintedCols;
extern uint64_t paintFullCount,paintPartialCount,paintCount;
enum{MW=640,MH=480,SCR=1,BACK=2,THUMB=3,GRID=11,NAMES=12,DATA=384,SEL=17};
static uint32_t screen[MW*MH],buffer[MW*MH];
static Rect client={0,0,320,240},dirty;
static U selected=4;
static unsigned begins,ends,fullblits,cellblits,fillcalls,finals,rectcalls;
static unsigned fail_final,fail_cell,fail_fill,fail_select,fail_rect,flip,resize_after;
static uint32_t log_gen,log_vis,log_total,log_done,log_fail;
static uint64_t ticks;
static uint8_t *pool;
static void p32(void*p,unsigned off,uint32_t v){memcpy((uint8_t*)p+off,&v,4);}
static void p64(void*p,unsigned off,uint64_t v){memcpy((uint8_t*)p+off,&v,8);}
static void fill(uint32_t*dest,Rect r,uint32_t c){for(int y=r.t<0?0:r.t;y<r.b&&y<client.b;y++)for(int x=r.l<0?0:r.l;x<r.r&&x<client.r;x++)dest[y*MW+x]=c;}
static uint32_t pix(int x,int y){uint32_t val=(uint32_t)selected*0x10201u;return 0xff000000u|(val^(x/8%2^y/8%2?0x00c5e1f7u:0x001d4a20u));}
static void blit(U dest,int x,int y,int w,int h,U src,int sx,int sy,int sw,int sh){
 assert((dest==SCR&&src==BACK)||(dest==BACK&&src==THUMB));assert(w>0&&h>0&&sw>0&&sh>0);
 for(int j=0;j<h;j++){int dy=y+j;if(dy<0||dy>=client.b)continue;
  for(int i=0;i<w;i++){int dx=x+i;if(dx<0||dx>=client.r)continue;
   if(dest==SCR){if(dx<dirty.l||dx>=dirty.r||dy<dirty.t||dy>=dirty.b)continue;int a=sx+i,b=sy+j;assert(a>=0&&a<MW&&b>=0&&b<MH);screen[dy*MW+dx]=buffer[b*MW+a];}
   else buffer[dy*MW+dx]=pix(sx+i*sw/w,sy+j*sh/h);
  }
 }
}
M U BeginPaint(U hwnd,void*ps){assert(hwnd==GRID);begins++;memset(ps,0,72);p64(ps,0,SCR);memcpy((uint8_t*)ps+12,&dirty,16);return SCR;}
M int EndPaint(U hwnd,void*ps){assert(hwnd==GRID&&ps);ends++;return 1;}
M int GetClientRect(U hwnd,Rect*r){assert(hwnd==GRID);if(++rectcalls==fail_rect)return 0;*r=client;return 1;}
M U SendMessageA(U hwnd,U msg,U a,U b){assert(hwnd==NAMES&&msg==0xf0&&!a&&!b);return 1;}
M int SetScrollInfo(U hwnd,int bar,const void*p,int redraw){assert(hwnd==GRID&&bar==1&&p&&redraw);return 1;}
M U GetLastError(void){return 6;}
M int QueryPerformanceCounter(uint64_t*p){*p=++ticks;return 1;}
M U GetSysColorBrush(unsigned n){return 1000+n;}
M U CreateSolidBrush(unsigned n){return 2000+n;}
M U CreateCompatibleDC(U d){assert(d==SCR);return BACK;}
M U CreateCompatibleBitmap(U d,int w,int h){assert(d==SCR&&w>0&&h>0);return 22;}
M U SelectObject(U d,U obj){if(d==THUMB){if(fail_select&&obj>=100&&obj<100000){fail_select--;return 0;}U old=selected;selected=obj;return old;}assert(d==BACK);return 21;}
M int DeleteObject(U h){assert(h);return 1;}
M int DeleteDC(U h){assert(h==BACK);return 1;}
M int SetStretchBltMode(U h,int mode){assert(h==BACK&&(mode==3||mode==4));return mode;}
M int SetBrushOrgEx(U h,int x,int y,void*p){assert(h==BACK&&!x&&!y&&!p);return 1;}
M int SetBkMode(U h,int mode){assert(h==BACK&&mode==1);return 1;}
M int FillRect(U h,Rect*r,U b){assert(h==BACK&&b);fillcalls++;if(fail_fill&&fillcalls==fail_fill)return 0;fill(buffer,*r,b==1005?0xffffffff:0xffe6e6e6);return 1;}
M int FrameRect(U h,Rect*r,U b){assert(h==BACK&&b);Rect z=*r;z.b=z.t+1;fill(buffer,z,0xff0080ff);z=*r;z.t=z.b-1;fill(buffer,z,0xff0080ff);z=*r;z.r=z.l+1;fill(buffer,z,0xff0080ff);z=*r;z.l=z.r-1;fill(buffer,z,0xff0080ff);return 1;}
M int DrawTextA(U h,const char*s,int n,Rect*r,U flags){(void)flags;assert(h==BACK&&s);Rect z=*r;z.r=z.l+2;z.b=z.t+2;fill(buffer,z,0xff222222u|((unsigned char)s[0]<<16));return n==0?0:1;}
M int BitBlt(U d,int x,int y,int w,int h,U s,int sx,int sy,unsigned op){assert(op==0xcc0020);if(d==SCR){fullblits++;if(fail_final)return 0;blit(d,x,y,w,h,s,sx,sy,w,h);if(flip==1)scanLock=1;if(flip==2)activeDecode=1;if(flip==3){generation++;scanGen=generation;}if(resize_after)client.r-=17;return 1;}cellblits++;if(fail_cell&&cellblits==fail_cell)return 0;blit(d,x,y,w,h,s,sx,sy,w,h);return 1;}
M int StretchBlt(U d,int x,int y,int w,int h,U s,int sx,int sy,int sw,int sh,unsigned op){assert(op==0xcc0020&&d==BACK);cellblits++;if(fail_cell&&cellblits==fail_cell)return 0;blit(d,x,y,w,h,s,sx,sy,sw,sh);return 1;}
M int lstrlenA(const char*s){return (int)strlen(s);}
M int wsprintfA(char*out,const char*fmt,...){
 __builtin_ms_va_list ap;__builtin_ms_va_start(ap,fmt);char*q=out;
 while(*fmt){if(*fmt!='%'){*q++=*fmt++;continue;}fmt++;char f=*fmt++;unsigned x=__builtin_va_arg(ap,unsigned);assert(f=='u'||f=='d'||f=='x'||f=='X');char spec[3]={'%',f,0};q+=sprintf(q,spec,x);assert(q-out<510);}*q=0;__builtin_ms_va_end(ap);return q-out;}
M int WriteFile(U h,const char*p,unsigned n,unsigned*out,void*o){assert(h==1&&!o&&p&&out&&n<640);*out=n;
 if(!strncmp(p,"peinture finale generation ",27)){unsigned paints=0;int x=sscanf(p,"peinture finale generation %u : %u peintures, visibles peintes %u/%u fenetre (marges incluses), decodees %u echecs %u",&log_gen,&paints,&log_vis,&log_total,&log_done,&log_fail);assert(x==6&&paints);finals++;}
 return 1;}
static void reset(unsigned n,unsigned ready){
 if(pool){free(pool);}
 pool=calloc(n,DATA);assert(pool);entries=(U)pool;count=n;generation++;scanGen=uiScanDoneGen=generation;scanThumbSize=thumbSize=64;
 closing=scanLock=scanQuiesce=scanAppendActive=scanReqAnchorValid=zoomApplyGen=activeDecode=0;scanInventoryReady=1;queueCount=visStart=visEnd=0;queueTicket=2ull<<32;windowGen=1;scrollY=paintForce=0;
 doneCount=ready;failCount=0;for(unsigned i=0;i<n;i++){
  uint8_t*e=pool+i*DATA;p32(e,0,i<ready);if(i<ready)p64(e,8,100+i);p32(e,292,64);p32(e,296,generation);p32(e,328,i%2?64:80);p32(e,332,i%2?48:32);snprintf((char*)e+32,260,"synthetic-%05u.bmp",i);p32(e,344,0);
 }
 if(ready){p32(pool,0,2);p64(pool,8,0);doneCount--;failCount=1;}
 hwndGrid=GRID;hwndNames=NAMES;selIndex=2;hLog=1;qpcFreq=1000000;backDC=BACK;backBmp=22;backOld=21;thumbDC=THUMB;selBrush=0;scrollPubHwnd=0;
 client=(Rect){0,0,320,240};dirty=client;backW=client.r;backH=client.b;paintedW=paintedH=paintedCols=0;paintActive=paintRetry=0;
 begins=ends=fullblits=cellblits=fillcalls=rectcalls=finals=0;fail_final=fail_cell=fail_fill=fail_select=fail_rect=flip=resize_after=0;selected=4;
 memset(screen,0x55,sizeof screen);memset(buffer,0x77,sizeof buffer);
}
static void paint(void){ProbePaint(GRID);assert(!paintActive&&begins==ends&&selected==4);}
static void good(void){assert(finals==1&&finalPaintGen==generation&&log_gen==generation&&log_vis==paintVisReady&&log_total==paintVisTotal&&log_total==visEnd-visStart&&log_vis<=log_total&&log_done==doneCount&&log_fail==failCount&&!ProbeRetry());}
static void missing(void){assert(!finals&&finalPaintGen!=generation);}
static uint64_t digest(void){uint64_t h=0;for(int y=0;y<client.b;y++)for(int x=0;x<client.r;x++)h=(h^screen[y*MW+x])*0x100000001b3ull;return h;}
int main(int argc,char**argv){
 reset(80,80);paint();good();assert(log_vis>0&&log_vis<log_total);uint64_t hash=digest();paint();assert(digest()==hash&&finals==1);printf("normal full snapshot/selection/placeholder digest %016llx, visible %u/%u\n",(unsigned long long)hash,log_vis,log_total);
 if(argc>1&&!strcmp(argv[1],"baseline")){
  reset(80,80);dirty=(Rect){0,0,80,80};backW=1;paint();printf("partial rectangle plus newly allocated backbuffer: final journal count %u\n",finals);free(pool);return 0;
 }
 reset(80,80);dirty=(Rect){0,0,80,80};paint();missing();assert(ProbeRetry());dirty=client;paint();good();
 reset(80,80);dirty=(Rect){0,0,80,80};backW=1;paint();missing();assert(ProbeRetry());dirty=client;paint();good();
 reset(80,80);fail_final=1;paint();missing();assert(paintRetry&&ProbeRetry());fail_final=0;paint();good();
 reset(80,80);fail_cell=1;paint();missing();assert(ProbeRetry());fail_cell=0;paint();good();
 reset(80,80);fail_fill=1;paint();missing();assert(ProbeRetry());fail_fill=0;paint();good();
 reset(80,80);fail_select=1;paint();missing();assert(ProbeRetry());paint();good();
 reset(80,80);fail_rect=1;paint();missing();assert(paintRetry&&fullblits==0);fail_rect=0;paint();good();
 for(unsigned f=1;f<=3;f++){reset(80,80);flip=f;paint();missing();assert(!ProbeRetry());}
 reset(80,80);resize_after=1;paint();missing();resize_after=0;dirty=client;paint();good();
 reset(80,80);uiScanDoneGen=0;paint();missing();assert(!ProbeRetry());uiScanDoneGen=generation;paint();good();
 reset(80,80);p32(pool+DATA,296,generation-1);paint();missing();assert(!ProbeRetry());p32(pool+DATA,296,generation);paint();good();
 reset(4096,30);paint();good();assert(log_done+log_fail<count);
 printf("PASS actual PaintGrid/Retry, partial/new-backbuffer, failures FillRect/SelectObject/cell/final blit/GetClientRect, cancellation, resize, stale jobs, 4096-window-only; not Windows GDI\n");free(pool);return 0;
}
