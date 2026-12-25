#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define M __attribute__((ms_abi))
extern M int JxlE_InitReader(void*,const void*,uint64_t);
extern M int JxlE_SetWork(void*,void*,uint64_t);
extern M int JxlVarDctProbe(const void*,uint64_t,void*,uint64_t);
extern M int JxlVdcGlobalPrefix(void*,void*,uint64_t);
int main(int argc,char**argv){
 if(argc<2)return 2;
 FILE *f=fopen(argv[1],"rb");if(!f)return 2;
 if(fseek(f,0,SEEK_END))return 2;
 long n=ftell(f);if(n<0||n>32*1024*1024)return 2;
 rewind(f); uint8_t *b=malloc(n?n:1);if(!b||fread(b,1,n,f)!=(size_t)n)return 2; fclose(f);
 uint8_t h[32832]={0},s[256]={0},o[2880]={0}; void*w=calloc(1,2<<20);
 if(!w)return 2; uint64_t off=0,len=(uint64_t)n;
 if(argc==2){
   if(n<2||b[0]!=255||b[1]!=10||JxlVarDctProbe(b,n,h,sizeof h)!=1)return 3;
   memcpy(&off,h+64,8);memcpy(&len,h+72,8);
   if(off>(uint64_t)n||len>(uint64_t)n-off)return 3;
 }
 JxlE_InitReader(s,b+off,len); JxlE_SetWork(s,w,2<<20);
 int r=JxlVdcGlobalPrefix(s,o,sizeof o);uint64_t pos;memcpy(&pos,s+16,8);
 printf("%d %llu\n",r,(unsigned long long)pos);
 if(!r && fwrite(o,1,sizeof o,stdout)!=sizeof o)return 2;
 return 0;
}
