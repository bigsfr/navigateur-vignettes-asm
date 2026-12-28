/* Explicitly isolated test of production NASM parser. No GDI call allowed. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <unistd.h>
#include <sys/mman.h>
#define M __attribute__((ms_abi))
extern M unsigned Emf94Sanitize(void*,uint64_t,void*,void*);
struct B {unsigned char *m,*p;size_t n,t,page;};
static struct B guarded(size_t n,int tail){
 size_t page=sysconf(_SC_PAGESIZE),pages=(n+page-1)/page;if(!pages)pages=1;
 size_t t=(pages+2)*page;unsigned char*m=mmap(0,t,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(m!=MAP_FAILED&&!mprotect(m+page,pages*page,PROT_READ|PROT_WRITE));
 return (struct B){m,tail?m+(pages+1)*page-n:m+page,n,t,page};
}
#define STUB(n) M uintptr_t n(void) {fprintf(stderr,"unexpected API " #n "\n");abort();}
STUB(SetEnhMetaFileBits) STUB(PlayEnhMetaFile) STUB(DeleteEnhMetaFile) STUB(CreateDIBSection) STUB(GdiFlush)
STUB(CreateCompatibleDC) STUB(SelectObject) STUB(DeleteDC) STUB(DeleteObject)
int main(int argc,char**argv){
 assert(argc==4);
 FILE*f=fopen(argv[1],"rb");assert(f&&!fseek(f,0,SEEK_END));long len=ftell(f);assert(len>=0&&len<=2097156&&!fseek(f,0,SEEK_SET));
 struct B in=guarded(len,atoi(argv[3])),out=guarded(len,atoi(argv[3]));
 assert(fread(in.p,1,len,f)==(size_t)len);fclose(f);assert(!mprotect(in.m+in.page,in.t-2*in.page,PROT_READ));
 uint32_t v[5]={0};unsigned r=Emf94Sanitize(in.p,len,out.p,v);
 printf("%u %u %u %u %u %u\n",r,v[0],v[1],v[2],v[3],v[4]);
 if(r==1){assert(v[0]<=len&&v[0]>=88);f=fopen(argv[2],"wb");assert(f&&fwrite(out.p,1,v[0],f)==v[0]&&!fclose(f));}
 assert(!munmap(in.m,in.t)&&!munmap(out.m,out.t));return 0;
}
