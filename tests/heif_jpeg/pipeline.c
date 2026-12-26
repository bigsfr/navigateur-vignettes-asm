#define main profile_main
#include "../profile/probe.c"
#undef main
int main(int argc,char**argv){
 assert(argc>=5&&(argc-2)%2==0);generation=scanGen=1;qpcFreq=1000000000;hLog=1;
 snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
 unsigned cases=0;
 for(unsigned ti=0;ti<3;ti++){
  thumbSize=(unsigned[]){64,160,256}[ti];
  for(int j=2;j<argc;j+=2){
   uint8_t e[2][384]={{0}};struct B*b[2];uint64_t size=0;
   for(int k=0;k<2;k++){
    struct stat st;assert(!stat(argv[j+k],&st));
    strcpy((char*)e[k]+32,argv[j+k]);p64(e[k],16,st.st_size);p64(e[k],24,ft(&st));p32(e[k],292,thumbSize);p32(e[k],296,generation);p32(e[k],4,TestRoute(argv[j+k]));
    b[k]=TestDecode(e[k],(cases+k)&3);
    if(!b[k]){fprintf(stderr,"refusal %s reason=%u detail=%u\n",argv[j+k],g32(e[k],348),g32(e[k],368));abort();}
    assert(g32(e[k],300)==0);
    if(k==0){assert(g32(e[k],336)=='H');size=(uint64_t)b[k]->w*b[k]->h*4;}
    TestStore(e[k]);
   }
   assert(b[0]->w==b[1]->w&&b[0]->h==b[1]->h&&!memcmp(b[0]->p,b[1]->p,size));
   uint8_t*ref=malloc(size);memcpy(ref,b[0]->p,size);DeleteObject(b[0]);DeleteObject(b[1]);
   for(int k=0;k<2;k++){
    p32(e[k],300,0);b[k]=TestDecode(e[k],(cases+k)&3);
    assert(b[k]&&g32(e[k],336)=='C'&&g32(e[k],300)==0&&size==(uint64_t)b[k]->w*b[k]->h*4&&!memcmp(ref,b[k]->p,size));
    DeleteObject(b[k]);
   }
   free(ref);cases++;
  }
 }
 assert(!bitmaps);
 printf("PASS %u HEIF/JPEG pairs, 3 sizes, exact pixels and real cold/warm cache\n",cases);
 return 0;
}
