/* Real DecodeThumb/CacheLoad/MakeThumb/ThumbCheckerBgra with POSIX Win64 shim. */
#define main profile_old_main
#include "../profile/probe.c"
#undef main
extern MS uint8_t*ScratchBuf(void*);
#define NMAX 96
static void entry(uint8_t*e,const char*path){struct stat st;assert(!stat(path,&st));strcpy((char*)e+32,path);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(path));}
int main(int argc,char**argv){assert(argc>=5&&(argc-3)%2==0);unsigned n=(argc-3)/2;assert(n<=NMAX);int verify=!strcmp(argv[1],"verify");assert(verify||!strcmp(argv[1],"bench"));setvbuf(stdout,NULL,_IONBF,0);generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=1;snprintf(cacheDir,300,"%s/",argv[2]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();uint8_t ens[NMAX][384]={{0}};for(unsigned i=0;i<n;i++)entry(ens[i],argv[3+2*i]);
 if(verify){size_t bytes=160*160*4;uint8_t*raw=malloc(bytes),*expected=malloc(bytes);assert(raw&&expected);double times[2]={0};uint64_t digest=0;for(unsigned pass=0;pass<2;pass++)for(unsigned i=0;i<n;i++){FILE*f=fopen(argv[4+2*i],"rb");assert(f&&fread(raw,1,bytes,f)==bytes&&fgetc(f)==EOF);fclose(f);int alpha=0;for(unsigned j=0;j<160*160;j++){unsigned a=raw[4*j+3],gray=176+48*((((j/160)^(j%160))>>3)&1);alpha|=(a!=255);for(unsigned z=0;z<3;z++)expected[4*j+z]=(raw[4*j+z]*a+gray*(255-a)+127)/255;expected[4*j+3]=255;}
  uint8_t*e=ens[i];double t=cpu_ms();struct B*b=TestDecode(e,i&3);times[pass]+=cpu_ms()-t;assert(b&&b->w==160&&b->h==160);if(alpha)assert(g32(e,300)==1);assert(!memcmp(b->p,expected,bytes));assert(!memcmp(ScratchBuf(e)+32,raw,bytes));if(!pass){assert(g32(e,336)=='P');TestStore(e);}else assert(g32(e,336)=='C');for(size_t z=0;z<bytes;z++)digest=(digest^b->p[z])*1099511628211ull;DeleteObject(b);}
  assert(cacheHits==n&&!bitmaps);free(raw);free(expected);printf("verify %u cold+warm exact alpha/checker, %u hits, digest %016llx, decode CPU %.3f %.3f ms\n",n,cacheHits,(unsigned long long)digest,times[0],times[1]);
 }else{uint64_t digest=0;unsigned passes=4096/n;assert(passes*n==4096);double a=cpu_ms(),wall=ns()/1e6;for(unsigned k=0;k<passes;k++)for(unsigned i=0;i<n;i++){unsigned j=(i+k*17)%n;struct B*b=TestDecode(ens[j],j&3);assert(b&&g32(ens[j],336)=='C');size_t m=b->w*b->h*4;digest=(digest^b->p[(k*31+j*19)%m])*1099511628211ull+b->w+b->h;DeleteObject(b);}assert(cacheHits==passes*n&&!bitmaps);printf("warm hits %u cpu_ms %.3f wall_ms %.3f digest %016llx\n",cacheHits,cpu_ms()-a,ns()/1e6-wall,(unsigned long long)digest);}
 return 0;
}
