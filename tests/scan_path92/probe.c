/* Actual ScanDir/AddFile with immutable synthetic directory metadata; no I/O. */
#define main profile_old_main
#define VirtualAlloc ProfileVirtualAlloc
#define GetFileAttributesA ProfileGetFileAttributesA
#define lstrlenA ProfileLstrlenA
#define lstrcpynA ProfileLstrcpynA
#define GetLastError ProfileGetLastError
#include "../profile/probe.c"
#undef main
#undef VirtualAlloc
#undef GetFileAttributesA
#undef lstrlenA
#undef lstrcpynA
#undef GetLastError
#include <sys/mman.h>
typedef uintptr_t U;
extern MS void ScanDir(char*,int,int);
extern uint8_t*entries;extern uint32_t count,seenCount,dirCount,entryCommitted,scanReparseCount,scanDirErrorCount,scanDepthCount,longPathCount,scanUnicodeCount,scanProbeSkip84,scanProbeUnknown84;
static uint8_t*arena;static unsigned nlen,ncopy,posts,err,mode;static unsigned ids[2],live[2];
MS void*VirtualAlloc(void*a,size_t n,unsigned type,unsigned prot){
 if(type==0x2000&&n==(size_t)1048576*384){assert(!a&&!arena);arena=mmap(0,n,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(arena!=MAP_FAILED);return arena;}
 if(type==0x1000&&a&&arena&&(uintptr_t)a>=(uintptr_t)arena&&(uintptr_t)a<(uintptr_t)arena+(size_t)1048576*384){assert(!mprotect(a,n,PROT_READ|PROT_WRITE));return a;}
 return ProfileVirtualAlloc(a,n,type,prot);
}
MS unsigned GetFileAttributesA(const char*p){assert(!strcmp(p,"C:\\Fixture")||!strcmp(p,"C:\\Fixture\\")||!strcmp(p,"C:\\Fixture\\sub"));return 0x10;}
MS unsigned GetLastError(void){return err;}
MS int lstrlenA(const char*p){nlen++;return ProfileLstrlenA(p);}
MS char*lstrcpynA(char*d,const char*s,int n){ncopy++;return ProfileLstrcpynA(d,s,n);}
MS int PostMessageA(uint64_t a,unsigned b,uint64_t c,uint64_t d){(void)a;(void)b;(void)c;(void)d;posts++;return 1;}
static void record(void*out,const char*name,const char*alt,unsigned attr,unsigned i){memset(out,0,592);p32(out,0,attr);p64(out,20,0x1122334400000000ull+i);p32(out,32,100+i);assert(strlen(name)<260);strcpy((char*)out+44,name);if(alt)strcpy((char*)out+304,alt);}
MS int FindNextFileA(U h,void*out){unsigned k=(unsigned)h-1;assert(k<2&&live[k]);unsigned i=ids[k]++;
 if(mode==0){if(k==0){switch(i){case 0:record(out,".",0,16,i);return 1;case 1:record(out,"..",0,16,i);return 1;case 2:record(out,"a.JpG",0,128,i);return 1;case 3:record(out,"file?name.PNG","SHORT~1.PNG",128,i);return 1;case 4:record(out,"no?alt.jpg",0,128,i);return 1;case 5:record(out,"sub",0,16,i);return 1;case 6:record(out,"reparse.png",0,0x480,i);return 1;case 7:record(out,"link-dir",0,0x410,i);return 1;case 8:record(out,"readme.txt",0,128,i);return 1;case 9:{char n[260];memset(n,'x',sizeof n);memcpy(n+254,".jpg",5);record(out,n,0,128,i);return 1;}case 10:record(out,"final.png",0,128,i);return 1;default:break;}}else{if(i==0){record(out,"nested.bmp",0,128,100+i);return 1;}if(i==1){record(out,"nested.txt",0,128,100+i);return 1;}}}
 else if(mode==1){assert(k==0);if(i<40000){char n[220];unsigned len=12+(i*31)%177;snprintf(n,sizeof n,"%06u_",i);memset(n+7,'a'+i%26,len-7);strcpy(n+len,i%3==0?".jpg":i%3==1?".PNG":".txt");record(out,n,0,128,i);return 1;}}
 else if(mode==2){assert(k==0);if(i==0){record(out,"bad?name.png",0,128,i);memset((char*)out+304,'X',14);return 1;}if(i==1){memset(out,0,592);p32(out,0,128);memset((char*)out+44,'X',260);return 1;}}
 err=18;return 0;
}
MS U FindFirstFileA(const char*p,void*out){unsigned k=0;if(!strcmp(p,"C:\\Fixture\\sub\\*"))k=1;else assert(!strcmp(p,"C:\\Fixture\\*"));assert(!live[k]);ids[k]=0;live[k]=1;if(FindNextFileA(k+1,out))return k+1;live[k]=0;err=2;return UINT64_MAX;}
MS int FindClose(U h){unsigned k=(unsigned)h-1;assert(k<2&&live[k]);live[k]=0;return 1;}
static uint64_t digest(void){uint64_t x=14695981039346656037ull;for(size_t i=0;i<(size_t)count*384;i++)x=(x^entries[i])*1099511628211ull;return x;}
static void reset(unsigned m){mode=m;generation++;scanGen=generation;count=seenCount=dirCount=scanReparseCount=scanDirErrorCount=scanDepthCount=longPathCount=scanUnicodeCount=scanProbeSkip84=scanProbeUnknown84=0;nlen=ncopy=posts=0;assert(!live[0]&&!live[1]);}
static void entrycheck(unsigned i,const char*path,unsigned size,uint64_t time){const uint8_t*e=entries+i*384;assert(!strcmp((char*)e+32,path));uint64_t s,t;memcpy(&s,e+16,8);memcpy(&t,e+24,8);assert(s==size&&t==time&&g32((void*)e,4));}
int main(int argc,char**argv){setvbuf(stdout,NULL,_IONBF,0);qpcFreq=1000000000;thumbSize=160;hLog=0;BuildExtHash();cacheReady=dcCacheReady=0;
 for(int slash=0;slash<2;slash++){reset(0);ScanDir(slash?"C:\\Fixture\\":"C:\\Fixture",1,0);assert(count==4&&seenCount==6&&dirCount==1&&scanReparseCount==2&&scanUnicodeCount==1&&longPathCount==1&&!scanDirErrorCount&&!scanProbeSkip84&&!scanProbeUnknown84);entrycheck(0,"C:\\Fixture\\a.JpG",102,0x1122334400000002ull);entrycheck(1,"C:\\Fixture\\SHORT~1.PNG",103,0x1122334400000003ull);entrycheck(2,"C:\\Fixture\\sub\\nested.bmp",200,0x1122334400000064ull);entrycheck(3,"C:\\Fixture\\final.png",110,0x112233440000000aull);printf("PATH %d %u %u %u %u %u %016llx calls %u %u\n",slash,count,seenCount,dirCount,scanUnicodeCount,longPathCount,(unsigned long long)digest(),nlen,ncopy);}
 if(argc>1&&!strcmp(argv[1],"candidate")){reset(2);ScanDir("C:\\Fixture",0,0);assert(!count&&longPathCount==2&&!scanDirErrorCount);puts("unterminated 260-byte name and 14-byte alternate rejected without traversal");}
 for(int i=0;i<8;i++){reset(1);double a=cpu_ms();ScanDir("C:\\Fixture",0,0);double elapsed=cpu_ms()-a;assert(count==26667&&seenCount==40000&&!scanDirErrorCount&&!scanReparseCount&&!longPathCount&&!scanUnicodeCount);printf("BENCH %.6f %u %u %016llx calls %u %u\n",elapsed,count,seenCount,(unsigned long long)digest(),nlen,ncopy);}
 return 0;
}
