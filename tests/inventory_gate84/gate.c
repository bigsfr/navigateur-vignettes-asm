/* Integration: actual ScanDir, FindFirstFile→AddFile, actual DecodeThumb and
 * its cache. Only platform calls are simulated; fixture directory is new. */
#define main profile_old_main
#define CreateFileA ProfileCreateFileA
#define VirtualAlloc ProfileVirtualAlloc
#define GetFileAttributesA ProfileGetFileAttributesA
#define CloseHandle ProfileCloseHandle
#define ReadFile ProfileReadFile
#include "../profile/probe.c"
#undef main
#undef CreateFileA
#undef VirtualAlloc
#undef GetFileAttributesA
#undef CloseHandle
#undef ReadFile
#include <dirent.h>
#include <sys/mman.h>
#include <limits.h>
extern MS void ScanDir(char*,int,int);
extern uint8_t*entries;extern uint32_t count,seenCount,dirCount,entryCommitted,scanReparseCount,scanDirErrorCount,scanDepthCount;
#ifdef V83_BASE
static uint32_t scanProbeSkip84,scanProbeUnknown84;
#else
extern uint32_t scanProbeSkip84,scanProbeUnknown84;
extern MS unsigned ScanRasterMagic84(void*,unsigned,uint64_t),ScanObviousHtml84(void*,unsigned),ScanCertainText84(void*,unsigned);
#endif
static uint64_t op,rd,by,cl,info;static uint32_t errors,notices;
static int inside_scan,shortfd=-1,changefd=-1,swapfd=-1,duringfd=-1,duringcalls=0;
static void u32(void*p,unsigned i,uint32_t v){memcpy((char*)p+i,&v,4);}
static void u64(void*p,unsigned i,uint64_t v){memcpy((char*)p+i,&v,8);}
static void unixpath(char*d,const char*s){size_t n=strlen(s);assert(n<1023);for(size_t i=0;i<=n;++i)d[i]=s[i]=='\\'?'/':s[i];}
MS uint32_t GetFileAttributesA(char*s){char p[1024];unixpath(p,s);return ProfileGetFileAttributesA(p);}
static const char*nameonly(const char*p){const char*a=strrchr(p,'/'),*b=strrchr(p,'\\');if(b&&(!a||b>a))a=b;return a?a+1:p;}
static uint32_t fa(struct stat*st){return S_ISLNK(st->st_mode)?0x400:S_ISDIR(st->st_mode)?0x10:0x80;}
static uint8_t*arena;
MS void*VirtualAlloc(void*a,size_t n,unsigned type,unsigned prot){
 if(type==0x2000&&n==(size_t)1048576*384){assert(!a&&!arena);arena=mmap(0,n,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(arena!=MAP_FAILED);return arena;}
 if(type==0x1000&&a&&arena&&(uintptr_t)a>=(uintptr_t)arena&&(uintptr_t)a<(uintptr_t)arena+(size_t)1048576*384){assert(!mprotect(a,n,PROT_READ|PROT_WRITE));return a;}
 return ProfileVirtualAlloc(a,n,type,prot);
}
MS int64_t CreateFileA(char*s,uint32_t flags,uint32_t share,void*sec,uint32_t disp,uint32_t opts,void*tmpl){
 char p[1024];unixpath(p,s);
 if(!inside_scan)return ProfileCreateFileA(p,flags,share,sec,disp,opts,tmpl);
 assert(flags==0x80000000u&&share==7&&disp==3&&opts==0x300000&&!sec&&!tmpl);
 ++op;const char*n=nameonly(p);if(!strncmp(n,"hold-denied",11)){errno=EACCES;return -1;}
 int fd=open(p,O_RDONLY|O_NOFOLLOW);if(fd<0)return -1;
 if(!strncmp(n,"hold-short",10))shortfd=fd;
 if(!strncmp(n,"hold-change",11))changefd=fd;
 if(!strncmp(n,"unsafe-swap",11))swapfd=fd;
 if(!strncmp(n,"hold-during",11)){duringfd=fd;duringcalls=0;}
 return fd;
}
MS int CloseHandle(int64_t f){if(inside_scan){++cl;if(f==shortfd)shortfd=-1;if(f==changefd)changefd=-1;if(f==swapfd)swapfd=-1;if(f==duringfd)duringfd=-1;}return ProfileCloseHandle(f);}
MS int GetFileInformationByHandle(int64_t fd,void*out){
 ++info;struct stat st;if(fstat(fd,&st))return 0;memset(out,0,52);
 u32(out,0,(fd==swapfd)?0x400:fa(&st));u64(out,20,ft(&st)+(fd==changefd||(fd==duringfd&&++duringcalls>1)));u32(out,32,(uint64_t)st.st_size>>32);u32(out,36,st.st_size);
 return 1;
}
MS int ReadFile(int64_t fd,void*p,uint32_t n,uint32_t*got,void*ov){if(inside_scan){++rd;assert(n<=32&&!ov);if(fd==shortfd)n--;by+=n;}return ProfileReadFile(fd,p,n,got,ov);}
MS int PostMessageA(uint64_t a,unsigned b,uint64_t c,uint64_t d){(void)a;(void)b;(void)c;(void)d;notices++;return 1;}
struct found{char dir[1024];DIR*d;};
MS int FindNextFileA(struct found*f,void*out){
 struct dirent*en;while((en=readdir(f->d))){const char*n=en->d_name;
  char p[2048];assert(snprintf(p,sizeof p,"%s/%s",f->dir,n)<(int)sizeof p);
  struct stat st;if(lstat(p,&st))continue;
  memset(out,0,592);uint32_t attrs=fa(&st);if(!strncmp(n,"hold-offline",12))attrs|=0x1000;
  u32(out,0,attrs);u64(out,20,ft(&st));u32(out,28,(uint64_t)st.st_size>>32);u32(out,32,st.st_size);
  assert(strlen(n)<260);strcpy((char*)out+44,n);return 1;
 }errno=18;return 0;
}
MS int FindClose(struct found*f){closedir(f->d);free(f);return 1;}
MS struct found*FindFirstFileA(char*s,void*out){
 struct found*f=calloc(1,sizeof *f);unixpath(f->dir,s);size_t n=strlen(f->dir);assert(n>=2&&f->dir[n-1]=='*');f->dir[n-1]=0;
 f->d=opendir(f->dir);if(!f->d){free(f);return(void*)-1;}
 if(FindNextFileA(f,out))return f;
 FindClose(f);errno=2;return(void*)-1;
}
static struct B*decode(uint8_t*e){p32(e,292,thumbSize);p32(e,296,generation);return TestDecode(e,0);}
#ifndef V83_BASE
static void guard(void){
 long page=sysconf(_SC_PAGESIZE);uint8_t*q=mmap(0,2*page,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(q!=MAP_FAILED);assert(!mprotect(q+page,page,PROT_NONE));
 /* All inputs end precisely before an inaccessible page, no overread. */
 for(unsigned n=0;n<=32;n++){uint8_t*p=q+page-n;for(unsigned k=0;k<256;k++){memset(p,k,n);ScanRasterMagic84(p,n,n);ScanObviousHtml84(p,n);ScanCertainText84(p,n);}
 const char *heads[]={"GIF89a","RIFF","FORM","8BPS","P6 ","BM","gimp","<","JXL ","SAI-CANV","Paint Shop Pro","icns","%!PS","Sfff","DDS ","<!DOCTYPE HTML>","{\"version\":3,\"sources\":[","\\documentclass{","file format : IDRISI","\\usepackage{"};
 for(unsigned k=0;k<sizeof(heads)/sizeof(heads[0]);k++){memset(p,0,n);size_t m=strlen(heads[k]);memcpy(p,heads[k],m<n?m:n);ScanRasterMagic84(p,n,n);ScanObviousHtml84(p,n);ScanCertainText84(p,n);}}
 munmap(q,2*page);
}
#endif
int main(int argc,char**argv){
 assert(argc>=3);char*root=argv[1];int bench=!strcmp(argv[2],"bench");int norecurse=!strcmp(argv[2],"flat");int reps=bench?7:1;
#ifndef V83_BASE
 guard();
#endif
 qpcFreq=1000000000;thumbSize=160;hLog=0;BuildExtHash();cacheReady=dcCacheReady=0;
 for(int k=0;k<reps;k++){generation=scanGen=1+k;count=seenCount=dirCount=scanReparseCount=scanProbeSkip84=scanProbeUnknown84=op=rd=by=cl=info=notices=0;
  inside_scan=1;uint64_t start=ns();ScanDir(root,!norecurse,0);double elapsed=(ns()-start)/1e6;inside_scan=0;
  printf("STAT entries=%u seen=%u dirs=%u missing=%u unknown=%u reparse=%u open=%llu read=%llu bytes=%llu close=%llu meta=%llu ms=%.3f\n",count,seenCount,dirCount,scanProbeSkip84,scanProbeUnknown84,scanReparseCount,(unsigned long long)op,(unsigned long long)rd,(unsigned long long)by,(unsigned long long)cl,(unsigned long long)info,elapsed);
 }
 if(bench)return 0;
 for(unsigned i=0;i<count;i++){uint8_t*e=entries+384ul*i;const char*n=nameonly((char*)e+32);
   printf("ENTRY %s route=%c\n",n,g32(e,4));
#ifndef V83_BASE
   if(!strncmp(n,"ok-",3)){
    /* Decoder accepts the exact route stored by ScanDir, not a reconstruction. */
    struct B*b=decode(e);if(!b){fprintf(stderr,"DecodeThumb refused %s diag=%u/%u\n",n,g32(e,348),g32(e,368));return 2;}
    printf("PIX %s %ux%u source=%ux%u\n",n,b->w,b->h,g32(e,320),g32(e,324));assert(b->w==b->h&&b->w>0&&b->w<=160&&g32(e,320)==8&&g32(e,324)==8);for(unsigned p=0;p<b->w*b->h;++p)for(unsigned j=0;j<3;j++)if(b->p[p*4+j]!=(!strncmp(n,"ok-color-",9)?(p%b->w<b->w/2?(j==2?203:43):(j==0?167:19)):128)){fprintf(stderr,"pixel mismatch %s %u %u: %u\n",n,p,j,b->p[p*4+j]);return 3;}
    assert(DeleteObject(b));
   }
#endif
 }
 assert(!errors&&!bitmaps);return 0;
}
