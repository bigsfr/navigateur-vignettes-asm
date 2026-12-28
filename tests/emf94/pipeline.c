/* Production NASM thumbnail pipeline with instrumented GDI shim.
 * This is NOT a native Windows/GDI test. Optional local Inkscape raster oracle.
 */
#define main profile_test_main
#include "../profile/probe.c"
#undef main
#include <sys/wait.h>
struct Meta{unsigned n;uint8_t data[];};
struct DC{struct B *b;};
static unsigned meta_live,dc_live,meta_calls,play_calls,failstage;
MS void*SetEnhMetaFileBits(unsigned n,const uint8_t*p){
 meta_calls++;
 if(failstage==1)return 0;
 assert(n>=88&&n<=2097152&&g32((void*)p,0)==1&&g32((void*)p,48)==n);
 unsigned off=0,count=0;
 while(off<n){assert(n-off>=8);unsigned t=g32((void*)(p+off),0),l=g32((void*)(p+off),4);assert(l>=8&&!(l&3)&&l<=n-off&&t!=70);if(t==82){assert(l==332);for(unsigned j=104;j<332;j++)assert(!p[off+j]);}off+=l;count++;}
 assert(count==g32((void*)p,52));
 struct Meta*m=malloc(sizeof *m+n);assert(m);m->n=n;memcpy(m->data,p,n);meta_live++;return m;
}
MS int DeleteEnhMetaFile(struct Meta*m){assert(m&&meta_live);free(m);meta_live--;return 1;}
MS void*CreateCompatibleDC(void*a){assert(!a);if(failstage==2)return 0;struct DC*d=calloc(1,sizeof *d);assert(d);dc_live++;return d;}
MS int DeleteDC(struct DC*d){assert(d&&dc_live);free(d);dc_live--;return 1;}
MS void*CreateDIBSection(struct DC*d,const uint8_t*hdr,unsigned use,void**bits,void*section,unsigned offset){
 assert(d&&use==0&&!section&&!offset);assert(g32((void*)hdr,0)==40&&g32((void*)hdr,12)==0x00200001&&g32((void*)hdr,16)==0);
 int w=g32((void*)hdr,4),h=-(int32_t)g32((void*)hdr,8);assert(w>0&&w<=1024&&h>0&&h<=1024);
 if(failstage==3)return 0;
 struct B*b=malloc(sizeof *b+(size_t)w*h*4);assert(b);b->w=w;b->h=h;memset(b->p,0xcc,(size_t)w*h*4);bitmaps++;*bits=b->p;return b;
}
MS void*SelectObject(struct DC*d,struct B*b){
 assert(d&&b);if(b!=(void*)1&&failstage==4)return (void*)-1;void*old=d->b?d->b:(void*)1;d->b=b==(void*)1?NULL:b;return old;
}
MS int PlayEnhMetaFile(struct DC*d,struct Meta*m,const int32_t*r){
 assert(d&&d->b&&m&&r[0]==0&&r[1]==0&&r[2]==(int)d->b->w&&r[3]==(int)d->b->h);play_calls++;
 if(failstage==5)return 0;
 size_t n=(size_t)d->b->w*d->b->h*4;
 for(size_t i=0;i<n;i++)assert(d->b->p[i]==255); // white canvas before playback
 const char*script=getenv("EMF94_ORACLE");
 if(script){
    char dir[]="/tmp/emf94-oracle-XXXXXX";assert(mkdtemp(dir));char a[128],b[128],w[24],h[24];snprintf(a,sizeof a,"%s/frame.emf",dir);snprintf(b,sizeof b,"%s/frame.raw",dir);snprintf(w,sizeof w,"%u",d->b->w);snprintf(h,sizeof h,"%u",d->b->h);
    FILE*f=fopen(a,"wb");assert(f&&fwrite(m->data,1,m->n,f)==m->n&&!fclose(f));
    pid_t pid=fork();assert(pid>=0);if(!pid){execlp("python3","python3",script,a,b,w,h,(char*)0);_exit(127);}int status;assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    f=fopen(b,"rb");assert(f&&fread(d->b->p,1,n,f)==n&&fgetc(f)==EOF&&!fclose(f));assert(!unlink(a)&&!unlink(b)&&!rmdir(dir));
 }else{
    // Deterministic API mock, not a visual oracle; deliberately zero alpha
    // to prove NASM normalizes it after GDI writes pixels.
    uint32_t v=2166136261u;for(unsigned i=0;i<m->n;i++)v=(v^m->data[i])*16777619u;
    for(size_t i=0;i<n;i+=4){d->b->p[i]=v+(unsigned)(i>>2);d->b->p[i+1]=v>>8;d->b->p[i+2]=v>>16;d->b->p[i+3]=0;}
 }
 return 1;
}
MS int GdiFlush(void){return failstage!=6;}
int main(int argc,char**argv){
 setvbuf(stdout,NULL,_IONBF,0);assert(argc>=4);const char*mode=argv[1];generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=1;
 snprintf(cacheDir,300,"%s/",argv[2]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
 const char*fs=getenv("EMF94_FAIL");failstage=fs?atoi(fs):0;
 for(int j=3;j<argc;j++){
   uint8_t e[384]={0};struct stat st;assert(!stat(argv[j],&st));assert(strlen(argv[j])<260);
   strcpy((char*)e+32,argv[j]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(argv[j]));
   unsigned mc=meta_calls,pc=play_calls;struct B*b=TestDecode(e,(j-3)&3);
   int legacy=!strcmp(mode,"legacy");
   if(strcmp(mode,"valid")&&!legacy){
     assert(!b&&!meta_live&&!dc_live&&!bitmaps);
     if(!strcmp(mode,"reject"))assert(meta_calls==mc&&play_calls==pc);
     else assert(failstage&&meta_calls==mc+1);
     printf("refused route=%u reason=%u detail=%u meta_calls=%u\n",g32(e,4),g32(e,348),g32(e,368),meta_calls-mc);continue;
   }
   assert(b&&g32(e,320)>0&&g32(e,324)>0&&meta_calls==mc+!legacy&&play_calls==pc+!legacy&&(legacy?g32(e,336)!=0:g32(e,336)=='V')&&!meta_live&&!dc_live&&bitmaps==1);
   size_t n=(size_t)b->w*b->h*4;uint8_t*save=malloc(n);assert(save);memcpy(save,b->p,n);unsigned w=b->w,h=b->h,ink=0;uint64_t digest=14695981039346656037ull;
   for(size_t i=0;i<n;i+=4){if(!legacy)assert(b->p[i+3]==255);ink+=b->p[i]!=255||b->p[i+1]!=255||b->p[i+2]!=255;for(int z=0;z<4;z++)digest=(digest^b->p[i+z])*1099511628211ull;}
   unsigned sw=g32(e,320),sh=g32(e,324);TestStore(e);DeleteObject(b);assert(!bitmaps);
   b=TestDecode(e,(j-3)&3);assert(b&&g32(e,336)=='C'&&meta_calls==mc+!legacy&&play_calls==pc+!legacy&&b->w==w&&b->h==h&&!memcmp(b->p,save,n));DeleteObject(b);free(save);assert(!bitmaps&&!meta_live&&!dc_live);
   printf("accepted src=%ux%u thumb=%ux%u pixels_nonwhite=%u digest=%016llx, warm exact, no GDI reentry\n",sw,sh,w,h,ink,(unsigned long long)digest);
 }
 assert(!bitmaps&&!meta_live&&!dc_live);return 0;
}
