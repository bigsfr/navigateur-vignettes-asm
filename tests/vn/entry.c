#define main profile_main
#include "../profile/probe.c"
#undef main
extern MS unsigned char *ScratchBuf(void*);
static unsigned char expected(unsigned char c,unsigned a,unsigned x,unsigned y){
 unsigned bg=176+48*((x/8^y/8)&1);return (c*a+bg*(255-a)+127)/255;
}
extern MS int SelectWorkers(unsigned,const char*,unsigned), CpuCheck(void);
static struct job {unsigned id;char *path;} jobs[12];
static pthread_barrier_t syncstart;
static void *parallel(void *a){
 struct job *j=a;struct stat st;assert(!stat(j->path,&st));uint8_t e[384]={0};
 strcpy((char*)e+32,j->path);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,160);p32(e,296,generation);p32(e,4,TestRoute(j->path));
 char want[512];snprintf(want,sizeof want,"%s.bgra",j->path);FILE*f=fopen(want,"rb");assert(f);size_t n=160*160*4;unsigned char*ref=malloc(n);assert(fread(ref,1,n,f)==n);fclose(f);
 pthread_barrier_wait(&syncstart);
 for(int k=0;k<8;k++){struct B*b=TestDecode(e,j->id);assert(b&&b->w==160&&b->h==160);assert(!memcmp(ref,ScratchBuf(e)+32,n));DeleteObject(b);}
 free(ref);return NULL;
}
static void bench(int argc,char **argv){
 assert(CpuCheck()==1);
 const char*values[]={"","4","6","8","10","12","1","0","2","04","24","40","12x","99999","-4","a"};
 for(unsigned n=0;n<65;n++) for(unsigned k=0;k<sizeof(values)/sizeof(*values);k++){
  unsigned w=k>=1&&k<=5?atoi(values[k]):4,logical=n?n:1;assert(SelectWorkers(n,values[k],strlen(values[k]))==(int)(w<logical?w:logical));}
 thumbSize=160;cacheReady=dcCacheReady=0;hLog=0;assert(argc>=15);
 for(unsigned w=4;w<=12;w+=2){pthread_t t[12];pthread_barrier_init(&syncstart,NULL,w);
  uint64_t before=ns();for(unsigned i=0;i<w;i++){jobs[i]=(struct job){i,argv[2+(i*3)%(argc-2)]};assert(!pthread_create(t+i,NULL,parallel,jobs+i));}
  for(unsigned i=0;i<w;i++)assert(!pthread_join(t[i],NULL));pthread_barrier_destroy(&syncstart);assert(!bitmaps);
  printf("PASS %u concurrent lanes, %u DecodeThumb calls exact BGRA, %.1f ms (cloud, not native Windows)\n",w,w*8,(ns()-before)/1e6);}
}
int main(int argc,char**argv){
 assert(argc>=3);generation=scanGen=1;qpcFreq=1000000000;hLog=1;
 snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
 unsigned cases=0;
 for(unsigned ti=0;ti<3;ti++){thumbSize=(unsigned[]){64,160,256}[ti];
 for(int j=2;j<argc;j++){uint8_t e[384]={0};struct stat st;assert(!stat(argv[j],&st));
 strcpy((char*)e+32,argv[j]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);
 unsigned route=TestRoute(argv[j]);assert(route=='S');p32(e,4,route);
 unsigned lane=(cases%12);struct B*b=TestDecode(e,lane);if(!b){fprintf(stderr,"refusal %s reason=%u detail=%u\n",argv[j],g32(e,348),g32(e,368));abort();}
 unsigned n=b->w*b->h*4;unsigned char*raw=ScratchBuf(e)+32;
 assert(g32(e,300)==1&&g32(e,336)=='v');
 for(unsigned y=0;y<b->h;y++)for(unsigned x=0;x<b->w;x++) {
  unsigned i=4*(y*b->w+x);for(unsigned c=0;c<3;c++)assert(b->p[i+c]==expected(raw[i+c],raw[i+3],x,y));assert(b->p[i+3]==255);
 }
 if(thumbSize==160&&b->w==160&&b->h==160){
  char path[512];snprintf(path,sizeof path,"%s.bgra",argv[j]);FILE*f=fopen(path,"rb");assert(f);unsigned char*ref=malloc(n);assert(fread(ref,1,n,f)==n);fclose(f);assert(!memcmp(ref,raw,n));free(ref);
 }
 unsigned char*save=malloc(n),*r=malloc(n);memcpy(save,b->p,n);memcpy(r,raw,n);TestStore(e);DeleteObject(b);
 p32(e,300,0);b=TestDecode(e,lane);assert(b&&g32(e,336)=='C'&&g32(e,300)==1&&!memcmp(save,b->p,n)&&!memcmp(r,ScratchBuf(e)+32,n));DeleteObject(b);free(save);free(r);cases++;
 }}
 printf("%u actual DecodeThumb cold/warm, route+alpha+checker exact; 160px oracle full BGRA exact\n",cases);
 bench(argc,argv);return 0;
}
