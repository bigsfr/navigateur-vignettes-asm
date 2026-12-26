#define _GNU_SOURCE
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include <unistd.h>
#define MS __attribute__((ms_abi))
typedef int(MS *Fn)(const void*,size_t,unsigned,void*);
extern MS int DecodeBmpRleNative(const void*,size_t,unsigned,void*),DecodeBmpThumbNative(const void*,size_t,unsigned,void*);
extern MS void legacy_resize(void*,uint64_t,uint64_t,void*,uint64_t,uint64_t);
static uint32_t g32(void*p,int off){uint32_t x;memcpy(&x,(char*)p+off,4);return x;}
static void p64(void*p,int off,uint64_t x){memcpy((char*)p+off,&x,8);}
static double now(void){struct timespec t;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static int dec(Fn f,void*src,size_t n,unsigned target,void*out,size_t cap,void*work,void*info){memset(info,0,128);p64(info,16,(uintptr_t)out);p64(info,24,(uintptr_t)work);p64(info,32,1048576);p64(info,48,cap);return f(src,n,target,info);}
static int cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
int main(int argc,char**argv){assert(argc>=3);FILE*f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);size_t n=ftell(f);rewind(f);size_t pg=4096,span=(n+pg-1)&~(pg-1);uint8_t *m=mmap(NULL,span+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(m!=MAP_FAILED&&!mprotect(m+pg,span,PROT_READ|PROT_WRITE));uint8_t*src=m+pg+span-n;assert(fread(src,1,n,f)==n);fclose(f);
 uint8_t i0[128],i1[128];unsigned target=atoi(argv[2]);uint8_t*work=malloc(1048576);assert(work);int rc=dec(DecodeBmpRleNative,src,n,target,NULL,0,work,i0);assert(rc==2);unsigned w=g32(i0,0),h=g32(i0,4);size_t sz=(size_t)w*h*4;uint8_t*full=malloc(sz);assert(full);assert(dec(DecodeBmpRleNative,src,n,target,full,sz,work,i0)==1);
 uint32_t tw=w>=h?target:(w*target/h?w*target/h:1),th=h>=w?target:(h*target/w?h*target/w:1);size_t cap=(size_t)tw*th*4;uint8_t*expected=malloc(cap);assert(expected);legacy_resize(full,w,h,expected,tw,th);
 size_t groups=(cap+pg-1)&~(pg-1);uint8_t*o=mmap(NULL,groups+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(o!=MAP_FAILED&&!mprotect(o+pg,groups,PROT_READ|PROT_WRITE));uint8_t*out=o+pg+groups-cap;
 assert(dec(DecodeBmpThumbNative,src,n,target,out,cap-1,work,i1)==2);assert(dec(DecodeBmpThumbNative,src,n,target,out,cap,work,i1)==1);assert(g32(i1,0)==w&&g32(i1,4)==h&&g32(i1,8)==tw&&g32(i1,12)==th&&g32(i1,96)==0x424d5054);if(memcmp(expected,out,cap)){for(size_t i=0;i<cap;i++)if(out[i]!=expected[i]){fprintf(stderr,"mismatch at %zu: %u != %u\n",i,out[i],expected[i]);break;}abort();}
 printf("%ux%u -> %ux%u, exact, full=%zu reduced=%zu",w,h,tw,th,sz,cap);
 if(argc>3){double t[2][5];for(int rep=0;rep<5;rep++)for(int k=0;k<2;k++){int mode=(rep+k)&1;double a=now();for(int j=0;j<3;j++){if(mode)assert(dec(DecodeBmpThumbNative,src,n,target,out,cap,work,i1)==1);else{assert(dec(DecodeBmpRleNative,src,n,target,full,sz,work,i0)==1);legacy_resize(full,w,h,expected,tw,th);}}t[mode][rep]=(now()-a)/3;}qsort(t[0],5,sizeof(double),cmp);qsort(t[1],5,sizeof(double),cmp);printf(" median complete decode+resize %.3f -> %.3f ms",t[0][2],t[1][2]);}
 puts("");assert(!munmap(m,span+2*pg)&&!munmap(o,groups+2*pg));free(full);free(expected);free(work);return 0;}
