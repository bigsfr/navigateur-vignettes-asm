/* V84 generated SVG conformance, linked to the existing full AMD64 program.
 * Only Win32 filesystem/GDI boundary calls are replaced by the profile shims. */
#define main profile_harness_unused
#include "../profile/probe.c"
#undef main
extern MS unsigned char *ScratchBuf(void*);
static void check_alpha(const uint8_t*raw,const struct B*b){
  for(unsigned y=0;y<b->h;y++)for(unsigned x=0;x<b->w;x++){
    unsigned idx=4*(y*b->w+x),a=raw[idx+3],bg=176+48*((x/8^y/8)&1);
    for(unsigned c=0;c<3;c++)
      assert(b->p[idx+c]==(raw[idx+c]*a+bg*(255-a)+127)/255);
    assert(b->p[idx+3]==255);
  }
}
int main(int argc,char **argv){
  assert(argc>=4 && !(argc%2));setvbuf(stdout,NULL,_IONBF,0);
  unsigned good=0,bad=0;generation=scanGen=1;thumbSize=160;qpcFreq=1000000000;hLog=1;
  snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
  for(int j=2;j<argc;j+=2){
    unsigned reason,detail,diag;assert(sscanf(argv[j],"%u:%u:%u",&reason,&detail,&diag)==3);
    const char*path=argv[j+1];struct stat st;assert(!stat(path,&st));assert(strlen(path)<259);
    uint8_t *saved=NULL;size_t len=0;unsigned w=0,h=0;
    for(unsigned pass=0;pass<(reason?1u:2u);pass++){
      uint8_t e[384]={0};strcpy((char*)e+32,path);p64(e,16,st.st_size);p64(e,24,ft(&st));
      p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(path));
      struct B*b=TestDecode(e,(j/2)&3);
      if(reason){
        if(b||g32(e,348)!=reason||g32(e,368)!=detail||g32(e,372)!=diag)
          {fprintf(stderr,"refusal %s got %u:%u:%u required %u:%u:%u\n",path,g32(e,348),g32(e,368),g32(e,372),reason,detail,diag);abort();}
        if(detail==2&&diag){assert(!g32(e,356)&&!g32(e,360));}bad++;continue;
      }
      if(!b){fprintf(stderr,"unexpected refusal %s %u:%u:%u\n",path,g32(e,348),g32(e,368),g32(e,372));abort();}
      assert(g32(e,300)==1);check_alpha(ScratchBuf(e)+32,b);
      if(!pass){good++;w=b->w;h=b->h;len=(size_t)w*h*4;saved=malloc(len);assert(saved);memcpy(saved,b->p,len);TestStore(e);}
      else{assert(g32(e,336)=='C'&&b->w==w&&b->h==h&&!memcmp(saved,b->p,len));free(saved);}
      DeleteObject(b);
    }
  }
  assert(!bitmaps&&cacheHits==good&&cacheStores==good);
  printf("DecodeThumb: %u cold + %u warm cache exact, %u diagnostic refusals; zero leaked GDI bitmaps, zero cached refusals\n",good,cacheHits,bad);return 0;
}
