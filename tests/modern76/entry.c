#define main profile_main
#include "../profile/probe.c"
#undef main
int main(int argc,char**argv){
 assert(argc>=4);generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=0;
 snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
 for(int j=2;j<argc;j++){
   uint8_t e[384]={0},ref[160*160*4],save[160*160*4];struct stat st;assert(!stat(argv[j],&st));
   char path[512];snprintf(path,sizeof path,"%s.bgra",argv[j]);FILE*f=fopen(path,"rb");assert(f&&fread(ref,1,sizeof ref,f)==sizeof ref);fclose(f);
   assert(strlen(argv[j])<260);strcpy((char*)e+32,argv[j]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,160);p32(e,296,generation);p32(e,4,TestRoute(argv[j]));
   int exr=!!strstr(argv[j],".exr");
   for(int pass=0;pass<2;pass++){struct B*b=TestDecode(e,j%4);if(!b)fprintf(stderr,"refused %s %d reason=%u detail=%u\n",argv[j],pass,g32(e,348),g32(e,368));assert(b&&b->w==160&&b->h==160);
     assert(g32(e,336)==(pass?'C':exr?'E':'X'));if(pass)assert(!memcmp(save,b->p,sizeof save));else{
       for(size_t k=0;k<sizeof ref;k++)assert(abs((int)ref[k]-b->p[k])<=(strstr(argv[j],".dng")?5:exr));memcpy(save,b->p,sizeof save);TestStore(e);}
     DeleteObject(b);p32(e,300,0);}
 }printf("%d exact cold+warm DecodeThumb bitmaps; TIFF exact, EXR <=1, DNG JPEG <=5 per channel versus independent libraries.\n",argc-2);return 0;
}
