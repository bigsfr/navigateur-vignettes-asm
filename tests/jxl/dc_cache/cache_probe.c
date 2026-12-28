#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <assert.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <dirent.h>
#include <time.h>
#define MS __attribute__((ms_abi))
char cacheDir[300],szDCCacheLease[]="%sjxdc.lock",szDCCachePattern[]="%s*.jd?",szFmtCachePath[]="%s%s",szExtJxl[]="jxl";
uint32_t dcCacheReady,dcCacheHits,cacheHits,dcCacheInvalid,dcCacheStores,generation=7,thumbSize;
uint64_t dcCacheBytes,dcCacheLease,cacheDiskBytes;
uint32_t cacheReady=1,cacheIndexReady,cacheIndexComplete,cacheIndexCount,cacheStoreDisabled,cacheStoreFullLogged,cacheStores,cacheStoreFails,cacheStoreLogDone;
char szFmtCacheStoreFail[]="",szCacheStoreDisabled[]="",szFmtCacheFull[]="";
char szCacheStartupIncomplete92[]="",szDCCacheStartupIncomplete92[]="";
char szFmtCachePattern[]="%s*.v18",szFmtCacheLog[]="",szFmtCacheIndex[]="";
extern uint8_t cacheIndexState[262144];extern uint32_t cacheIndexBytes[262144];extern uint64_t cacheIndexKeys[262144];
extern MS void PruneCache(void),CacheNormalPackCRC(void*,size_t);
MS void LogFmt5(void*p,...){(void)p;}
MS void LogLine(void*p){(void)p;}
MS void LogFmt4(void*p,...){(void)p;}
extern MS int CacheIndexInsert(uint64_t key,uint32_t bytes);
extern MS int CacheIndexRemove(uint64_t key);
MS int GetLastError(void){return errno;}
extern MS void CacheStore(void*,void*);
extern MS void* CacheLoad(void*);
static _Alignas(32) uint8_t scratch[270336],bitmap[262144];
static uint64_t bitmap_size;
static int fail_write,fail_move,change_gen_on_write;
static const char *touch_old_on_write;
extern MS void DCCacheStartup(void),DCCacheStore(void*,void*,size_t);
extern MS void* DCCacheLoad(void*);
extern MS int CacheAsyncPush(void*,void*);
extern MS void* CacheAsyncTake(void);
extern MS void CacheAsyncRelease(void*);
extern MS uint32_t DCCachePack(void*,void*,uint64_t),DCCacheValidate(void*,void*,uint64_t),DCCacheReserve(uint64_t),DCCacheCRC(void*,uint64_t);
extern MS int DecodeJxlNative(void*,uint64_t,uint32_t,void*);
extern MS uint64_t CacheKey(void*);
static void u32(void*p,size_t o,uint32_t x){memcpy((uint8_t*)p+o,&x,4);}
static void u64(void*p,size_t o,uint64_t x){memcpy((uint8_t*)p+o,&x,8);}
static uint32_t g32(void*p,size_t o){uint32_t x;memcpy(&x,(uint8_t*)p+o,4);return x;}
static uint64_t ft(struct stat*s){return (uint64_t)(s->st_mtim.tv_sec+11644473600LL)*10000000+s->st_mtim.tv_nsec/100;}
static uint32_t attr(struct stat*s){return S_ISDIR(s->st_mode)?0x10:S_ISLNK(s->st_mode)?0x400:0x80;}
MS int GetFileAttributesExA(char*p,int cls,void*out){struct stat s;if(lstat(p,&s))return 0;memset(out,0,36);u32(out,0,attr(&s));u64(out,20,ft(&s));u32(out,28,(uint64_t)s.st_size>>32);u32(out,32,s.st_size);return 1;}
MS uint32_t GetFileAttributesA(char*p){struct stat s;return lstat(p,&s)?~0u:attr(&s);}
MS int64_t CreateFileA(char*p,uint32_t flags,uint32_t share,void*sec,uint32_t disp,uint32_t opts,void*templ){int f=flags==0x80000000?O_RDONLY:O_WRONLY;if(disp==1)f|=O_CREAT|O_EXCL;else if(disp==2)f|=O_CREAT|O_TRUNC;else if(disp==4)f|=O_CREAT;f|=O_NOFOLLOW;int fd=open(p,f,0600);if(fd<0)return -1;if(disp==4&&flock(fd,LOCK_EX|LOCK_NB)){close(fd);return -1;}return fd;}
MS unsigned GetFileType(int64_t fd){struct stat s;return !fstat(fd,&s)&&S_ISREG(s.st_mode)?1:0;}
MS int GetFileSizeEx(int64_t fd,uint64_t*n){struct stat s;if(fstat(fd,&s))return 0;*n=s.st_size;return 1;}
MS int ReadFile(int64_t fd,void*p,uint32_t n,uint32_t*got,void*ov){ssize_t a=read(fd,p,n);if(a<0)return 0;*got=a;return 1;}
MS int WriteFile(int64_t fd,void*p,uint32_t n,uint32_t*got,void*ov){ssize_t a=write(fd,p,fail_write?n-1:n);if(a<0)return 0;*got=a;if(change_gen_on_write)generation++;if(touch_old_on_write){struct stat x;assert(!stat(touch_old_on_write,&x));struct timespec ts[2]={x.st_atim,x.st_mtim};ts[1].tv_sec++;assert(!utimensat(AT_FDCWD,touch_old_on_write,ts,0));}return 1;}
MS int CloseHandle(int64_t fd){return close(fd)==0;}
MS int DeleteFileA(char*p){return unlink(p)==0;}
MS int MoveFileExA(char*a,char*b,uint32_t flags){return !fail_move&&rename(a,b)==0;}
MS int wsprintfA(char*out,const char*fmt,const char*a,const char*b){return !strcmp(fmt,"%s%s")?sprintf(out,fmt,a,b):sprintf(out,fmt,a);}
struct F{DIR*d;int normal;};
MS int FindNextFileA(struct F*f,void*out){struct dirent*e;while((e=readdir(f->d))){size_t n=strlen(e->d_name);if(n<4||(f->normal?strcmp(e->d_name+n-4,".v18"):strncmp(e->d_name+n-4,".jd",3)))continue;char p[640];snprintf(p,sizeof p,"%s%s",cacheDir,e->d_name);struct stat s;if(lstat(p,&s))continue;memset(out,0,592);u32(out,0,attr(&s));u32(out,28,(uint64_t)s.st_size>>32);u32(out,32,s.st_size);snprintf((char*)out+44,260,"%s",e->d_name);return 1;}errno=18;return 0;}
MS struct F*FindFirstFileA(char*pattern,void*out){struct F*f=calloc(1,sizeof *f);f->normal=strstr(pattern,"*.v18")!=NULL;f->d=opendir(cacheDir);if(!f->d||!FindNextFileA(f,out)){if(f->d){closedir(f->d);errno=2;}free(f);return(void*)-1;}return f;}
MS int FindClose(struct F*f){closedir(f->d);free(f);return 1;}
MS void CachePathKey(uint64_t key,char*out){sprintf(out,"%s%016llx.v18",cacheDir,(unsigned long long)key);}
MS void*ScratchBuf(void*entry){return scratch;}
MS int IsExtIn(uint8_t*e,char*ext){char*p=(char*)e+32;size_t n=strlen(p);return n>=4&&!strcmp(p+n-4,".jxl");}
MS void*BgraToBitmap(void*p,uint32_t w,uint32_t h){bitmap_size=(uint64_t)w*h*4;assert(bitmap_size<=sizeof bitmap);memcpy(bitmap,p,bitmap_size);return bitmap;}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static int cmpd(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return(x>y)-(x<y);}
static void writefile(const char*p,const void*b,size_t n){FILE*f=fopen(p,"wb");assert(f&&fwrite(b,1,n,f)==n);fclose(f);}
int main(int argc,char**argv){
 assert(argc==4);thumbSize=atoi(argv[3]);snprintf(cacheDir,sizeof cacheDir,"%s/",argv[2]);
 struct stat st;assert(!stat(argv[1],&st));FILE*f=fopen(argv[1],"rb");assert(f);size_t n=st.st_size;void*src=malloc(n);assert(fread(src,1,n,f)==n);fclose(f);
 void*work=aligned_alloc(32,32<<20),*out=aligned_alloc(32,4<<20);assert(work&&out);
 uint8_t info[128],e[384]={0};double cold[7],warm[31];
 for(int i=0;i<7;i++){memset(info,0,sizeof info);u64(info,16,(uintptr_t)out);u64(info,24,(uintptr_t)work);u64(info,32,32<<20);u64(info,48,4<<20);double t=now();assert(DecodeJxlNative(src,n,thumbSize,info)==1);cold[i]=now()-t;assert(g32(info,96)==0x4a584c44);}
 size_t bytes=(size_t)g32(info,8)*g32(info,12)*4;u64(e,16,n);u64(e,24,ft(&st));assert(strlen(argv[1])<260);strcpy((char*)e+32,argv[1]);u32(e,292,thumbSize);u32(e,296,generation);memcpy(e+320,info,16);u32(e,376,0x4a584c44);
 char tmp[640],foreign[640],record[640];snprintf(tmp,sizeof tmp,"%s0000000000000001.jdt",cacheDir);snprintf(foreign,sizeof foreign,"%snot-ours.jdt",cacheDir);writefile(tmp,"x",1);writefile(foreign,"x",1);
 DCCacheStartup();assert(dcCacheReady&&access(tmp,F_OK)&&!access(foreign,F_OK));assert(DCCacheCRC("123456789",9)==0xe3069283);
 memcpy(scratch+32,out,bytes);assert(DCCachePack(e,scratch,bytes+351)==0);memcpy(scratch+32,out,bytes);
 assert(CacheAsyncPush(e,scratch));memset(scratch,0xcc,sizeof scratch);
 char *slot=CacheAsyncTake();assert(slot);
 DCCacheStore(slot+64,*(void**)(slot+8),*(size_t*)(slot+16));CacheAsyncRelease(slot);assert(dcCacheStores==1);snprintf(record,sizeof record,"%s%016llx.jdc",cacheDir,(unsigned long long)CacheKey(e));assert(!access(record,F_OK));
 assert(DCCacheLoad(e)==bitmap&&bitmap_size==bytes&&!memcmp(bitmap,out,bytes));
 // Same owned-slot write path in normal namespace (synthetic normal tag).
 uint8_t en[384];memcpy(en,e,sizeof en);u32(en,376,0);
 memcpy(scratch+32,out,bytes);assert(CacheAsyncPush(en,scratch));memset(scratch,0xcc,sizeof scratch);
 slot=CacheAsyncTake();assert(slot);CacheStore(slot+64,*(void**)(slot+8));CacheAsyncRelease(slot);
 assert(cacheStores==1);char nr[640];snprintf(nr,sizeof nr,"%s%016llx.v18",cacheDir,(unsigned long long)CacheKey(en));
 assert(CacheLoad(en)==bitmap&&bitmap_size==bytes&&!memcmp(bitmap,out,bytes));
 char nt[640];snprintf(nt,sizeof nt,"%s0000000000000000.nct",cacheDir);
 fail_write=1;memcpy(scratch+32,out,bytes);scratch[32]^=255;CacheStore(en,scratch);fail_write=0;
 assert(access(nt,F_OK)&&CacheLoad(en)==bitmap&&!memcmp(bitmap,out,bytes));
 fail_move=1;memcpy(scratch+32,out,bytes);scratch[32]^=255;CacheStore(en,scratch);fail_move=0;
 assert(access(nt,F_OK)&&CacheLoad(en)==bitmap&&!memcmp(bitmap,out,bytes));
 change_gen_on_write=1;memcpy(scratch+32,out,bytes);scratch[32]^=255;CacheStore(en,scratch);change_gen_on_write=0;generation--;
 assert(access(nt,F_OK)&&CacheLoad(en)==bitmap&&!memcmp(bitmap,out,bytes));
 writefile(nt,"orphan",6);close(dcCacheLease);DCCacheStartup();assert(dcCacheReady&&access(nt,F_OK));
 // Simulate process restart: an old-render cache file is counted by
 // enumeration, even though its v57 pixels must be rejected.
 FILE *old=fopen(nr,"rb");assert(old&&fread(scratch,1,bytes+32,old)==bytes+32);fclose(old);
 u32(scratch,16,57);CacheNormalPackCRC(scratch,bytes+32);writefile(nr,scratch,bytes+32);assert(!CacheLoad(en));
 memset(cacheIndexState,0,sizeof cacheIndexState);memset(cacheIndexBytes,0,sizeof cacheIndexBytes);memset(cacheIndexKeys,0,sizeof cacheIndexKeys);
 cacheIndexCount=0;cacheIndexReady=0;cacheDiskBytes=0;
 char foreignv[640];snprintf(foreignv,sizeof foreignv,"%snotes.v18",cacheDir);writefile(foreignv,"foreign",7);
 PruneCache();assert(cacheIndexReady&&cacheIndexComplete&&cacheDiskBytes==bytes+32&&cacheIndexCount==1&&!access(foreignv,F_OK));
 uint64_t oldcharge=cacheDiskBytes,cap=512ull<<20,key=CacheKey(en);
 assert(oldcharge==bytes+32&&cacheIndexCount==1);
 // Exact same-key replacement at the cap: charge only the delta.
 cacheDiskBytes=cap;memcpy(scratch+32,out,bytes);scratch[32]^=255;
 CacheStore(en,scratch);assert(cacheDiskBytes==cap&&CacheLoad(en)==bitmap&&bitmap[0]==(uint8_t)(((uint8_t*)out)[0]^255)&&cacheIndexCount==1);
 // Failed rename, old record and ledger unchanged.
 fail_move=1;memcpy(scratch+32,out,bytes);CacheStore(en,scratch);fail_move=0;
 assert(cacheDiskBytes==cap&&access(nt,F_OK)&&CacheLoad(en)==bitmap&&bitmap[0]==(uint8_t)(((uint8_t*)out)[0]^255));
 touch_old_on_write=nr;memcpy(scratch+32,out,bytes);CacheStore(en,scratch);touch_old_on_write=NULL;
 assert(cacheDiskBytes==cap&&access(nt,F_OK)&&CacheLoad(en)==bitmap&&bitmap[0]==(uint8_t)(((uint8_t*)out)[0]^255));
 // Shrink record (same key); regrow exactly to cap, then restore pixels.
 uint32_t oldw=g32(en,328),oldh=g32(en,332);u32(en,328,oldw-1);
 size_t small=(size_t)(oldw-1)*oldh*4;
 memcpy(scratch+32,out,bytes);CacheStore(en,scratch);assert(cacheDiskBytes==cap-(bytes-small));
 // Full cache with a smaller old record: growth beyond cap is refused.
 cacheDiskBytes=cap;u32(en,328,oldw);memcpy(scratch+32,out,bytes);CacheStore(en,scratch);
 assert(cacheDiskBytes==cap&&CacheLoad(en)==bitmap&&bitmap_size==small);
 cacheDiskBytes=cap-(bytes-small);u32(en,328,oldw);memcpy(scratch+32,out,bytes);CacheStore(en,scratch);assert(cacheDiskBytes==cap&&CacheLoad(en)==bitmap&&!memcmp(bitmap,out,bytes));
 // Unknown ledger must not subtract even if file exists and matches size.
 assert(CacheIndexRemove(key)==1);memcpy(scratch+32,out,bytes);scratch[32]^=255;CacheStore(en,scratch);
 assert(cacheDiskBytes==cap&&!CacheLoad(en)&&cacheIndexCount==0);
 cacheIndexReady=0;assert(CacheLoad(en)==bitmap&&!memcmp(bitmap,out,bytes));cacheIndexReady=1; // verify physical record, index miss remains correct
 assert(CacheIndexInsert(key,bytes+32)==1);
 // Actual file changed size since accounting: conservative.
 assert(!truncate(nr,bytes+31));memcpy(scratch+32,out,bytes);CacheStore(en,scratch);
 assert(cacheDiskBytes==cap&&!CacheLoad(en)&&access(nt,F_OK));
 assert(!truncate(nr,bytes+32)); // content no longer valid, repair exactly counted size
 memcpy(scratch+32,out,bytes);CacheStore(en,scratch);assert(cacheDiskBytes==cap&&CacheLoad(en)==bitmap&&!memcmp(bitmap,out,bytes));
 // Foreign reparse point is never replaced, even with known ledger key.
 char foreignNormal[640];snprintf(foreignNormal,sizeof foreignNormal,"%sforeign-normal",cacheDir);
 assert(!rename(nr,foreignNormal)&&!symlink(foreignNormal,nr));
 memcpy(scratch+32,out,bytes);CacheStore(en,scratch);assert(cacheDiskBytes==cap&&GetFileAttributesA(nr)==0x400);
 assert(!unlink(nr)&&!rename(foreignNormal,nr));
 cacheDiskBytes=oldcharge;
 printf("normal ledger: exact same-key at 512MiB, shrink/grow net delta, failed rename, unknown and reparse refusal passed\n");
 dcCacheReady=0;memcpy(scratch+32,out,bytes);scratch[32]^=255;CacheStore(en,scratch);
 assert(access(nt,F_OK)&&CacheLoad(en)==bitmap&&!memcmp(bitmap,out,bytes));dcCacheReady=1;
 printf("normal atomic replacement: short write, failed rename, stale generation, orphan cleanup, quota and no-lease refusal passed\n");
 FILE *nf=fopen(nr,"rb");assert(nf);uint8_t *nb=malloc(bytes+33);assert(nb&&fread(nb,1,bytes+32,nf)==bytes+32);fclose(nf);
 nb[bytes+31]^=1;writefile(nr,nb,bytes+32);assert(!CacheLoad(en));nb[bytes+31]^=1;
 memset(nb+24,0,8);writefile(nr,nb,bytes+32);assert(CacheLoad(en)==bitmap&&!memcmp(bitmap,out,bytes)); // old cache accepted
 nb[bytes+32]=0;writefile(nr,nb,bytes+33);assert(!CacheLoad(en));
 writefile(nr,nb,bytes+31);assert(!CacheLoad(en));free(nb);assert(!unlink(nr));
 generation++;memcpy(scratch+32,out,bytes);CacheStore(en,scratch);assert(access(nr,F_OK));generation--;
 printf("normal .v18 snapshot write/reopen, CRC corruption, legacy, truncated and stale rejection passed\n");
 // fresh lease re-open, exact disk accounting.
 close(dcCacheLease);DCCacheStartup();assert(dcCacheReady&&dcCacheBytes==bytes+352);
 for(int i=0;i<31;i++){double t=now();assert(DCCacheLoad(e)==bitmap);warm[i]=now()-t;assert(!memcmp(bitmap,out,bytes));}
 qsort(cold,7,sizeof(double),cmpd);qsort(warm,31,sizeof(double),cmpd);
 printf("%s %ux%u cold NASM median %.3f ms warm actual cache POSIX shim %.3f ms; %zu bytes\n",strrchr(argv[1],'/')+1,g32(e,328),g32(e,332),cold[3],warm[15],bytes+352);
 // Validate exact record and reject wrong metadata/corruption with guard page.
 size_t len=bytes+352,pg=sysconf(_SC_PAGESIZE),rounded=(len+pg-1)&~(pg-1);uint8_t*m=mmap(NULL,rounded+pg,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(m!=MAP_FAILED&&!mprotect(m+rounded,pg,PROT_NONE));uint8_t*b=m+rounded-len;f=fopen(record,"rb");assert(f&&fread(b,1,len,f)==len);fclose(f);assert(DCCacheValidate(e,b,len)==1);
 for(int i=0;i<200;i++){size_t j=(i*4111u+13)%len;b[j]^=1;assert(!DCCacheValidate(e,b,len));b[j]^=1;}
 for(int j=0;j<352;j++)assert(!DCCacheValidate(e,b,j));
 e[32]^=1;assert(!DCCacheValidate(e,b,len));e[32]^=1;u32(e,292,thumbSize-16);assert(!DCCacheValidate(e,b,len));u32(e,292,thumbSize);
 u64(e,24,ft(&st)+1);assert(!DCCacheValidate(e,b,len));u64(e,24,ft(&st));u64(e,16,n+1);assert(!DCCacheValidate(e,b,len));u64(e,16,n);
 uint8_t*extra=malloc(len+1);assert(extra);memcpy(extra,b,len);extra[len]=0;writefile(record,extra,len+1);assert(!DCCacheLoad(e)&&access(record,F_OK)&&dcCacheInvalid==1);free(extra);
 b[len-1]^=1;writefile(record,b,len);assert(!DCCacheLoad(e)&&access(record,F_OK)&&dcCacheInvalid==2);b[len-1]^=1;
 // Stale write must not create final/temp; full reservation cannot exceed cap.
 generation++;memcpy(scratch+32,out,bytes);DCCacheStore(e,scratch,270336);assert(access(record,F_OK));generation--;
 dcCacheBytes=(128u<<20)-1;assert(!DCCacheReserve(2));dcCacheBytes=0;memcpy(scratch+32,out,bytes);DCCacheStore(e,scratch,270336);assert(!access(record,F_OK));
 // Change source mtime: current-metadata check invalidates hit, even if old scan cached.
 struct timespec ts[2]={st.st_atim,st.st_mtim};ts[1].tv_sec++;assert(!utimensat(AT_FDCWD,argv[1],ts,0));assert(!DCCacheLoad(e));
 printf("identity/path/size/mtime/target, CRC mutations (200), truncated headers (352), fresh reopen, stale write, quota, temp cleanup passed\n");
 close(dcCacheLease);munmap(m,rounded+pg);free(src);free(out);free(work);return 0;
}

MS void *VirtualAlloc(void*a,size_t n,unsigned t,unsigned p){(void)a;(void)t;(void)p;return malloc(n);}
MS int VirtualFree(void*p,size_t n,unsigned t){(void)n;(void)t;free(p);return 1;}
