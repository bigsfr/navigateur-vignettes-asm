#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#define M __attribute__((ms_abi))
M void BudgetInit(void *info){(void)info;}
M int BudgetCharge(void *info,uint64_t n){(void)info;return n<1ULL<<30;}
extern M int DecodeIcnsClassic(void*,uint64_t,unsigned,void*);
static unsigned char out[128*128*4];int main(int argc,char **argv){
 assert(argc==4);
 FILE *f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);size_t n=ftell(f);rewind(f);unsigned char *b=malloc(n);assert(fread(b,1,n,f)==n);fclose(f);
 unsigned char info[128]={0};uintptr_t o=(uintptr_t)out;uint64_t cap=sizeof out;memcpy(info+16,&o,8);memcpy(info+48,&cap,8);
 int r=DecodeIcnsClassic(b,n,atoi(argv[2]),info);unsigned w,h;memcpy(&w,info,4);memcpy(&h,info+4,4);
 printf("%d %u %u\n",r,w,h);
 if(r==1){f=fopen(argv[3],"wb");assert(w<=128&&h<=128&&f&&fwrite(out,4,w*h,f)==w*h);fclose(f);}
 return 0;
}
