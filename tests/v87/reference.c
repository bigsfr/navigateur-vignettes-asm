#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
extern void probe(uint8_t*,uint8_t*,uint8_t*,uint8_t*,size_t,size_t,size_t,size_t);
static uint32_t seq=1;
static int rnd(void){seq^=seq<<13;seq^=seq>>17;seq^=seq<<5;return seq&255;}
struct buf {uint8_t *map,*p;size_t msize,n;};
static struct buf get(size_t n,int end){
 size_t pg=sysconf(_SC_PAGESIZE),sz=((n+pg-1)/pg)*pg;
 uint8_t *m=mmap(0,sz+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
 assert(m!=MAP_FAILED&&!mprotect(m+pg,sz,PROT_READ|PROT_WRITE));
 memset(m+pg,0xa9,sz);return (struct buf){m,m+pg+(end?sz-n:0),sz+2*pg,n};
}
static void put(struct buf b){assert(!munmap(b.map,b.msize));}
static unsigned clip(int v){return v<0?0:v>255?255:v;}
static unsigned uv(uint8_t *p,int x,int y,int cw,int ch){
 int a=x/2,b=y/2,c=a+(x%2?1:-1),d=b+(y%2?1:-1);
 if(c<0)c=0;if(c>=cw)c=cw-1;if(d<0)d=0;if(d>=ch)d=ch-1;
 return (9*p[b*cw+a]+3*p[b*cw+c]+3*p[d*cw+a]+p[d*cw+c]+8)/16;
}
static void oracle(uint8_t *yp,uint8_t *u,uint8_t*v,uint8_t*out,int w,int h,int pw,int ph){
 for(int y=0;y<h;y++)for(int x=0;x<w;x++){
  int Y=((int)yp[y*pw+x]-16)*19077+8192,U=(int)uv(u,x,y,pw/2,ph/2)-128,V=(int)uv(v,x,y,pw/2,ph/2)-128;
  uint8_t*p=out+4*(y*w+x);p[0]=clip((Y+33050*U)>>14);p[1]=clip((Y-6419*U-13320*V)>>14);p[2]=clip((Y+26149*V)>>14);p[3]=255;
 }
}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return 1e3*t.tv_sec+t.tv_nsec/1e6;}
int main(int argc,char**argv){
 if(argc>1){int w=1920,h=1080,pw=1920,ph=1088,reps=atoi(argv[1]); uint8_t *y=malloc(pw*ph),*u=malloc(pw*ph/4),*v=malloc(pw*ph/4),*out=malloc(w*h*4);
 for(int i=0;i<pw*ph;i++)y[i]=rnd();for(int i=0;i<pw*ph/4;i++){u[i]=rnd();v[i]=rnd();}probe(y,u,v,out,w,h,pw,ph);
 double a=now();for(int i=0;i<reps;i++)probe(y,u,v,out,w,h,pw,ph);printf("%.5f\n",(now()-a)/reps);return 0;}
 unsigned n=0;uint64_t total=0;
 for(int w=1;w<=96;w++)for(int h=1;h<=33;h++)for(int end=0;end<2;end++){
  int pw=(w+15)&~15,ph=(h+15)&~15;
  struct buf y=get(pw*ph,end),u=get(pw*ph/4,end),v=get(pw*ph/4,end),out=get(4*w*h,end);uint8_t*ref=malloc(4*w*h);
  for(unsigned i=0;i<y.n;i++)y.p[i]=rnd();for(unsigned i=0;i<u.n;i++){u.p[i]=rnd();v.p[i]=rnd();}
  oracle(y.p,u.p,v.p,ref,w,h,pw,ph);probe(y.p,u.p,v.p,out.p,w,h,pw,ph);assert(!memcmp(ref,out.p,4*w*h));
  size_t page=sysconf(_SC_PAGESIZE);for(uint8_t*p=out.map+page;p<out.p;p++)assert(*p==0xa9);for(uint8_t*p=out.p+out.n;p<out.map+out.msize-page;p++)assert(*p==0xa9);
  free(ref);put(y);put(u);put(v);put(out);n++;total+=w*h;
 }
 printf("%u guarded cases; %llu BGRA pixels identical to independent C oracle\n",n,(unsigned long long)total);
}
