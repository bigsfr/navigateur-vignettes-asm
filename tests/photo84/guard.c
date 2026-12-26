/* Exercise the normal valid decoder API's documented capacity and budget
 * return codes. No files are modified. Avoids synthetic corrupt bitstreams. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
typedef struct {
  uint32_t srcw,srch,w,h;void*p,*work;uint64_t wc;uint32_t scale,fmt;
  uint64_t cap,wn;uint32_t detail,pad;int64_t budget;uint64_t deadline,diag0,diag1;
  uint8_t reserved[24];
} Info;
extern __attribute__((ms_abi)) int DecodeWebpNative(const void*,uint64_t,uint32_t,Info*);
int main(int argc,char**argv){
    assert(argc==4);
    FILE*f=fopen(argv[1],"rb"); assert(f);fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
    unsigned char*input=malloc(n);assert(fread(input,1,n,f)==(unsigned long)n);fclose(f);
    Info i={0};i.wc=64u<<20;i.cap=64u<<20;
    i.p=malloc(i.cap);i.work=malloc(i.wc);assert(i.p&&i.work);
    long len=n;
    if(!strcmp(argv[2],"tiny-budget")){i.budget=1000;}
    else if(!strcmp(argv[2],"alpha-budget")){i.budget=247000000;}
    else if(!strcmp(argv[2],"expired")){i.budget=300000000;i.deadline=1;}
    else if(!strcmp(argv[2],"work-cap")){i.wc=64;}
    else if(!strcmp(argv[2],"output-cap")){i.cap=64;}
    else if(!strcmp(argv[2],"short-header")){len=8;}
    else if(!strcmp(argv[2],"partial-file")){len=n/2;}
    else assert(!strcmp(argv[2],"normal"));
    int rc=DecodeWebpNative(input,len,160,&i);
    printf("%s rc=%d detail=%u src=%ux%u out=%ux%u remaining=%lld\n",argv[2],rc,i.detail&255,i.srcw,i.srch,i.w,i.h,(long long)i.budget);
    int expected=atoi(argv[3]);assert(rc==expected);
    if(!strcmp(argv[2],"tiny-budget")||!strcmp(argv[2],"expired")||!strcmp(argv[2],"alpha-budget"))assert((i.detail&255)==33);
    if(!strcmp(argv[2],"output-cap"))assert((uint64_t)i.w*i.h*4>i.cap);
    if(!strcmp(argv[2],"work-cap"))assert(i.wn>i.wc);
    return 0;
}
