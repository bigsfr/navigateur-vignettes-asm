/* Page guards, exact independent PNG scalar oracle, both row alignments. */
#define _GNU_SOURCE
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/mman.h>
#include <assert.h>
void TestUnfilterRow(uint8_t*,const uint8_t*,size_t,size_t,unsigned);
static unsigned st=0x5c728c19;
static unsigned nex(void){st^=st<<13;st^=st>>17;st^=st<<5;return st;}
static int pred(unsigned f,int a,int b,int c){
 switch(f){case 0:return 0;case 1:return a;case 2:return b;case 3:return (a+b)/2;}
 int p=a+b-c,pa=abs(p-a),pb=abs(p-b),pc=abs(p-c);
 return pa<=pb&&pa<=pc?a:pb<=pc?b:c;
}
int main(void){
 int count=0;size_t pg=sysconf(_SC_PAGESIZE),sz=pg*16;
 uint8_t *m=mmap(0,sz+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0),*q=mmap(0,sz+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0),*oracle=malloc(sz);
 assert(m!=MAP_FAILED&&q!=MAP_FAILED&&oracle);m+=pg;q+=pg;
 assert(!mprotect(m,sz,PROT_READ|PROT_WRITE));assert(!mprotect(q,sz,PROT_READ|PROT_WRITE));
 for(size_t i=0;i<sz;i++)q[i]=nex();assert(!mprotect(q,sz,PROT_READ));
 int bs[]={1,2,3,4,6,8};
 for(int g=0;g<2;g++)for(int k=0;k<6;k++)for(int w=1;w<=260;w++){
  size_t b=bs[k],n=b*(w<=257?w:w==258?1023:w==259?2048:4097);
  for(unsigned f=0;f<=4;f++)for(int prev=0;prev<2;prev++){
   size_t o=g?sz-n:0;uint8_t *p=m+o;const uint8_t *u=prev?q+o:NULL;
   for(size_t j=0;j<n;j++)p[j]=nex();
   for(size_t j=0;j<n;j++)oracle[j]=p[j]+pred(f,j<b?0:oracle[j-b],u?u[j]:0,u&&j>=b?u[j-b]:0);
   TestUnfilterRow(p,u,n,b,f);
   if(memcmp(p,oracle,n)){fprintf(stderr,"mismatch bpp=%zu len=%zu filter=%u guard=%d previous=%d\n",b,n,f,g,prev);return 1;}
   count++;
  }
 }
 printf("%d row predictions exact (2 guard placements, previous row read-only or absent)\n",count);
}
