/* All OS interactions in this binary are test doubles, never filesystem calls. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define MS __attribute__((ms_abi))
typedef uintptr_t U;
extern U MS TreeInsert(U,const char*,const char*), MS TreeDummy(U);
extern U MS WndProc(U,U,U,void*);
extern void MS PruneCache(void);
extern U probe_rdi(unsigned), hwndTree,cacheDiskBytes;
extern int lastVoyantState;
static U inserted, owned, allocs, frees, reject, noalloc, defaults, invalidations;
U MS GetProcessHeap(void){return 1;}
U MS lstrlenA(const char*s){return strlen(s);}
U MS lstrcpyA(char*d,const char*s){return (U)strcpy(d,s);}
U MS HeapAlloc(U heap,U flags,U size){
    assert(heap==1 && flags==8); if(noalloc)return 0;
    assert(!owned); owned=(U)calloc(1,size);assert(owned);allocs++;return owned;
}
U MS HeapFree(U heap,U flags,U ptr){
    assert(heap==1 && flags==0 && ptr && ptr==owned);
    free((void*)ptr);owned=0;frees++;return 1;
}
static U readu(const void*p,size_t off){U n;memcpy(&n,(const char*)p+off,sizeof n);return n;}
static void put(void*p,size_t off,U n){memcpy((char*)p+off,&n,sizeof n);}
U MS SendMessageA(U hwnd,U msg,U w,void*p){
    assert(hwnd==hwndTree && msg==0x1100 && !w);
    inserted=readu(p,64); return reject?0:42;
}
U MS DefWindowProcA(U hwnd,U msg,U w,void*p){(void)hwnd;(void)msg;(void)w;(void)p;defaults++;return 3;}
U MS GetClientRect(U hwnd,int*r){(void)hwnd;r[0]=r[1]=0;r[2]=640;r[3]=480;return 1;}
U MS InvalidateRect(U hwnd,void*r,U erase){(void)hwnd;(void)r;(void)erase;invalidations++;return 1;}
static void deleted(U from,U payload){
    unsigned char nm[160]={0};
    put(nm,0,from); int32_t code=-409; memcpy(nm+16,&code,4);
    put(nm,80,payload); put(nm,136,12345); /* old, never itemNew */
    WndProc(1,0x4e,0,nm);
}
static const char*names[]={"notes.v18","0000000000000000.v18","0123456789ABCDEF.v18"};
static int pass,cur,large,removed,indexed,unindexed;
static U reported_count,reported_removed;
static void entry(void*p){
    unsigned size=(cur==0?800:large?300:2)*1024u*1024u;
    memset(p,0,320);memcpy((char*)p+32,&size,4);strcpy((char*)p+44,names[cur]);
}
U MS FindFirstFileA(void*pattern,void*p){(void)pattern;cur=0;pass++;entry(p);return 1;}
U MS FindNextFileA(U h,void*p){assert(h==1);if(++cur==3)return 0;entry(p);return 1;}
U MS FindClose(U h){assert(h==1);return 1;}
U MS GetLastError(void){return 18;}
U MS wsprintfA(char*out,const char*fmt,void*dir,const char*name){
    (void)fmt;(void)dir;
    if(pass==2)strcpy(out,name); else *out=0;
    return 1;
}
U MS CacheIndexInsert(U key,unsigned bytes){assert(key==0 || key==UINT64_C(0x0123456789abcdef));assert(bytes==(large?300u:2u)*1024u*1024u);indexed++;return 1;}
U MS DeleteFileA(const char*path){assert(!strcmp(path,names[1]));removed++;return 1;}
U MS CacheIndexRemove(U key){assert(key==0);unindexed++;return 1;}
U MS LogFmt5(void*fmt,void*dir,U count,U mib,U del){
    (void)fmt;(void)dir;(void)mib;reported_count=count;reported_removed=del;return 0;
}
int main(void){
    hwndTree=99;
    noalloc=1;assert(!TreeInsert(1,"a","/a")&&!allocs&&!frees);noalloc=0;
    reject=1;assert(!TreeInsert(1,"a","/a")&&allocs==1&&frees==1);
    reject=0;assert(TreeInsert(1,"a","/a")==42&&inserted==owned);
    assert(!strcmp((char*)owned,"/a"));
    deleted(100,owned);assert(defaults==1&&frees==1);
    deleted(99,owned);assert(frees==2&&!owned);
    assert(TreeDummy(1)==42 && !inserted);deleted(99,0);assert(frees==2);
    puts("PASS tree: allocation failure, rejected insertion, ownership transfer, sender, deletion, dummy");
    lastVoyantState=-1;
    assert(probe_rdi(0x113)==0x76543210 && invalidations==1);
    assert(probe_rdi(0x0f)==0x76543210);
    puts("PASS WndProc: timer invalidation and paint preserve RDI");
    PruneCache();assert(pass==1 && indexed==2 && !removed && cacheDiskBytes==4u*1024*1024);
    assert(reported_count==2 && !reported_removed);
    large=1;pass=0;indexed=0;
    PruneCache();assert(pass==2&&indexed==2&&removed==1&&unindexed==1);
    assert(cacheDiskBytes==300u*1024*1024 && reported_count==2 && reported_removed==1);
    puts("PASS cache: foreign names excluded from totals and pruning; valid zero key removed");
}
