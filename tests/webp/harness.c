#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
typedef struct { uint32_t srcW,srcH,outW,outH; void*outPtr; void*workPtr; uint64_t workSize; uint32_t scale,fmt; uint64_t outCap,workNeeded; uint32_t detail; uint32_t reserved[15]; } Info;
__attribute__((ms_abi)) int DecodeWebpNative(const void*,uint64_t,uint32_t,Info*);
static double now(){struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);return ts.tv_sec*1e3+ts.tv_nsec/1e6;}
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb"); if(!f)return 9;
  fseek(f,0,SEEK_END); long len=ftell(f); fseek(f,0,SEEK_SET);
  unsigned char*buf=malloc(len); if(fread(buf,1,len,f)!=(size_t)len)return 9; fclose(f);
  uint64_t pixCap=1<<20, workCap=1<<20;
  unsigned char*pix=NULL,*work=NULL; Info info; int rc=0,attempts=0;
  double t0=now();
  for(int i=0;i<8;i++){
    attempts++;
    pix=realloc(pix,pixCap); work=realloc(work,workCap);
    memset(&info,0,sizeof info);
    info.outPtr=pix; info.workPtr=work; info.workSize=workCap; info.outCap=pixCap;
    rc=DecodeWebpNative(buf,len,160,&info);
    if(rc==2){ pixCap=(uint64_t)info.outW*info.outH*4; continue; }
    if(rc==3){ workCap=info.workNeeded; continue; }
    break;
  }
  double t1=now();
  printf("rc=%d src=%ux%u out=%ux%u detail=%u attempts=%d workCap=%llu ms=%.3f\n",rc,info.srcW,info.srcH,info.outW,info.outH,info.detail,attempts,(unsigned long long)workCap,t1-t0);
  if(rc==1 && argc>2){ FILE*o=fopen(argv[2],"wb"); fwrite(pix,1,(size_t)info.outW*info.outH*4,o); fclose(o); }
  // timing loop if argc>3
  if(rc==1 && argc>3){ int n=atoi(argv[3]); double a=now(); for(int i=0;i<n;i++){ memset(&info,0,sizeof info); info.outPtr=pix;info.workPtr=work;info.workSize=workCap;info.outCap=pixCap; rc=DecodeWebpNative(buf,len,160,&info);} double b=now(); printf("bench n=%d ms/img=%.3f rc=%d\n",n,(b-a)/n,rc); }
  return rc==1?0:1;
}
