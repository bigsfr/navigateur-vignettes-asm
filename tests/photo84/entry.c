/* Run production DecodeThumb with Win32 ABI shims; same thread, deterministic
 * common DC pool. This is a contract test, not a Windows GDI measurement. */
#define main original_profile_main
#define GetDC RawGetDC
#define ReleaseDC RawReleaseDC
#define CreateCompatibleBitmap RawCreateCompatibleBitmap
#define SetDIBits RawSetDIBits
#include "../profile/probe.c"
#undef main
#undef GetDC
#undef ReleaseDC
#undef CreateCompatibleBitmap
#undef SetDIBits

static unsigned char handles[128];
static unsigned taken,released,wrong;
static const char *fault;
static unsigned limit=128;
MS void*GetDC(void*hwnd){
    assert(hwnd==NULL);
    if(!strcmp(fault,"getdc"))return NULL;
    for(unsigned i=0;i<limit;i++)if(!handles[i]){
        handles[i]=1; taken++; return handles+i;
    }
    return NULL;
}
MS int ReleaseDC(void*hwnd,void*hdc){
    for(unsigned i=0;i<limit;i++)if(hwnd==NULL&&hdc==handles+i&&handles[i]){
        handles[i]=0; released++; return 1;
    }
    wrong++;return 0;
}
MS struct B*CreateCompatibleBitmap(void*hdc,unsigned w,unsigned h){
    if(!strcmp(fault,"bitmap"))return NULL;
    return RawCreateCompatibleBitmap(hdc,w,h);
}
MS int SetDIBits(void*dc,struct B*b,unsigned start,unsigned h,void*pix,void*hdr,unsigned use){
    if(!strcmp(fault,"upload"))return 0;
    int rows=RawSetDIBits(dc,b,start,h,pix,hdr,use);
    return !strcmp(fault,"short")?rows-1:rows;
}
static uint64_t digest(const struct B*b){
    if(!b)return 0;uint64_t d=14695981039346656037ull;
    for(size_t i=0;i<(size_t)b->w*b->h*4;i++)d=(d^b->p[i])*1099511628211ull;
    return d;
}
int main(int argc,char**argv){
    assert(argc>=6);fault=argv[2];limit=!strcmp(fault,"pressure")?4:128;
    unsigned reps=atoi(argv[3]),target=atoi(argv[4]);assert(reps&&target>=32&&target<=256);
    generation=scanGen=1;qpcFreq=1000000000;thumbSize=target;hLog=0;
    setenv("NAV_PROFILE","1",1);assert(strlen(argv[1])<298);
    snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;
    BuildExtHash();ProfileInit();assert(profileEnabled);setvbuf(stdout,NULL,_IONBF,0);
    puts("name,rep,pass,route,ok,w,h,srcw,srch,reason,detail,diag0,diag1,bytes,ns,digest,acquired,released,invalid_release,live_bitmaps");
    for(unsigned r=0;r<reps;r++)for(int j=5;j<argc;j++){
        char*path=argv[j],*name=strrchr(path,'/');name=name?name+1:path;
        struct stat st;assert(!stat(path,&st)&&strlen(path)<259);
        for(unsigned pass=0;pass<2;pass++){
            uint8_t e[384]={0};
            strcpy((char*)e+32,path);p64(e,16,st.st_size);p64(e,24,ft(&st));
            p32(e,292,target);p32(e,296,generation);p32(e,4,TestRoute(path));
            uint64_t start=ns();struct B*b=TestDecode(e,0);uint64_t dt=ns()-start;
            unsigned w=0,h=0;uint64_t hash=digest(b);int ok=b!=NULL;
            if(b){
                w=b->w;h=b->h;
                if(!pass){
                    char*p=getenv("PHOTO84_DUMP");if(p){char out[1024];snprintf(out,sizeof out,"%s/%s-%u-%u.bgra",p,name,w,h);FILE*f=fopen(out,"wb");assert(f&&fwrite(b->p,4,w*h,f)==w*h);fclose(f);}
                    if(strcmp(fault,"pressure"))TestStore(e);
                }
                DeleteObject(b);
            }
            printf("%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%zu,%llu,%016llx,%u,%u,%u,%u\n",
                  name,r,pass,g32(e,336),ok,w,h,g32(e,356),g32(e,360),g32(e,348),g32(e,368),g32(e,372),g32(e,376),
                  (size_t)st.st_size,(unsigned long long)dt,(unsigned long long)hash,taken,released,wrong,bitmaps);
            if(!ok||!strcmp(fault,"pressure"))break;
        }
    }
    assert(bitmaps==0);return 0;
}
