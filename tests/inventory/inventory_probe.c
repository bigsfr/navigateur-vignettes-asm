#define _GNU_SOURCE
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <ctype.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>
#define MS __attribute__((ms_abi))
#define MAX 1048576u
#define ES 384u
#define BATCH 4096u
uint32_t paintActive,scanQuiesce;int32_t selIndex;uint8_t *entries;uint32_t entryCommitted,inventoryAllocFailed,count,generation=1,scanGen=1,droppedCount,longPathCount,scanUnicodeCount,scanReparseCount,scanDirErrorCount,scanDepthCount,seenCount,dirCount;
uint64_t scanMtime=123,hwndMain;char firstName[260],szDot[]=".",szDotDot[]="..",szFmtScanErr[]="err";
extern MS void AddFile(char*,char*,uint32_t,uint64_t),ScanDir(char*,int,int);
extern MS void *InventoryEnsureEntry(uint32_t);extern MS int InventoryCopySelectedPath(char*);
static int fail_reserve,fail_commit,commit_calls,last_error,notifications,cancel_after;
static uint64_t committed;
static double first_notify,scan_t0;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return 1e3*t.tv_sec+t.tv_nsec/1e6;}
MS void *VirtualAlloc(void*p,uint64_t n,uint32_t kind,uint32_t prot){assert(prot==4);if(kind==0x2000){assert(!p&&n==(uint64_t)MAX*ES);if(fail_reserve)return NULL;void*r=mmap(NULL,n,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);return r==MAP_FAILED?NULL:r;}assert(kind==0x1000&&n==(uint64_t)BATCH*ES&&p==entries+committed);if(fail_commit&&commit_calls>=fail_commit)return NULL;assert(!mprotect(p,n,PROT_READ|PROT_WRITE));commit_calls++;committed+=n;return p;}
MS int lstrlenA(const char*p){return strlen(p);}
MS char*lstrcpynA(char*d,const char*s,int n){snprintf(d,n,"%s",s);return d;}
MS int lstrcmpiA(char*a,char*b){return strcasecmp(a,b);}
MS int RouteForName(char*p){size_t n=strlen(p);return n>4&&!strcasecmp(p+n-4,".bmp")?'B':0;}
MS int PostMessageA(uint64_t a,unsigned b,uint64_t c,uint64_t d){if(!notifications)first_notify=now()-scan_t0;notifications++;if(cancel_after&&count>=cancel_after)generation++;return 1;}
MS void LogFmt2(const char*fmt,int a,const char*b){}
MS int GetLastError(void){return last_error;}
static void path(char*d,const char*s){size_t n=strlen(s);assert(n<1024);for(size_t i=0;i<=n;i++)d[i]=s[i]=='\\'?'/':s[i];}
static uint32_t attrs(struct stat*s){return S_ISLNK(s->st_mode)?0x400:S_ISDIR(s->st_mode)?16:128;}
MS uint32_t GetFileAttributesA(char*s){char p[1024];struct stat st;path(p,s);if(lstat(p,&st)){last_error=3;return ~0u;}return attrs(&st);}
struct find{char root[1024];struct dirent**v;int n,i;};
static void u32(void*p,int off,uint32_t v){memcpy((char*)p+off,&v,4);}
static uint32_t g32(void*p,int off){uint32_t n;memcpy(&n,(char*)p+off,4);return n;}
MS int FindNextFileA(struct find*f,void*out){while(f->i<f->n){struct dirent*d=f->v[f->i++];char p[1400];snprintf(p,sizeof p,"%s/%s",f->root,d->d_name);struct stat st;if(lstat(p,&st))continue;memset(out,0,592);u32(out,0,attrs(&st));u32(out,32,st.st_size);snprintf((char*)out+44,260,"%s",d->d_name);return 1;}last_error=18;return 0;}
MS int FindClose(struct find*f){for(int i=0;i<f->n;i++)free(f->v[i]);free(f->v);free(f);return 1;}
MS struct find*FindFirstFileA(char*s,void*out){struct find*f=calloc(1,sizeof *f);path(f->root,s);size_t n=strlen(f->root);assert(n>1&&f->root[n-1]=='*');f->root[n-1]=0; if(strstr(f->root,"/denied/")){last_error=5;free(f);return(void*)-1;}f->n=scandir(f->root,&f->v,NULL,alphasort);if(f->n<0){last_error=3;free(f);return(void*)-1;}if(!FindNextFileA(f,out)){FindClose(f);last_error=2;return(void*)-1;}return f;}
static void reset(void){count=droppedCount=longPathCount=scanUnicodeCount=scanReparseCount=scanDirErrorCount=scanDepthCount=seenCount=dirCount=inventoryAllocFailed=notifications=0;generation++;scanGen=generation;scan_t0=now();first_notify=0;}
static void add(uint32_t n){char p[64];for(uint32_t i=0;i<n;i++){snprintf(p,sizeof p,"C:\\synthetic\\%09u.bmp",i);AddFile(p,p,'B',i);}}
static void validate(uint32_t n){uint8_t*base=entries;assert(count==n);for(uint32_t i=0;i<n;i++){uint8_t*q=base+(uint64_t)i*ES;assert(g32(q,0)==0&&g32(q,4)=='B'&&g32(q,16)==i&&g32(q,344)==13);char expect[64];snprintf(expect,sizeof expect,"C:\\synthetic\\%09u.bmp",i);assert(!strcmp((char*)q+32,expect));}}
static int cmpstr(const void*a,const void*b){return strcmp(*(char*const*)a,*(char*const*)b);}
int main(int argc,char**argv){assert(argc==2);fail_reserve=1;reset();add(1);assert(!entries&&count==0&&inventoryAllocFailed&&droppedCount==1);fail_reserve=0;reset();fail_commit=1;add(BATCH+2);assert(count==BATCH&&droppedCount==2&&inventoryAllocFailed&&entryCommitted==BATCH);uint8_t*base=entries;fail_commit=0;
 for(uint32_t n=16383;n<=16385;n++){reset();add(n);validate(n);printf("flat %u recognized, %.3f ms inventory, first entry notification %.3f ms, committed %u entries\n",n,now()-scan_t0,first_notify,entryCommitted);assert(entries==base&&!droppedCount);}
 reset();add(19008);validate(19008);printf("flat 19008 recognized, %.3f ms inventory, first notification %.3f ms, committed bytes %llu\n",now()-scan_t0,first_notify,(unsigned long long)committed);assert(entries==base);selIndex=19007;char selected[260];assert(InventoryCopySelectedPath(selected)&&!strcmp(selected,"C:\\synthetic\\000019007.bmp")&&!paintActive);scanQuiesce=1;assert(!InventoryCopySelectedPath(selected)&&!paintActive);scanQuiesce=0;
 // Reach the hard logical ceiling through sequential batches, without committing every physical page.
 for(uint32_t i=entryCommitted;i<MAX;i+=BATCH)assert(InventoryEnsureEntry(i)==base+(uint64_t)i*ES);
 count=MAX-1;AddFile("C:\\last.bmp","last.bmp",'B',9);assert(count==MAX&&!inventoryAllocFailed);AddFile("C:\\overflow.bmp","overflow.bmp",'B',10);assert(count==MAX&&droppedCount==1);assert(!strcmp((char*)base+(uint64_t)(MAX-1)*ES+32,"C:\\last.bmp"));printf("ceiling %u entries, no relocation, explicit drop, %llu bytes virtual commit\n",MAX,(unsigned long long)committed);
 reset();ScanDir(argv[1],0,0);assert(count==1&&scanUnicodeCount==1&&scanReparseCount==2&&scanDirErrorCount==0);printf("real flat %u, skip links %u, Unicode refused %u\n",count,scanReparseCount,scanUnicodeCount);
 reset();ScanDir(argv[1],1,0);assert(count==19009&&scanUnicodeCount==1&&scanReparseCount==2&&scanDirErrorCount==1&&longPathCount>=1);char**names=malloc(count*sizeof *names);for(uint32_t i=0;i<count;i++)names[i]=(char*)base+(uint64_t)i*ES+32;qsort(names,count,sizeof *names,cmpstr);for(uint32_t i=1;i<count;i++)assert(strcmp(names[i-1],names[i]));free(names);printf("real recursive %u (19008 descendants + root), links %u, Unicode %u, denied %u, long %u, %.3f ms, no duplicate\n",count,scanReparseCount,scanUnicodeCount,scanDirErrorCount,longPathCount,now()-scan_t0);
 reset();cancel_after=512;ScanDir(argv[1],1,0);assert(count==512&&generation!=scanGen);cancel_after=0;reset();ScanDir(argv[1],0,0);assert(count==1);printf("cancellation at batch boundary and flat mode after recursion passed\n");munmap(entries,(uint64_t)MAX*ES);return 0;}
