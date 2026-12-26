#define main profile_main
#define ReadFile oldReadFile
#define SetFilePointerEx oldSetFilePointerEx
#include "../profile/probe.c"
#undef main
#undef ReadFile
#undef SetFilePointerEx
extern uint64_t bmpPartialBytes,bmpPartialReads,bmpPartialAccepted,bmpPartialFallbacks,bmpPartialSlow;
static unsigned mode,seeks;static uint64_t bytes,reads,lastoffset;static int armed;
MS int ReadFile(int64_t fd,void*p,uint32_t n,uint32_t*got,void*ov){int ok=oldReadFile(fd,p,n,got,ov);if(ok){reads++;bytes+=*got;}if(armed&&mode==2){armed=0;assert(*got>0);--*got;}return ok;}
MS int SetFilePointerEx(int64_t fd,int64_t offset,int64_t*out,unsigned method){assert(offset>=0&&method==0);if(seeks)assert((uint64_t)offset>=lastoffset);lastoffset=offset;seeks++;if(mode==1&&seeks==1)return 0;if(mode==2&&seeks==1)armed=1;if(mode==3)usleep(5000);if(mode==4&&seeks==1)generation++;return oldSetFilePointerEx(fd,offset,out,method);}
static void e_init(uint8_t*e,const char*path,unsigned target){struct stat st;assert(!stat(path,&st));memset(e,0,384);assert(strlen(path)<260);strcpy((char*)e+32,path);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,4,TestRoute(path));p32(e,292,target);p32(e,296,generation);}
int main(int argc,char**argv){assert(argc>=3);generation=scanGen=1;qpcFreq=1000000000;BuildExtHash();setvbuf(stdout,NULL,_IONBF,0);
 for(int fi=1;fi<argc;fi++)for(unsigned target=64;target<=256;target+=96){thumbSize=target;uint8_t e[384]={0};uint8_t*ref=NULL;size_t n=0;for(mode=0;mode<5;mode++){
  e_init(e,argv[fi],target);uint64_t a=bmpPartialAccepted,f=bmpPartialFallbacks,s=bmpPartialSlow;seeks=0;bytes=reads=lastoffset=0;armed=0;uint64_t t=ns();struct B*b=TestDecode(e,0);double ms=(ns()-t)/1e6;
  if(mode==4){assert(!b&&bmpPartialAccepted==a&&bmpPartialFallbacks==f+1);generation--;puts("stale generation stopped without whole-read fallback");continue;}
  assert(b);size_t z=b->w*b->h*4;if(!ref){ref=malloc(z);assert(ref);n=z;memcpy(ref,b->p,n);}else assert(n==z&&!memcmp(ref,b->p,n));
  if(mode==0){assert(bmpPartialAccepted==a+1&&bmpPartialFallbacks==f&&bmpPartialSlow==s&&seeks>0);assert(bytes<g32(e,16)/3);printf("target %u: partial accepted, %llu bytes %llu reads, %u seeks, %.3fms\n",target,(unsigned long long)bytes,(unsigned long long)reads,seeks,ms);}
  else{assert(bmpPartialAccepted==a&&bmpPartialFallbacks==f+1);assert(bytes>=g32(e,16));if(mode==3)assert(bmpPartialSlow==s+1);printf("mode %u: fallback exact, %llu bytes, %.3fms\n",mode,(unsigned long long)bytes,ms);}
  assert(g32(e,320)>0&&g32(e,324)>0&&g32(e,376)==0x424d5054&&!g32(e,380));DeleteObject(b);
 }free(ref);}
 puts("partial + forced seek failure/short read/slow fallback/stale exact via production entry");return 0;
}
