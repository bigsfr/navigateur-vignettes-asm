/* Win64-ABI mock filesystem and TreeView; no Windows UI or device timing.
 * Exercise actual NASM worker, slots, ownership, stale/collapse handling.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>
#include <time.h>
#define M __attribute__((ms_abi))
uintptr_t hwndMain=1, hwndTree=2;uint32_t closing;
char szDot[]=".",szDotDot[]="..",szFmtExpand[]="expand";
extern M int TreeStart88(uintptr_t,char*);
extern M void TreeCancel88(char*);
extern M int TreeConsume88(uint64_t);
extern uint32_t tree88Workers;
extern uintptr_t tree88Slots[8];
static _Atomic unsigned heaps, maxqueue;
static _Atomic int postfail;
static int redraw=1;
static pthread_mutex_t qlock=PTHREAD_MUTEX_INITIALIZER;
static unsigned queue[2048],head,tail;
typedef struct {char *path;int children,loading,valid,inserted,clearcalls;} Node;
static Node nodes[10];static unsigned inserted;
static _Thread_local int lastcode;
static double nowms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return 1000.*t.tv_sec+t.tv_nsec/1e6;}
M int lstrlenA(const char*s){return (int)strlen(s);}
M int lstrcmpiA(const char*a,const char*b){return strcasecmp(a,b);}
M char*lstrcpynA(char*a,const char*b,int n){if(n>0){strncpy(a,b,(size_t)n-1);a[n-1]=0;}return a;}
M uintptr_t GetProcessHeap(void){return 1;}
M void*HeapAlloc(uintptr_t h,unsigned flags,size_t n){assert(h==1&&flags==8);void*p=calloc(1,n);assert(p);atomic_fetch_add(&heaps,1);return p;}
M int HeapFree(uintptr_t h,unsigned flags,void*p){assert(h==1&&flags==0&&p);assert(atomic_fetch_sub(&heaps,1)>0);free(p);return 1;}
M int CloseHandle(uintptr_t x){assert(x);return 1;}
M void Sleep(unsigned ms){usleep(ms*1000);}
typedef M unsigned (*WorkerFunc)(void*);
typedef struct {WorkerFunc fn;void*param;} Launch;
static void *thread_main(void*q){Launch*l=q;WorkerFunc fn=l->fn;void*p=l->param;free(l);fn(p);return NULL;}
M uintptr_t CreateThread(void*a,size_t b,WorkerFunc fn,void *p,unsigned flags,void*x){(void)a;(void)b;(void)x;assert(flags==0);Launch*l=malloc(sizeof *l);*l=(Launch){fn,p};pthread_t t;if(pthread_create(&t,NULL,thread_main,l)){free(l);return 0;}pthread_detach(t);return 1;}
M int PostMessageA(uintptr_t hwnd,unsigned msg,uintptr_t slot,uintptr_t l){
 assert(hwnd==1&&msg==0x8004&&slot<8&&l==0);
 if(atomic_exchange(&postfail,0))return 0;
 pthread_mutex_lock(&qlock);
 assert(tail-head<sizeof queue/sizeof queue[0]);
 queue[tail++%(sizeof queue/sizeof queue[0])]=(unsigned)slot;
 unsigned n=tail-head;
 if(n>atomic_load(&maxqueue))atomic_store(&maxqueue,n);
 pthread_mutex_unlock(&qlock);return 1;
}
static void fill(unsigned char *fd,unsigned i){
 memset(fd,0,320);uint32_t attr=i==2?0:16;memcpy(fd,&attr,4);
 if(i==0)strcpy((char*)fd+44,".");else if(i==1)strcpy((char*)fd+44,"..");
 else if(i==2)strcpy((char*)fd+44,"image.png");
 else snprintf((char*)fd+44,260,"child-%03u",i-3);
}
typedef struct {unsigned i;} Find;
M uintptr_t FindFirstFileA(const char*pat,unsigned char*fd){
 assert(strstr(pat,"C:\\synthetic-")==pat&&pat[strlen(pat)-1]=='*');usleep(65000);
 if(strstr(pat,"synthetic-8")){lastcode=2;return UINTPTR_MAX;}
 if(strstr(pat,"synthetic-9")){lastcode=5;return UINTPTR_MAX;}
 Find*f=malloc(sizeof *f);f->i=0;fill(fd,0);lastcode=0;return (uintptr_t)f;
}
M int FindNextFileA(uintptr_t x,unsigned char*fd){Find*f=(Find*)x;assert(f);if(++f->i>=163){lastcode=18;return 0;}fill(fd,f->i);usleep(25);return 1;}
M int FindClose(uintptr_t x){free((void*)x);return 1;}
M unsigned GetLastError(void){return lastcode;}
M uintptr_t TreeInsert(uintptr_t parent,const char*name,const char*path){
 assert(parent>0&&parent<10&&nodes[parent].valid&&strlen(path)<260);
 char expected[300];snprintf(expected,sizeof expected,"%s\\%s",nodes[parent].path,name);
 assert(!strcmp(expected,path));assert(strncmp(name,"child-",6)==0);
 if(parent==7&&!strcmp(name,"child-025"))return 0;
 nodes[parent].children++;nodes[parent].inserted++;inserted++;
 return parent*10000+(unsigned)nodes[parent].children;
}
M uintptr_t TreeDummy(uintptr_t handle){assert(handle>=10000);return handle+999;}
M uintptr_t TreeDummyWithText88(uintptr_t parent,const char*text){assert(parent>0&&parent<10&&nodes[parent].valid&&text);nodes[parent].loading++;return parent*10000+9999;}
M void LogFmt2(const char*fmt,const char*path,uint64_t count){assert(fmt&&path);
 unsigned want=strstr(path,"synthetic-7")?159:(strstr(path,"synthetic-8")||strstr(path,"synthetic-9")?0:160);assert(count==want);}
M int InvalidateRect(uintptr_t hwnd,void*rect,unsigned erase){assert(hwnd==2&&!rect&&!erase&&redraw);return 1;}
M uintptr_t SendMessageA(uintptr_t hwnd,unsigned msg,uintptr_t wp,uintptr_t lp){
 assert(hwnd==2);
 if(msg==0x000b){assert(!lp&&wp<=1&&redraw!=(int)wp);redraw=(int)wp;return 0;}
 if(msg==0x110a){
  assert(wp==4);if(lp>=10||!nodes[lp].valid)return 0;
  Node*n=&nodes[lp];if(n->loading)return lp*10000+9999;
  return n->children?lp*10000+1:0;
 }
 if(msg==0x1101){
  assert(wp==0);uintptr_t id=lp/10000;assert(id>0&&id<10&&nodes[id].valid);
  Node*n=&nodes[id];if(lp%10000==9999){assert(n->loading>0);n->loading--;}else{assert(n->children>0);n->children--;}
  n->clearcalls++;return 1;
 }
 if(msg==0x110c){
  assert(wp==0);unsigned char *tv=(unsigned char*)lp;uintptr_t parent;memcpy(&parent,tv+8,8);
  if(parent>=10||!nodes[parent].valid)return 0;
  uintptr_t s=(uintptr_t)nodes[parent].path;memcpy(tv+48,&s,8);return 1;
 }
 abort();
}
static void node(unsigned id){Node*n=&nodes[id];char*rec=calloc(1,276);n->path=rec+16;snprintf(n->path,260,"C:\\synthetic-%u",id);n->valid=1;n->loading=1;}
static void cancel(unsigned id){TreeCancel88(nodes[id].path);}
static unsigned queued(void){pthread_mutex_lock(&qlock);unsigned n=tail-head;pthread_mutex_unlock(&qlock);return n;}
static void drain(void){
 double until=nowms()+10000;
 while(nowms()<until){
  int slot=-1;pthread_mutex_lock(&qlock);if(head<tail)slot=(int)queue[head++%(sizeof queue/sizeof queue[0])];pthread_mutex_unlock(&qlock);
  if(slot>=0){TreeConsume88((unsigned)slot);continue;}
  if(!__atomic_load_n(&tree88Workers,__ATOMIC_ACQUIRE)&&!queued()){for(int i=0;i<8;i++)assert(tree88Slots[i]==0);assert(atomic_load(&heaps)==0);return;}
  usleep(1000);
 }
 assert(!"timeout");
}
int main(void){
 for(unsigned i=1;i<=9;i++)node(i);
 double t=nowms();assert(TreeStart88(1,nodes[1].path));double dt=nowms()-t;assert(dt<40);assert(nodes[1].loading==1&&nodes[1].children==0);
 drain();assert(nodes[1].children==160&&nodes[1].loading==0);
 assert(TreeStart88(2,nodes[2].path));cancel(2);drain();assert(nodes[2].children==0&&nodes[2].loading==1);
 assert(TreeStart88(3,nodes[3].path));assert(TreeStart88(3,nodes[3].path));drain();assert(nodes[3].children==160&&nodes[3].inserted==160);
 assert(TreeStart88(4,nodes[4].path));nodes[4].valid=0;free(nodes[4].path-16);memset(&nodes[4],0,sizeof(Node));node(4);drain();assert(nodes[4].children==0);
 assert(TreeStart88(1,nodes[1].path));assert(TreeStart88(2,nodes[2].path));assert(TreeStart88(3,nodes[3].path));assert(TreeStart88(4,nodes[4].path));
 assert(!TreeStart88(5,nodes[5].path));assert(__atomic_load_n(&tree88Workers,__ATOMIC_ACQUIRE)==4);usleep(120000);drain();
 for(unsigned i=1;i<=4;i++)assert(nodes[i].children==160);
 assert(TreeStart88(5,nodes[5].path));drain();assert(nodes[5].children==160);
 atomic_store(&postfail,1);assert(TreeStart88(6,nodes[6].path));drain();
 assert(nodes[6].children==0&&nodes[6].loading==1);
 assert(TreeStart88(7,nodes[7].path));drain();assert(nodes[7].children==159&&nodes[7].loading==1);
 assert(TreeStart88(8,nodes[8].path));drain();assert(nodes[8].children==0&&nodes[8].loading==0);
 assert(TreeStart88(9,nodes[9].path));drain();assert(nodes[9].children==0&&nodes[9].loading==1);
 TreeConsume88(8);TreeConsume88(UINT64_MAX);
 printf("PASS: delayed enumeration leaves mocked UI call %.3f ms; normal, collapse, superseded, reused handle, worker cap, failed post, failed insert, empty, access error; %u insertions; max queue %u; allocations %u\n",dt,inserted,atomic_load(&maxqueue),atomic_load(&heaps));
 assert(atomic_load(&maxqueue)<=8&&redraw);
 for(unsigned i=1;i<=9;i++)free(nodes[i].path-16);
}
