/* Benchmark the exact NASM DecodeThumb path using the existing POSIX Win32
 * ABI probe. No change to the executable. Timings are not Windows/GDI timings. */
#define main unused_probe_main
#define ReadFile ProbeReadFile
#include "../profile/probe.c"
#undef ReadFile
#undef main

static uint64_t read_ns,read_bytes,read_calls;
MS int ReadFile(int64_t fd,void*p,uint32_t n,uint32_t*got,void*ov){
    uint64_t t=ns();int ok=ProbeReadFile(fd,p,n,got,ov);
    read_ns+=ns()-t;read_calls++;if(ok)read_bytes+=*got;return ok;
}
static uint64_t thread_ns(void){
    struct timespec t;assert(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)==0);
    return t.tv_sec*1000000000ull+t.tv_nsec;
}
static void warm_os(char *path){
    char buf[65536];int fd=open(path,O_RDONLY|O_NOFOLLOW);assert(fd>=0);
    ssize_t n;while((n=read(fd,buf,sizeof buf))>0);assert(n==0);
    assert(close(fd)==0);
}
static uint64_t digest_pixels(struct B*b){
    if(!b)return 0;
    uint64_t d=14695981039346656037ull;
    for(size_t i=0;i<(size_t)b->w*b->h*4;i++)d=(d^b->p[i])*1099511628211ull;
    return d;
}
int main(int argc,char**argv){
    setvbuf(stdout,NULL,_IONBF,0);assert(argc>=5&&(argc-2)%3==0);
    generation=scanGen=1;qpcFreq=1000000000;hLog=0;setenv("NAV_PROFILE","1",1);
    assert(strlen(argv[1])<sizeof(char[300])-2);
    snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;
    BuildExtHash();ProfileInit();assert(profileEnabled);
    puts("sample,name,rep,target,pass,route,ok,srcw,srch,outw,outh,bytes,wall_ns,cpu_ns,profile_us,lookup_us,read_us,decode_residual_us,resize_us,gdi_shim_us,enqueue_us,sys_read_ns,sys_read_bytes,sys_read_calls,store_ns,reason,detail,digest");
    for(int j=2;j<argc;j+=3){
        unsigned rep=atoi(argv[j]),target=atoi(argv[j+1]);char*path=argv[j+2];
        assert(target>=32&&target<=256);thumbSize=target;warm_os(path);
        char *name=strrchr(path,'/');name=name?name+1:path;
        struct stat st;assert(!stat(path,&st)&&strlen(path)<260);
        uint8_t *saved=NULL;size_t savedlen=0;unsigned sw=0,sh=0,ow=0,oh=0;
        for(unsigned pass=0;pass<2;pass++){
            uint8_t e[384]={0};
            strcpy((char*)e+32,path);p64(e,16,st.st_size);p64(e,24,ft(&st));
            p32(e,292,target);p32(e,296,generation);p32(e,4,TestRoute(path));
            ProfileReset();read_ns=read_bytes=read_calls=0;
            uint64_t c0=thread_ns(),t0=ns();struct B*b=TestDecode(e,0);
            uint64_t elapsed=ns()-t0,cpu=thread_ns()-c0;
            unsigned route=g32(e,336);
            uint64_t *row=profileStats+((unsigned)ProfileFormat(e)*2+(route=='C'||route=='D'))*32;
            assert(row[0]==1&&row[1]==(b?0:1));
            uint64_t timings[9];memcpy(timings,row,sizeof timings);
            uint64_t rr=read_ns,rb=read_bytes,rc=read_calls,store=0,digest=digest_pixels(b);
            if(!pass&&b){
                assert(route!='C'&&route!='D');
                sw=g32(e,320);sh=g32(e,324);ow=b->w;oh=b->h;
                savedlen=(size_t)b->w*b->h*4;saved=malloc(savedlen);assert(saved);
                memcpy(saved,b->p,savedlen);
                t0=ns();TestStore(e);store=ns()-t0;
            }
            if(pass){
                if(!b||!(route=='C'||route=='D')||b->w!=ow||b->h!=oh||
                   memcmp(saved,b->p,savedlen)){
                    fprintf(stderr,"cache mismatch/non-hit %s route=%u\n",path,route);abort();
                }
            }
            printf("sample,%s,%u,%u,%s,%u,%u,%u,%u,%u,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u,%u,%016llx\n",
                name,rep,target,pass?"hit":"miss",route,b!=NULL,
                pass?sw:g32(e,320),pass?sh:g32(e,324),b?b->w:0,b?b->h:0,
                (unsigned long long)st.st_size,(unsigned long long)elapsed,(unsigned long long)cpu,
                (unsigned long long)timings[2],(unsigned long long)timings[3],
                (unsigned long long)timings[4],(unsigned long long)timings[5],
                (unsigned long long)timings[6],(unsigned long long)timings[7],
                (unsigned long long)timings[8],(unsigned long long)rr,
                (unsigned long long)rb,(unsigned long long)rc,(unsigned long long)store,
                g32(e,348),g32(e,368),(unsigned long long)digest);
            if(!b){assert(!pass);break;}
            DeleteObject(b);
        }
        free(saved);
    }
    assert(!bitmaps);return 0;
}
