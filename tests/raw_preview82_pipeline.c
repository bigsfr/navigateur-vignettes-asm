/* POSIX shim for actual NASM DecodeThumb; guard allocated regions and
 * instrument ONLY the explicit synthetic fixture path, never other paths. */
#define main profile_main
#define CreateFileA ShimCreateFileA
#define CloseHandle ShimCloseHandle
#define ReadFile ShimReadFile
#define GetFileTime ShimGetFileTime
#define VirtualAlloc ShimVirtualAlloc
#define VirtualFree ShimVirtualFree
#include "profile/probe.c"
#undef main
#undef CreateFileA
#undef CloseHandle
#undef ReadFile
#undef GetFileTime
#undef VirtualAlloc
#undef VirtualFree
#include <sys/mman.h>
extern MS unsigned char *ScratchBuf(void*);
static const char *target;
static int64_t active=-1;
static unsigned opens,reads,times,mode;
static uint64_t bytes, minoff, maxoff;
static uint64_t layerStart,layerEnd,requestBytes,layerReadBytes;
MS int64_t CreateFileA(char*p,uint32_t flags,uint32_t share,void*sec,uint32_t disp,uint32_t opts,void*templ){
 int64_t fd=ShimCreateFileA(p,flags,share,sec,disp,opts,templ);
 if(target && !strcmp(p,target)){assert(active<0 && flags==0x80000000 && share==1 && disp==3);active=fd;opens++;
   struct stat st;assert(fd>=0&&!fstat(fd,&st));size_t pl=strlen(p);
   if(strcasecmp(p+pl-4,".jpg"))assert(opts==0x10000000);
 }
 return fd;
}
MS int CloseHandle(int64_t fd){if(fd==active)active=-1;return ShimCloseHandle(fd);}
MS int ReadFile(int64_t fd,void*p,uint32_t n,uint32_t*got,void*ov){
 if(fd==active){off_t at=lseek(fd,0,SEEK_CUR);assert(at>=0);
  reads++;requestBytes+=n;
  if(layerEnd>layerStart && (uint64_t)at<layerEnd && (uint64_t)at+n>layerStart){
   uint64_t lo=(uint64_t)at>layerStart?(uint64_t)at:layerStart;
   uint64_t hi=(uint64_t)at+n<layerEnd?(uint64_t)at+n:layerEnd;layerReadBytes+=hi-lo;
  }
  if(mode==6 && reads==1)generation++;
  if((uint64_t)at<minoff)minoff=at;if((uint64_t)at+n>maxoff)maxoff=at+n;
  if(mode==3 && reads==2)n--;
  int r=ShimReadFile(fd,p,n,got,ov);if(r)bytes+=*got;return r;
 }
 return ShimReadFile(fd,p,n,got,ov);
}
MS int GetFileTime(int64_t fd,uint64_t*c,uint64_t*a,uint64_t*m){
 int r=ShimGetFileTime(fd,c,a,m);
 if(fd==active&&m){times++;if((mode==2&&times==2)||(mode==1&&times==1))*m+=10000000;}
 return r;
}
/* VirtualAlloc shim with inaccessible red zones. Decoder requested sizes are
 * page multiples; any out-of-bounds read/write trips a guard or assertion. */
struct allocrec{void*p;size_t len;};static struct allocrec rec[512];
MS void *VirtualAlloc(void*a,size_t n,unsigned type,unsigned prot){
 (void)a;(void)type;(void)prot;size_t pg=4096, q=(n+pg-1)&~(pg-1);
 void *base=mmap(0,q+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
 if(base==MAP_FAILED)return 0;void*p=(char*)base+pg;
 assert(!mprotect(p,q,PROT_READ|PROT_WRITE));
 for(unsigned i=0;i<512;i++)if(!rec[i].p){rec[i]=(struct allocrec){p,q};return p;}
 abort();
}
MS int VirtualFree(void*p,size_t n,unsigned type){
 (void)n;(void)type;for(unsigned i=0;i<512;i++)if(rec[i].p==p){size_t q=rec[i].len;rec[i].p=0;return !munmap((char*)p-4096,q+8192);}abort();
}
int main(int argc,char**argv){
 assert(argc>=4);generation=scanGen=1;qpcFreq=1000000000;hLog=1;
 snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();thumbSize=160;
 // Independent ordinary native JPEG thumbnail reference; external Pillow confirms source raster separately.
 struct stat rs;assert(!stat(argv[2],&rs));uint8_t re[384]={0};strcpy((char*)re+32,argv[2]);p64(re,16,rs.st_size);p64(re,24,ft(&rs));p32(re,292,160);p32(re,296,generation);p32(re,4,TestRoute(argv[2]));
 struct B*rb=TestDecode(re,0);assert(rb&&rb->w==160&&rb->h==160);unsigned n=rb->w*rb->h*4;unsigned char*ref=malloc(n);memcpy(ref,rb->p,n);DeleteObject(rb);
 FILE*fp=fopen("ref.bgra","rb");assert(fp);unsigned char*external=malloc(n);assert(fread(external,1,n,fp)==n);fclose(fp);unsigned maxerr=0;uint64_t totalerr=0;
 for(unsigned i=0;i<n;i++){unsigned err=abs((int)external[i]-(int)ref[i]);if(err>maxerr)maxerr=err;totalerr+=err;}free(external);fprintf(stderr,"Independent Pillow JPEG BGRA max error %u mean %.5f\n",maxerr,(double)totalerr/n);/* Existing V81 JPEG IDCT/color quantization differs from Pillow by at most 4 on this fixture. RAW path must remain exactly equal to that unchanged native JPEG. */assert(maxerr<=4 && totalerr<=n/2);
 unsigned cases=0, rejects=0;
 for(int j=3;j<argc;j++){
  char *spec=argv[j],*sep=strchr(spec,':');assert(sep);*sep=0;mode=strtoul(spec,0,10);target=sep+1;
  struct stat st;assert(!stat(target,&st));uint8_t e[384]={0};assert(strlen(target)<260);strcpy((char*)e+32,target);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(target));
  if(mode==4)p64(e,16,st.st_size-1);if(mode==5)p32(e,296,generation-1);
  opens=reads=times=0;bytes=maxoff=requestBytes=layerReadBytes=0;minoff=UINT64_MAX;active=-1;
  layerStart=layerEnd=0;char range[512];snprintf(range,sizeof range,"%s.range",target);
  FILE *rg=fopen(range,"r");if(rg){unsigned long long lo,hi;assert(fscanf(rg,"%llu %llu",&lo,&hi)==2);fclose(rg);layerStart=lo;layerEnd=hi;}
  unsigned worker=1+(cases%3);uint64_t start=ns();struct B*b=TestDecode(e,worker);double elapsed=(ns()-start)/1e6;
  assert(active<0 && opens<=1);
  if(mode || strstr(target,"/bad-")){
   if(mode==6)generation--;
   if(b){fprintf(stderr,"unexpected acceptance: %s mode %u\n",target,mode);abort();}
   printf("reject mode=%u bytes=%llu path=%s\n",mode,(unsigned long long)bytes,target);rejects++;continue;
  }
  if(!(b&&b->w==160&&b->h==160&&g32(e,300)==0&&g32(e,336)=='J')){fprintf(stderr,"RAW refused: %s reason=%u detail=%u route=%c\n",target,g32(e,348),g32(e,368),g32(e,336));abort();}
  assert(opens==1 && times==2 && !memcmp(ref,b->p,n));
  assert(layerReadBytes==0);assert(bytes<2*1024*1024&&threadFileBufCap[worker]<=1048576);
  TestStore(e);DeleteObject(b);
  printf("cold size=%llu read=%llu calls=%u opens=%u cap=%llu sensor_bytes=%llu ms=%.3f\n",(unsigned long long)st.st_size,(unsigned long long)bytes,reads,opens,(unsigned long long)threadFileBufCap[worker],(unsigned long long)layerReadBytes,elapsed);
  opens=reads=0;bytes=0; p32(e,300,0);b=TestDecode(e,worker);assert(b&&g32(e,336)=='C'&&g32(e,300)==0&&!memcmp(ref,b->p,n));assert(opens==0&&bytes==0);DeleteObject(b);cases++;
 }
 free(ref);printf("%u actual RAW DecodeThumb cold/warm exact vs native JPEG; %u refusals and zero sensor reads\n",cases,rejects);return 0;
}
