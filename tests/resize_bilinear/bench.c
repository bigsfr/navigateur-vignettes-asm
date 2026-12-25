#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include <time.h>
#define MS __attribute__((ms_abi))
typedef void (MS *fn)(uint32_t*,uint64_t,uint64_t,uint32_t*,uint64_t,uint64_t);
extern void MS old_bl(uint32_t*,uint64_t,uint64_t,uint32_t*,uint64_t,uint64_t), MS new_bl(uint32_t*,uint64_t,uint64_t,uint32_t*,uint64_t,uint64_t);
static double t(void){struct timespec n;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&n);return n.tv_sec+n.tv_nsec*1e-9;}
static uint32_t rng=12345;static uint32_t rand32(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static int cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
static uint32_t ref(uint32_t *s,int w,int h,int tw,int th,int x,int y){
    int64_t xx=((2LL*x+1)*w*128)/tw-128, yy=((2LL*y+1)*h*128)/th-128;
    if(xx<0)xx=0;
    if(yy<0)yy=0;
    if(xx>(w-1)*256LL)xx=(w-1)*256LL;
    if(yy>(h-1)*256LL)yy=(h-1)*256LL;
    int x0=xx>>8,y0=yy>>8,x1=x0+1<w?x0+1:x0,y1=y0+1<h?y0+1:y0,fx=xx&255,fy=yy&255;
    uint32_t pixel=0xff000000;
    for(int c=0;c<24;c+=8){
        unsigned a=(s[y0*w+x0]>>c)&255,b=(s[y0*w+x1]>>c)&255;
        unsigned d=(s[y1*w+x0]>>c)&255,e=(s[y1*w+x1]>>c)&255;
        unsigned top=(a*(256-fx)+b*fx+128)>>8,bot=(d*(256-fx)+e*fx+128)>>8;
        pixel|=((top*(256-fy)+bot*fy+128)>>8)<<c;
    }
    return pixel;
}
static void run(int w,int h,int tw,int th,int loops){
    size_t n=(size_t)w*h,d=(size_t)tw*th;
    uint32_t *s=malloc(n*4),*a=malloc(d*4),*b=malloc(d*4);assert(s&&a&&b);
    for(size_t i=0;i<n;i++)s[i]=rand32();
    old_bl(s,w,h,a,tw,th);new_bl(s,w,h,b,tw,th);assert(!memcmp(a,b,d*4));
    for(int y=0;y<th;y++)for(int x=0;x<tw;x++)assert(b[y*tw+x]==ref(s,w,h,tw,th,x,y));
    if(loops){double timings[2][7];fn f[2]={old_bl,new_bl};for(int r=0;r<7;r++)for(int p=0;p<2;p++){int j=(r+p)&1;double q=t();for(int k=0;k<loops;k++)f[j](s,w,h,b,tw,th);timings[j][r]=(t()-q)*1e6/loops;}qsort(timings[0],7,sizeof(double),cmp);qsort(timings[1],7,sizeof(double),cmp);
    printf("%dx%d -> %dx%d %.2f -> %.2f us (%.2fx) exact\n",w,h,tw,th,timings[0][3],timings[1][3],timings[0][3]/timings[1][3]);}
    free(s);free(a);free(b);
}
int main(void){
    run(1920,1080,160,90,500);run(3840,2160,256,144,300);run(480,296,256,157,300);run(256,1,160,1,5000);run(1,256,1,160,5000);run(4096,4096,256,256,100);
    for(int i=0;i<200;i++){int w=1+rand32()%600,h=1+rand32()%400,tw=1+rand32()%256,th=1+rand32()%256;run(w,h,tw,th,0);}puts("PASS: 206 geometries, full BGRA and independent reference.");
}
