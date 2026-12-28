/* Guarded pure decoder, never calls Windows or a codec library. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#define M __attribute__((ms_abi))
extern M unsigned DecodeExrScan76(void*,uint64_t,uint64_t,void*);
struct buf{uint8_t *map,*p;size_t bytes,total,pages;};
static struct buf alloc(size_t bytes){size_t page=sysconf(_SC_PAGESIZE);size_t n=(bytes+page-1)/page;if(!n)n=1;size_t total=(n+2)*page;uint8_t *p=mmap(NULL,total,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(p!=MAP_FAILED&&!mprotect(p+page,n*page,PROT_READ|PROT_WRITE));return(struct buf){p,p+(n+1)*page-bytes,bytes,total,page};}
static void freeb(struct buf*b){assert(!munmap(b->map,b->total));}
static void q(void*p,unsigned i,uint64_t v){memcpy((uint8_t*)p+i,&v,8);}static uint64_t g(void*p,unsigned i){uint64_t x;memcpy(&x,(uint8_t*)p+i,8);return x;}static uint32_t d(void*p,unsigned i){uint32_t x;memcpy(&x,(uint8_t*)p+i,4);return x;}
int main(int argc,char**argv){assert(argc==6);size_t oc=strtoull(argv[3],NULL,10),wc=strtoull(argv[4],NULL,10);assert(oc<=134217728&&wc<=67108864);FILE*f=fopen(argv[1],"rb");assert(f&&!fseek(f,0,SEEK_END));long len=ftell(f);assert(len>=0&&len<=67108864&&!fseek(f,0,SEEK_SET));struct buf in=alloc(len),out=alloc(oc),work=alloc(wc);assert(fread(in.p,1,len,f)==(size_t)len);fclose(f);assert(!mprotect(in.map+in.pages,in.total-2*in.pages,PROT_READ));uint8_t info[128]={0};q(info,16,(uintptr_t)out.p);q(info,24,(uintptr_t)work.p);q(info,32,wc);q(info,48,oc);q(info,72,strtoull(argv[5],NULL,10));unsigned rc=DecodeExrScan76(in.p,len,160,info);uint64_t hdr[8]={rc,d(info,0),d(info,4),d(info,8),d(info,12),g(info,56),d(info,64),g(info,72)};f=fopen(argv[2],"wb");assert(f&&fwrite(hdr,8,8,f)==8);if(rc==1){size_t n=hdr[3]*hdr[4]*4;assert(n<=oc&&fwrite(out.p,1,n,f)==n);}assert(!fclose(f));freeb(&in);freeb(&out);freeb(&work);return 0;}
