#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <assert.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <errno.h>
#include <stdarg.h>
#include <pthread.h>
#define MS __attribute__((ms_abi))
extern uint64_t qpcFreq,hLog,threadWorkCap[16],threadPixCap[16],threadFileBufCap[16];
extern uint32_t generation,scanGen,thumbSize,cacheReady,dcCacheReady,cacheHits,dcCacheHits,cacheStores,dcCacheStores;
extern uint32_t profileEnabled,visStart,visEnd,paintVisReady,paintVisTotal;
extern uint64_t profileStats[],profileJobs[],profileViews,profileFirstN,profileFullN;
extern char cacheDir[];
extern MS void* TestDiagEntry(void*);
extern MS void ProfileRequestBegin(uint64_t,unsigned,unsigned);
extern uint64_t profileRequestFirst,profileRequestFull;
extern MS void ProfileInit(void),ProfileLog(void),ProfileReset(void),BuildExtHash(void),ProfileJobReset(void*),ProfileAccumulate(void*,unsigned,uint64_t),ProfileCommit(void*,unsigned,uint64_t,uint64_t,uint64_t),ProfileWindowStart(void),ProfilePaint(void);
extern MS int ProfileFormat(void*),ProfileQuantile(void*,unsigned),TestRoute(const char*);
extern MS void *TestDecode(void*,unsigned),TestStore(void*);
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000000000ull+t.tv_nsec;}
static double cpu_ms(void){struct timespec t;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static uint32_t g32(void*p,int off){uint32_t x;memcpy(&x,(char*)p+off,4);return x;}
static void p32(void*p,int off,uint32_t x){memcpy((char*)p+off,&x,4);}
static void p64(void*p,int off,uint64_t x){memcpy((char*)p+off,&x,8);}
static uint64_t ft(struct stat*s){return (uint64_t)(s->st_mtim.tv_sec+11644473600LL)*10000000+s->st_mtim.tv_nsec/100;}
MS int GetFileAttributesExA(char*p,int cls,void*out){(void)cls;struct stat s;if(lstat(p,&s))return 0;memset(out,0,36);p32(out,0,0x80);p64(out,20,ft(&s));p32(out,28,(uint64_t)s.st_size>>32);p32(out,32,s.st_size);return 1;}
MS uint32_t GetFileAttributesA(char*p){struct stat s;return lstat(p,&s)?~0u:(S_ISDIR(s.st_mode)?0x10:0x80);}
MS int64_t CreateFileA(char*p,uint32_t flags,uint32_t share,void*sec,uint32_t disp,uint32_t opts,void*templ){(void)share;(void)sec;(void)opts;(void)templ;int f=flags==0x80000000?O_RDONLY:O_WRONLY;if(disp==1)f|=O_CREAT|O_EXCL;else if(disp==2)f|=O_CREAT|O_TRUNC;else if(disp==4)f|=O_CREAT;return open(p,f|O_NOFOLLOW,0600);}
MS unsigned GetFileType(int64_t fd){struct stat s;return !fstat(fd,&s)&&S_ISREG(s.st_mode)?1:0;}
MS int SetFilePointerEx(int64_t fd,int64_t offset,int64_t *out,unsigned method){assert(method==0);off_t a=lseek(fd,offset,SEEK_SET);if(a<0)return 0;if(out)*out=a;return 1;}
MS int GetFileSizeEx(int64_t fd,uint64_t*n){struct stat s;if(fstat(fd,&s))return 0;*n=s.st_size;return 1;}
MS int GetFileTime(int64_t fd,uint64_t*c,uint64_t*a,uint64_t*m){struct stat s;if(fstat(fd,&s))return 0;if(c)*c=0;if(a)*a=0;if(m)*m=ft(&s);return 1;}
MS int ReadFile(int64_t fd,void*p,uint32_t n,uint32_t*got,void*ov){(void)ov;ssize_t a=read(fd,p,n);if(a<0)return 0;*got=a;return 1;}
MS int WriteFile(int64_t fd,void*p,uint32_t n,uint32_t*got,void*ov){(void)ov;ssize_t a=write(fd,p,n);if(a<0)return 0;*got=a;return 1;}
MS int CloseHandle(int64_t fd){return close(fd)==0;}
MS int DeleteFileA(char*p){return unlink(p)==0;}
MS int MoveFileExA(char*a,char*b,uint32_t flags){(void)flags;return rename(a,b)==0;}
MS int GetLastError(void){return errno;}
MS void *VirtualAlloc(void*a,size_t n,unsigned type,unsigned prot){(void)a;(void)type;(void)prot;return malloc(n);}
MS int VirtualFree(void*p,size_t n,unsigned type){(void)n;(void)type;free(p);return 1;}
MS int lstrlenA(const char*s){return (int)strlen(s);}
MS int lstrcmpiA(const char*a,const char*b){return strcasecmp(a,b);}
MS char*lstrcpynA(char*d,const char*s,int n){if(n>0){strncpy(d,s,n-1);d[n-1]=0;}return d;}
MS char*lstrcpyA(char*d,const char*s){return strcpy(d,s);}
MS char*lstrcatA(char*d,const char*s){return strcat(d,s);}
MS int QueryPerformanceCounter(uint64_t*p){*p=ns();return 1;}
MS int QueryPerformanceFrequency(uint64_t*p){*p=1000000000;return 1;}
MS uint64_t GetTickCount64(void){return ns()/1000000;}
MS void Sleep(unsigned ms){usleep(ms*1000);}
MS int GetEnvironmentVariableA(char*n,char*b,unsigned cap){char*v=getenv(n);if(!v)return 0;unsigned len=strlen(v);if(len>=cap)return len+1;memcpy(b,v,len+1);return len;}
MS void *GetModuleHandleA(const char*p){(void)p;return (void*)1;}
MS int meminfo(void*h,void*out,unsigned size){(void)h;assert(size==80);struct rusage r;getrusage(RUSAGE_SELF,&r);p64(out,8,(uint64_t)r.ru_maxrss*1024);FILE*f=fopen("/proc/self/statm","r");unsigned long pages=0,resident=0;assert(f&&fscanf(f,"%lu %lu",&pages,&resident)==2);fclose(f);p64(out,16,resident*sysconf(_SC_PAGESIZE));return 1;}
MS void*GetProcAddress(void*h,const char*n){(void)h;return !strcmp(n,"K32GetProcessMemoryInfo")?(void*)meminfo:0;}
MS void*GetCurrentProcess(void){return (void*)1;}
struct B{unsigned w,h;uint8_t p[];};static _Atomic unsigned bitmaps;
MS void*GetDC(void*a){(void)a;return (void*)1;}
MS struct B*CreateCompatibleBitmap(void*a,unsigned w,unsigned h){(void)a;assert(w&&h&&w<=256&&h<=256);struct B*b=malloc(sizeof *b+w*h*4);assert(b);b->w=w;b->h=h;bitmaps++;return b;}
MS int SetDIBits(void*a,struct B*b,unsigned start,unsigned h,void*px,void*hdr,unsigned use){(void)a;(void)start;(void)hdr;(void)use;assert(h==b->h);memcpy(b->p,px,b->w*b->h*4);return h;}
MS int DeleteObject(struct B*b){assert(b&&bitmaps);free(b);bitmaps--;return 1;}
MS int ReleaseDC(void*a,void*b){(void)a;(void)b;return 1;}
MS unsigned GetGuiResources(void*p,unsigned mode){(void)p;(void)mode;return bitmaps;}
MS int wsprintfA(char*out,const char*fmt,...){
 __builtin_ms_va_list ap;__builtin_ms_va_start(ap,fmt);char *q=out;
 while(*fmt){
  if(*fmt!='%'){*q++=*fmt++;continue;}
  char spec[32]="%";unsigned i=1;fmt++;
  while(*fmt&&strchr("0123456789-+.",*fmt)){assert(i<30);spec[i++]=*fmt++;}
  char c=*fmt++;spec[i++]=c;spec[i]=0;
  if(c=='s')q+=sprintf(q,spec,__builtin_va_arg(ap,char*));
  else if(c=='u'||c=='x'||c=='X'||c=='d'||c=='i'||c=='c')q+=sprintf(q,spec,__builtin_va_arg(ap,unsigned));
  else if(c=='%')*q++='%';
  else {fprintf(stderr,"unsupported wsprintf spec %c\n",c);abort();}
  assert(q-out<500);
 }
 *q=0;__builtin_ms_va_end(ap);return q-out;
}
static void*prof_thread(void*arg){
 uint8_t e[384]={0};strcpy((char*)e+32,"synthetic.PNG");p32(e,340,(uintptr_t)arg);
 for(unsigned i=0;i<10000;i++){ProfileJobReset(e);ProfileAccumulate(e,0,5);ProfileAccumulate(e,1,2);ProfileAccumulate(e,2,3);ProfileCommit(e,1,1,20,1);}
 return NULL;
}
static void stress(void){
 pthread_t t[4];ProfileReset();double a=cpu_ms();
 for(uintptr_t i=0;i<4;i++)assert(!pthread_create(&t[i],0,prof_thread,(void*)i));
 for(unsigned i=0;i<4;i++)assert(!pthread_join(t[i],0));
 assert(profileStats[0]==40000&&profileStats[2]==40000*22&&profileStats[3]==40000&&profileStats[4]==40000*5&&profileStats[5]==40000*10&&profileStats[6]==40000*2&&profileStats[7]==40000*3&&profileStats[8]==40000&&profileStats[10]==40000);
 printf("40000 concurrent profile commits exact, process CPU %.3f ms\n",cpu_ms()-a);ProfileReset();
}
static void known(void){
 uint8_t e[384]={0};strcpy((char*)e+32,"C:\\test\\a.PNG");assert(ProfileFormat(e)==0);
 strcpy((char*)e+32,"C:\\dot.dir\\file.JpEg");assert(ProfileFormat(e)==1);
 strcpy((char*)e+32,"C:\\dot.dir\\file");assert(ProfileFormat(e)==11);
 strcpy((char*)e+32,"C:\\test\\a.PNG");
 ProfileReset();ProfileJobReset(e);ProfileAccumulate(e,0,20);ProfileAccumulate(e,1,7);ProfileAccumulate(e,2,3);
 ProfileCommit(e,1,5,50,5);assert(profileStats[0]==1&&profileStats[2]==60&&profileStats[3]==5&&profileStats[4]==20&&profileStats[5]==20&&profileStats[6]==7&&profileStats[7]==3&&profileStats[8]==5&&ProfileQuantile(profileStats,50)==64);
 ProfileJobReset(e);p32(e,336,'C');ProfileCommit(e,1,300,0,0);assert(profileStats[32]==1&&ProfileQuantile(profileStats+32,95)==512);
 p32(e,336,0);ProfileJobReset(e);ProfileCommit(e,0,1,2000000,0);assert(profileStats[0]==2&&profileStats[1]==1&&ProfileQuantile(profileStats,95)==0);
 visStart=10;visEnd=20;ProfileWindowStart();assert(profileViews==1);ProfileWindowStart();assert(profileViews==1);
 paintVisReady=1;paintVisTotal=5;ProfilePaint();assert(profileFirstN==1&&!profileFullN);
 paintVisReady=paintVisTotal=10;ProfilePaint();assert(profileFirstN==1&&profileFullN==1);
 ProfileReset();assert(!profileStats[0]&&!profileViews&&!profileFirstN);
 ProfileRequestBegin(ns()/1000-1000,generation,0);
 paintVisReady=0;paintVisTotal=5;ProfilePaint();assert(!profileRequestFirst&&!profileRequestFull);
 paintVisReady=1;ProfilePaint();assert(profileRequestFirst&&!profileRequestFull);
 uint64_t inputFirst=profileRequestFirst;
 paintVisReady=paintVisTotal=10;generation++;ProfilePaint();assert(!profileRequestFull);generation--;
 ProfilePaint();assert(profileRequestFirst==inputFirst&&profileRequestFull>=inputFirst);
 puts("profile known aggregation, quantiles, extension, viewport, request generation and reset exact");
}
int main(int argc,char**argv){
 setvbuf(stdout,NULL,_IONBF,0);assert(argc>=4);generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=1;
 snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;
 BuildExtHash();ProfileInit();if(profileEnabled){known();stress();}
 uint8_t diag[384]={0};strcpy((char*)diag+32,"synthetic.zzz");p32(diag,292,thumbSize);p32(diag,296,generation);
 assert(!TestDiagEntry(diag)&&g32(diag,348)==3&&g32(diag,368)==19&&g32(diag,356)==0&&g32(diag,360)==0);
 puts("refusal before dimensions: argument-5 extension and zero dimensions exact");
 uint64_t combined=0;unsigned good=0,bad=0;
 double starts[2];uint8_t *saved[128]={0};size_t lens[128]={0};uint32_t widths[128]={0},heights[128]={0};
 assert(argc-2<128);
 for(unsigned pass=0;pass<2;pass++){
  starts[pass]=ns()/1e6;double cstart=cpu_ms();
  for(int j=2;j<argc;j++){
   uint8_t e[384]={0};struct stat st;assert(!stat(argv[j],&st));assert(strlen(argv[j])<260);
   strcpy((char*)e+32,argv[j]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(argv[j]));
   struct B*b=TestDecode(e,(j-2)&3);
   if(!b){assert(!pass);bad++;printf("refusal %d detail %u\n",g32(e,348),g32(e,368));continue;}
   size_t n=b->w*b->h*4;unsigned idx=j-2;
   if(!pass){good++;saved[idx]=malloc(n);assert(saved[idx]);memcpy(saved[idx],b->p,n);lens[idx]=n;widths[idx]=b->w;heights[idx]=b->h;TestStore(e);}
   else{if(!(saved[idx]&&lens[idx]==n&&b->w==widths[idx]&&b->h==heights[idx]&&!memcmp(saved[idx],b->p,n))){
      fprintf(stderr,"cache mismatch %s route=%c sizes %zu/%zu dims %u/%u %u/%u first %u/%u\n",argv[j],g32(e,336),lens[idx],n,widths[idx],b->w,heights[idx],b->h,saved[idx]?saved[idx][0]:0,b->p[0]);abort();
    }assert(g32(e,336)=='C'||g32(e,336)=='D');}
   for(size_t i=0;i<n;i++)combined=combined*1099511628211ull+b->p[i];
   DeleteObject(b);
  }
  printf("pass %u wall_ms %.3f cpu_ms %.3f cache_hits %u dc_hits %u\n",pass,ns()/1e6-starts[pass],cpu_ms()-cstart,cacheHits,dcCacheHits);
 }
 assert(!bad&&good==(unsigned)(argc-2)&&cacheHits==good&&!bitmaps);
 if(profileEnabled){uint64_t samples=0;for(int i=0;i<24;i++)samples+=profileStats[i*32];assert(samples==2*good);ProfileLog();}
 else{for(int i=0;i<24;i++)assert(!profileStats[i*32]);}
 printf("mixed fixtures %u cold+warm exact digest %016llx, workcaps %llu/%llu/%llu/%llu\n",good,(unsigned long long)combined,(unsigned long long)threadWorkCap[0],(unsigned long long)threadWorkCap[1],(unsigned long long)threadWorkCap[2],(unsigned long long)threadWorkCap[3]);
 for(int i=0;i<argc-2;i++)free(saved[i]);
 return 0;
}
