#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include <unistd.h>
#define M __attribute__((ms_abi))
typedef void(M *fn)(uint32_t*,uint64_t,uint64_t,uint32_t*,uint64_t,uint64_t,void*);
extern M void old_bl(uint32_t*,uint64_t,uint64_t,uint32_t*,uint64_t,uint64_t,void*),new_bl(uint32_t*,uint64_t,uint64_t,uint32_t*,uint64_t,uint64_t,void*);
static uint64_t ns(void){struct timespec n;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&n);return (uint64_t)n.tv_sec*1000000000+n.tv_nsec;}
static uint32_t rng=0x9a52d3;static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static int cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
static uint32_t ref(uint32_t*s,int w,int h,int tw,int th,int x,int y,int alpha){
 int64_t xx=((2LL*x+1)*w*128)/tw-128,yy=((2LL*y+1)*h*128)/th-128;if(xx<0)xx=0;if(yy<0)yy=0;if(xx>(w-1)*256LL)xx=(w-1)*256LL;if(yy>(h-1)*256LL)yy=(h-1)*256LL;
 int x0=xx>>8,y0=yy>>8,x1=x0+1<w?x0+1:x0,y1=y0+1<h?y0+1:y0,fx=xx&255,fy=yy&255;
 uint32_t a=s[y0*w+x0],b=s[y0*w+x1],c=s[y1*w+x0],d=s[y1*w+x1],pixel=0xff000000;
 if(alpha&&((a&b&c&d)>>24)!=255){uint32_t p[4]={a,c,b,d},weights[4]={(256-fx)*(256-fy),(256-fx)*fy,fx*(256-fy),fx*fy};uint32_t aw=0,col[3]={0};for(int i=0;i<4;i++){uint32_t v=(p[i]>>24)*weights[i];aw+=v;for(int z=0;z<3;z++)col[z]+=((p[i]>>(8*z))&255)*v;}uint32_t A=(aw+32768)>>16;if(!A)return 0;pixel=A<<24;for(int z=0;z<3;z++)pixel|=((col[z]+aw/2)/aw)<<(8*z);return pixel;}
 for(int z=0;z<24;z+=8){unsigned t=(((a>>z)&255)*(256-fx)+((b>>z)&255)*fx+128)>>8,bot=(((c>>z)&255)*(256-fx)+((d>>z)&255)*fx+128)>>8;pixel|=((t*(256-fy)+bot*fy+128)>>8)<<z;}return pixel;
}
static uint32_t* guard(size_t n,void**base,size_t *len){size_t page=sysconf(_SC_PAGESIZE),sz=(n*4+page-1)/page*page;*len=sz+2*page;*base=mmap(NULL,*len,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(*base!=MAP_FAILED&&!mprotect((char*)*base+page,sz,PROT_READ|PROT_WRITE));return (uint32_t*)((char*)*base+page+sz-n*4);}
static void run(int w,int h,int tw,int th,int loops,int alpha){
 size_t n=(size_t)w*h,d=(size_t)tw*th;void*bs,*ba,*bb;size_t ls,la,lb;uint32_t*s=guard(n,&bs,&ls),*a=guard(d,&ba,&la),*b=guard(d,&bb,&lb);uint8_t e[384]={0};uint32_t flag=alpha;memcpy(e+300,&flag,4);for(size_t i=0;i<n;i++)s[i]=rnd();
 old_bl(s,w,h,a,tw,th,e);new_bl(s,w,h,b,tw,th,e);assert(!memcmp(a,b,d*4));for(int y=0;y<th;y++)for(int x=0;x<tw;x++)assert(b[y*tw+x]==ref(s,w,h,tw,th,x,y,alpha));
 if(loops){double timings[2][9];fn f[2]={old_bl,new_bl};int wins=0;for(int r=0;r<9;r++){for(int p=0;p<2;p++){int j=(r+p)&1;uint64_t q=ns();for(int k=0;k<loops;k++)f[j](s,w,h,b,tw,th,e);timings[j][r]=(double)(ns()-q)/1000/loops;}wins+=timings[1][r]<timings[0][r];}qsort(timings[0],9,sizeof(double),cmp);qsort(timings[1],9,sizeof(double),cmp);printf("%dx%d -> %dx%d alpha=%d %.2f -> %.2f us (%.2fx), %d/9 exact\n",w,h,tw,th,alpha,timings[0][4],timings[1][4],timings[0][4]/timings[1][4],wins);}
 munmap(bs,ls);munmap(ba,la);munmap(bb,lb);
}
int main(void){run(1920,1080,160,90,300,0);run(3840,2160,256,144,200,0);run(480,296,256,157,200,0);run(256,1,160,1,10000,0);run(1,256,1,160,10000,0);run(4096,4096,256,256,100,0);run(480,296,160,98,100,1);for(int i=0;i<240;i++){int w=1+rnd()%600,h=1+rnd()%400,tw=1+rnd()%256,th=1+rnd()%256;run(w,h,tw,th,0,i&1);}puts("247 exact geometries, both alpha contracts, guard pages + independent integer oracle.");return 0;}
