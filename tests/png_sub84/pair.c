#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include <sys/mman.h>
#include <unistd.h>
#define MS __attribute__((ms_abi))
extern MS int DecodePngThumbNative(const void*,size_t,unsigned,void*);
extern MS int BaseDecodePngThumbNative(const void*,size_t,unsigned,void*);
typedef MS int (*Dec)(const void*,size_t,unsigned,void*);
static Dec fn=DecodePngThumbNative;
static uint64_t getq(void*p,int off){uint64_t x;memcpy(&x,(char*)p+off,8);return x;}
static uint32_t getd(void*p,int off){uint32_t x;memcpy(&x,(char*)p+off,4);return x;}
static void put(void*p,int off,uint64_t x){memcpy((char*)p+off,&x,8);}
static size_t page;
struct guard{uint8_t *map,*p;size_t len;};
static struct guard guard(size_t n){
 size_t aligned=(n+page-1)&~(page-1);uint8_t *m=mmap(0,aligned+2*page,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(m!=MAP_FAILED);
 assert(!mprotect(m+page,aligned,PROT_READ|PROT_WRITE));return (struct guard){m,m+page+aligned-n,aligned+2*page};
}
static int dec(void*s,size_t n,unsigned target,void*out,size_t cap,void*w,size_t wc,void*i){
 memset(i,0,128);put(i,16,(uintptr_t)out);put(i,24,(uintptr_t)w);put(i,32,wc);put(i,48,cap);return fn(s,n,target,i);
}
static double cpu(void){struct timespec t;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static int cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
int main(int argc,char**argv){
 assert(argc>=4);page=sysconf(_SC_PAGESIZE);FILE*f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);size_t n=ftell(f);rewind(f);
 struct guard in=guard(n);assert(fread(in.p,1,n,f)==n);fclose(f);unsigned target=atoi(argv[2]),reps=argc>=5?atoi(argv[4]):1;
 struct guard out=guard(256*256*4);uint8_t info[128];int rc=dec(in.p,n,target,out.p,256*256*4,out.p,1,info);
 size_t need=rc==3?getq(info,56):0;uint32_t sw=getd(info,0),sh=getd(info,4),ow=getd(info,8),oh=getd(info,12);
 size_t pix=(size_t)ow*oh*4;
 if(rc==3){
  assert(need&&need<600000000&&pix<=256*256*4&&pix);
  struct guard w=guard(need),o=guard(pix);
  assert(dec(in.p,n,target,o.p,pix,w.p,need-1,info)==3&&getq(info,56)==need);
  double t[2][20];assert(reps>0&&reps<=20);uint8_t *saved=malloc(pix);assert(saved);
  struct guard w2=guard(need),o2=guard(pix);
  for(unsigned k=0;k<reps+1;k++)for(unsigned side=0;side<2;side++){
   unsigned b=(k+side)&1;
   fn=b?DecodePngThumbNative:BaseDecodePngThumbNative;
   struct guard oo=b?o:o2,ww=b?w:w2;double a=cpu();rc=dec(in.p,n,target,oo.p,pix,ww.p,need,info);
   a=cpu()-a;if(k)t[b][k-1]=a;
   if(rc!=1||getd(info,8)!=ow||getd(info,12)!=oh)abort();
   if(side==0)memcpy(saved,oo.p,pix);else if(memcmp(saved,oo.p,pix))abort();
  }
  printf("%u %u %u %u %zu",sw,sh,ow,oh,need);
  for(unsigned b=0;b<2;b++)for(unsigned k=0;k<reps;k++)printf(" %.5f",t[b][k]);
  printf("\n");free(saved);munmap(w2.map,w2.len);munmap(o2.map,o2.len);
  munmap(w.map,w.len);munmap(o.map,o.len);
 }else printf("%d %u %u %u %u 0 0 %u %u 0\n",rc,sw,sh,ow,oh,getd(info,64),getd(info,96));
 munmap(in.map,in.len);munmap(out.map,out.len);
}
