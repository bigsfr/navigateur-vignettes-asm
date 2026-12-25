#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include <math.h>
#include <sys/mman.h>
#include <unistd.h>
#define MS __attribute__((ms_abi))
typedef int (MS *decoder)(const void*,size_t,unsigned,void*);
extern MS int DecodeJpegNative(const void*,size_t,unsigned,void*);
extern MS int DecodePngNative(const void*,size_t,unsigned,void*),DecodePngThumbNative(const void*,size_t,unsigned,void*);
extern MS void legacy_resize(void*,uint64_t,uint64_t,void*,uint64_t,uint64_t);
static uint32_t g32(void*p,int off){uint32_t x;memcpy(&x,(char*)p+off,4);return x;}
static uint64_t g64(void*p,int off){uint64_t x;memcpy(&x,(char*)p+off,8);return x;}
static void p64(void*p,int off,uint64_t x){memcpy((char*)p+off,&x,8);}
static double now(void){struct timespec t;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static double cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
static int icmp(const void*a,const void*b){return (int)cmp(a,b);}
static int dec(decoder f,void*src,size_t n,unsigned target,void*out,size_t cap,void*work,size_t wc,void*info){
 memset(info,0,128);p64(info,16,(uintptr_t)out);p64(info,24,(uintptr_t)work);p64(info,32,wc);p64(info,48,cap);return f(src,n,target,info);
}
static void jpeg_case(void*src,size_t n,unsigned w,unsigned h,unsigned target){
 size_t bytes=(size_t)w*h*4,wcap=(size_t)w*h*16+(1<<20);
 void*full=malloc(bytes),*scaled=malloc(bytes),*work=malloc(wcap);uint32_t *a=malloc(256*256*4),*b=malloc(256*256*4);assert(full&&scaled&&work&&a&&b);
 uint8_t i0[128],i1[128];unsigned longside=w>h?w:h;
 assert(dec(DecodeJpegNative,src,n,longside,full,bytes,work,wcap,i0)==1);
 assert(dec(DecodeJpegNative,src,n,target,scaled,bytes,work,wcap,i1)==1);
 unsigned sw=g32(i1,8),sh=g32(i1,12),d=g32(i1,40),tw=target,th=target;
 if(w>=h){th=(uint64_t)target*h/w;}else{tw=(uint64_t)target*w/h;}
 assert(tw&&th); /* even fixtures preserve ratio */
 legacy_resize(full,w,h,a,tw,th);legacy_resize(scaled,sw,sh,b,tw,th);
 double mae=0,mse=0;for(size_t i=0;i<(size_t)tw*th;i++)for(unsigned c=0;c<24;c+=8){int diff=(int)((a[i]>>c)&255)-(int)((b[i]>>c)&255);mae+=abs(diff);mse+=diff*diff;}
 mae/=tw*th*3;mse/=tw*th*3;
 double timings[2][3];for(int j=0;j<3;j++)for(int l=0;l<2;l++){int which=(j+l)&1;double t=now();if(which){assert(dec(DecodeJpegNative,src,n,target,scaled,bytes,work,wcap,i1)==1);legacy_resize(scaled,sw,sh,b,tw,th);}else{assert(dec(DecodeJpegNative,src,n,longside,full,bytes,work,wcap,i0)==1);legacy_resize(full,w,h,a,tw,th);}timings[which][j]=now()-t;}
 qsort(timings[0],3,sizeof(double),icmp);qsort(timings[1],3,sizeof(double),icmp);
 printf("JPEG existing %ux%u target %u denom %u raster %ux%u vs full, %.3f -> %.3f ms (%.2fx), MAE %.3f PSNR %.2f (UNCHANGED existing algorithm)\n",w,h,target,d,sw,sh,timings[0][1],timings[1][1],timings[0][1]/timings[1][1],mae,mse?10*log10(65025/mse):99.0);
 free(full);free(scaled);free(work);free(a);free(b);
}
int main(int argc,char**argv){
 assert(argc>=3);FILE*f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);size_t n=ftell(f);rewind(f);uint8_t *src=malloc(n);assert(fread(src,1,n,f)==n);fclose(f);
 if(argc==6&&!strcmp(argv[2],"jpeg")){jpeg_case(src,n,atoi(argv[3]),atoi(argv[4]),atoi(argv[5]));free(src);return 0;}
 unsigned w=src[16]<<24|src[17]<<16|src[18]<<8|src[19],h=src[20]<<24|src[21]<<16|src[22]<<8|src[23];size_t pix=(size_t)w*h*4;
 size_t wc=(size_t)w*h*8+h+65536;void *work=malloc(wc),*full=malloc(pix),*ref=malloc(256*256*4);assert(work&&full&&ref);
 size_t page=sysconf(_SC_PAGESIZE),cap=256*256*4+page;char*guard=mmap(NULL,cap,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(guard!=MAP_FAILED&&!mprotect(guard+cap-page,page,PROT_NONE));
 uint8_t i0[128],i1[128];int bench=!strcmp(argv[argc-1],"bench"),fallback=!strcmp(argv[argc-1],"fallback"),mutate=!strcmp(argv[argc-1],"mutate");
 if(mutate){
  unsigned target=80,tw=80,th=(uint64_t)80*h/w;assert(w>=h&&th);
  size_t need=(size_t)tw*th*4;char*out=guard+cap-page-need;unsigned ok=0,bad=0;
  size_t aligned=(n+page-1)&~(page-1);char*in=mmap(NULL,aligned+page,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(in!=MAP_FAILED&&!mprotect(in+aligned,page,PROT_NONE));
  for(unsigned j=0;j<350;j++){
    size_t len=j<150?33+(n-33)*j/150:n;char*buf=in+aligned-len;memcpy(buf,src,len);
    if(j>=150){size_t off=33+(j*2654435761ull)%(n-33);buf[off]^=(char)(1u<<(j%8));}
    int q=dec(DecodePngNative,buf,len,target,full,pix,work,wc,i0),r=dec(DecodePngThumbNative,buf,len,target,out,need,work,wc,i1);
    assert(q==r);
    if(q==1){legacy_resize(full,w,h,ref,tw,th);assert(!memcmp(out,ref,need));ok++;}else bad++;
  }
  printf("350 guarded truncations/mutations: %u successful legacy recoveries exact, %u identical refusals\n",ok,bad);
  munmap(in,aligned+page);
 }
 for(int k=2;k<argc-bench-fallback-mutate;k++){
  unsigned target=atoi(argv[k]);assert(target&&target<=256);
  int rc=dec(DecodePngNative,src,n,target,full,pix,work,wc,i0);assert(rc==1&&g32(i0,8)==w&&g32(i0,12)==h);
  unsigned tw=target,th=target;if(w>=h){th=(uint64_t)target*h/w;if(!th)th=1;}else{tw=(uint64_t)target*w/h;if(!tw)tw=1;}
  size_t need=(size_t)tw*th*4;char*out=guard+cap-page-need;
  if(fallback){rc=dec(DecodePngThumbNative,src,n,target,full,pix,work,wc,i1);assert(rc==1&&g32(i1,8)==w&&g32(i1,12)==h&&g32(i1,96)!=0x504e4754);continue;}
  legacy_resize(full,w,h,ref,tw,th);
  rc=dec(DecodePngThumbNative,src,n,target,out,need,work,wc,i1);
  if(rc!=1||g32(i1,8)!=tw||g32(i1,12)!=th||g32(i1,96)!=0x504e4754||memcmp(out,ref,need)){fprintf(stderr,"%s %ux%u target %u rc %d dims %u %u tag %x detail %x\n",argv[1],w,h,target,rc,g32(i1,8),g32(i1,12),g32(i1,96),g32(i1,64));return 2;}
  assert(g32(i1,0)==w&&g32(i1,4)==h);
  assert(dec(DecodePngThumbNative,src,n,target,out,need-1,work,wc,i1)==2);
  assert(dec(DecodePngThumbNative,src,n,target,out,need,work,1,i1)==3&&g64(i1,56)<=wc);
  if(bench){double t[2][5];for(int j=0;j<5;j++)for(int l=0;l<2;l++){int which=(j+l)&1;double a=now();if(which){assert(dec(DecodePngThumbNative,src,n,target,out,need,work,wc,i1)==1);}else{assert(dec(DecodePngNative,src,n,target,full,pix,work,wc,i0)==1);legacy_resize(full,w,h,ref,tw,th);}t[which][j]=now()-a;}qsort(t[0],5,sizeof(double),icmp);qsort(t[1],5,sizeof(double),icmp);printf("%ux%u -> %ux%u full+resize %.3f ms vs selective %.3f ms (%.2fx), BGRA %zu -> %zu bytes, exact\n",w,h,tw,th,t[0][2],t[1][2],t[0][2]/t[1][2],pix,need);}
 }
 munmap(guard,cap);free(work);free(full);free(ref);free(src);
}
