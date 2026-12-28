/* No filesystem calls: explicit Windows completion vs injected error. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define M __attribute__((ms_abi))
typedef uintptr_t U;
extern M void PruneCache(void),DCCacheStartup(void);
char cacheDir[300]="C:\\synthetic-cache\\";
uint32_t cacheIndexComplete,cacheIndexReady,cacheStoreDisabled,cacheIndexCount,dcCacheReady;
uint64_t cacheDiskBytes,dcCacheLease,dcCacheBytes;
char szFmtCachePattern[]="normal",szFmtCachePath[]="path",szFmtCacheLog[]="nlog",szFmtCacheIndex[]="ilog",szCacheStartupIncomplete92[]="normal incomplete",szDCCacheStartupIncomplete92[]="dc incomplete",szDCCacheLease[]="lease",szDCCachePattern[]="dc";
static unsigned kind,scenario,record_index,enumerations,findclose,leaseclose,deletes,logs,err;
static void record(void*p){memset(p,0,592);uint64_t n=kind?4096:100;if(scenario==4)n=record_index?1:UINT64_MAX;uint32_t hi=n>>32,lo=n;memcpy((char*)p+28,&hi,4);memcpy((char*)p+32,&lo,4);snprintf((char*)p+44,260,"%016x.%s",record_index,kind?"jdc":"v18");}
M U GetFileAttributesA(const char*p){if(!strcmp(p,"C:\\synthetic-cache"))return 0x10;return UINT32_MAX;}
M U CreateFileA(const char*p,U flags,U share,U sec,U disp,U opts,U tmpl){assert(kind&&strstr(p,"lease")&&flags==0x40000000&&!share&&!sec&&disp==4&&(opts&0x200000)&&!tmpl);return 17;}
M U GetLastError(void){return err;}
M U FindFirstFileA(const char*p,void*out){assert(strstr(p,kind?"dc":"normal"));enumerations++;record_index=0;if(scenario==1){err=2;return UINT64_MAX;}if(scenario==2){err=5;return UINT64_MAX;}record(out);return 19;}
M U FindNextFileA(U h,void*out){assert(h==19);if(scenario==3){err=5;return 0;}if(scenario==4&&!record_index){record_index=1;record(out);return 1;}err=18;return 0;}
M U FindClose(U h){assert(h==19);findclose++;err=0;return 1;}
M U CloseHandle(U h){assert(h==17);leaseclose++;return 1;}
M U DeleteFileA(const char*p){assert(p);deletes++;return 1;}
M U CacheIndexInsert(uint64_t key,unsigned bytes){(void)key;(void)bytes;cacheIndexCount++;if(scenario==5)cacheIndexComplete=0;return 1;}
M U CacheIndexRemove(uint64_t key){(void)key;abort();}
M U DCCachePath(U key,char*out,U mode){assert(!key&&mode==2);strcpy(out,"normal-temp");return 0;}
M U wsprintfA(char*out,const char*fmt,...){strcpy(out,fmt);return strlen(out);}
M U LogLine(const char*s){assert(s==szCacheStartupIncomplete92||s==szDCCacheStartupIncomplete92);logs++;return 0;}
M U LogFmt4(const char*s,U a,U b,U c,U d){(void)s;(void)a;(void)b;(void)c;(void)d;return 0;}
M U LogFmt5(const char*s,U a,U b,U c,U d,U e){(void)s;(void)a;(void)b;(void)c;(void)d;(void)e;return 0;}
static void reset(unsigned k,unsigned scen){kind=k;scenario=scen;record_index=enumerations=findclose=leaseclose=deletes=logs=err=0;cacheIndexComplete=cacheIndexReady=cacheStoreDisabled=cacheIndexCount=dcCacheReady=0;cacheDiskBytes=dcCacheLease=dcCacheBytes=0;}
int main(void){
 reset(0,0);PruneCache();assert(cacheIndexComplete&&cacheIndexReady&&!cacheStoreDisabled&&cacheDiskBytes==100&&findclose==1&&!logs);
 reset(0,1);PruneCache();assert(cacheIndexComplete&&cacheIndexReady&&!cacheStoreDisabled&&!cacheDiskBytes&&!findclose&&!logs);
 reset(0,2);PruneCache();assert(!cacheIndexComplete&&cacheIndexReady&&cacheStoreDisabled&&!findclose&&!deletes&&logs==1);
 reset(0,3);PruneCache();assert(!cacheIndexComplete&&cacheIndexReady&&cacheStoreDisabled&&findclose==1&&cacheDiskBytes==100&&enumerations==1&&!deletes&&logs==1);
 reset(0,4);PruneCache();assert(!cacheIndexComplete&&cacheIndexReady&&cacheStoreDisabled&&findclose==1&&cacheDiskBytes==UINT64_MAX&&enumerations==1&&!deletes&&logs==1);
 reset(0,5);PruneCache();assert(!cacheIndexComplete&&cacheIndexReady&&!cacheStoreDisabled&&cacheDiskBytes==100&&!logs);
 reset(1,0);DCCacheStartup();assert(dcCacheReady&&dcCacheLease==17&&dcCacheBytes==4096&&findclose==1&&!leaseclose&&!logs);
 reset(1,1);DCCacheStartup();assert(dcCacheReady&&dcCacheLease==17&&!dcCacheBytes&&!findclose&&!leaseclose&&!logs);
 reset(1,2);DCCacheStartup();assert(!dcCacheReady&&!dcCacheLease&&!findclose&&leaseclose==1&&logs==1);
 reset(1,3);DCCacheStartup();assert(!dcCacheReady&&!dcCacheLease&&findclose==1&&leaseclose==1&&logs==1);
 puts("PASS 10 startup scenarios: empty/EOF/access-denied/interrupted/overflow/record_index-full; no unsafe prune/write authorization");return 0;
}
