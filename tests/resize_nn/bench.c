#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include <time.h>
#define MS __attribute__((ms_abi))
typedef void (MS *fn)(uint32_t*,uint64_t,uint64_t,uint32_t*,uint64_t,uint64_t);
extern void MS old_nn(uint32_t*,uint64_t,uint64_t,uint32_t*,uint64_t,uint64_t), MS new_nn(uint32_t*,uint64_t,uint64_t,uint32_t*,uint64_t,uint64_t);
static double t(void){struct timespec n;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&n);return n.tv_sec+n.tv_nsec*1e-9;}
static uint32_t rng=12345;static uint32_t rand32(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static int cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
static void run(int w,int h,int tw,int th,int loops){
    size_t n=(size_t)w*h,d=(size_t)tw*th;
    uint32_t *s=malloc(n*4),*a=malloc(d*4),*b=malloc(d*4);assert(s&&a&&b);
    for(size_t i=0;i<n;i++)s[i]=rand32();
    old_nn(s,w,h,a,tw,th);new_nn(s,w,h,b,tw,th);assert(!memcmp(a,b,d*4));
    for(int y=0;y<th;y++)for(int x=0;x<tw;x++)assert(b[y*tw+x]==s[((2*y+1)*h/(2*th))*w+((2*x+1)*w/(2*tw))]);
    if(loops){double timings[2][7];fn f[2]={old_nn,new_nn};for(int r=0;r<7;r++)for(int p=0;p<2;p++){int j=(r+p)&1;double q=t();for(int k=0;k<loops;k++)f[j](s,w,h,b,tw,th);timings[j][r]=(t()-q)*1e6/loops;}qsort(timings[0],7,sizeof(double),cmp);qsort(timings[1],7,sizeof(double),cmp);
    printf("%dx%d -> %dx%d %.2f -> %.2f us (%.2fx) exact\n",w,h,tw,th,timings[0][3],timings[1][3],timings[0][3]/timings[1][3]);}
    free(s);free(a);free(b);
}
int main(void){
    run(32,32,160,160,500);run(128,96,256,192,300);run(480,296,256,157,300);run(256,1,160,1,5000);run(1,256,1,160,5000);run(4096,4096,256,256,100);
    for(int i=0;i<200;i++){int w=1+rand32()%600,h=1+rand32()%400,tw=1+rand32()%256,th=1+rand32()%256;run(w,h,tw,th,0);}puts("PASS: 206 geometries, full BGRA and independent reference.");
}
