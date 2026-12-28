#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include <unistd.h>
#define M __attribute__((ms_abi))
typedef uint8_t* (M *fn)(uint8_t*,unsigned,unsigned,uint8_t*);
extern M uint8_t* CheckerOld(uint8_t*,unsigned,unsigned,uint8_t*),*CheckerNew(uint8_t*,unsigned,unsigned,uint8_t*);
static uint32_t rng=0x9e3779b9;static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static void pixels(uint8_t *p,unsigned w,unsigned h,int pattern){for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){uint8_t *v=p+4*(y*w+x);for(int c=0;c<3;c++)v[c]=rnd();switch(pattern){case 0:v[3]=255;break;case 1:v[3]=0;break;case 2:v[3]=(x>w/5&&x<4*w/5&&y>h/5&&y<4*h/5)?255:0;break;case 3:v[3]=(uint8_t)((x*23+y*19)%255);break;case 4:v[3]=(rnd()%256==0)?128:255;break;case 5:v[3]=rnd()&255;break;case 6:v[3]=(rnd()&1)?255:0;break;case 7:v[3]=(x>2&&y>2&&x+2<w&&y+2<h)?255:120;break;default:abort();}}}
static int reference(const uint8_t*p,unsigned w,unsigned h,uint8_t*out){int all=1;for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){const uint8_t*v=p+4*(y*w+x);uint8_t*d=out+4*(y*w+x);unsigned g=176+48*((x^y)>>3&1),a=v[3];all&=(a==255);for(int c=0;c<3;c++)d[c]=(v[c]*a+g*(255-a)+127)/255;d[3]=255;}return all;}
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
static int cmp(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return (x>y)-(x<y);}
int main(void){
 size_t pg=sysconf(_SC_PAGESIZE),cap=256*256*4;uint8_t *im=mmap(NULL,cap+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0),*om=mmap(NULL,cap+2*pg,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(im!=MAP_FAILED&&om!=MAP_FAILED);assert(!mprotect(im+pg,cap,PROT_READ|PROT_WRITE));assert(!mprotect(om+pg,cap,PROT_READ|PROT_WRITE));uint8_t*ref=malloc(cap);fn f[2]={CheckerOld,CheckerNew};unsigned n=0;
 for(int k=0;k<2000;k++){unsigned w=(k<257?(unsigned)(k%256+1):rnd()%256+1),h=(k<257?(unsigned)(k%32+1):rnd()%256+1);size_t bytes=w*h*4;uint8_t*p=im+pg+cap-bytes,*out=om+pg+cap-bytes;pixels(p,w,h,k%8);int opaque=reference(p,w,h,ref);for(int j=0;j<2;j++){memset(out,0xa7,bytes);uint8_t*q=f[j](p,w,h,out);if(q!=(opaque?p:out)||memcmp(q,ref,bytes)){fprintf(stderr,"FAIL w=%u h=%u pattern=%d fn=%d\n",w,h,k%8,j);abort();}if(opaque)for(size_t z=0;z<bytes;z++)assert(out[z]==0xa7);}n++;}
 printf("PASS %u guarded geometries * 2 actual assembly routines and independent integer oracle\n",n);fflush(stdout);
 unsigned sizes[][2]={{160,160},{256,256},{157,97}};const char*names[]={"opaque","transparent","sprite hard","gradient","rare alpha","random alpha","binary noise","opaque interior"};
 for(unsigned k=0;k<3;k++)for(int pat=0;pat<8;pat++){unsigned w=sizes[k][0],h=sizes[k][1];size_t bytes=w*h*4;uint8_t*p=im+pg+cap-bytes,*out=om+pg+cap-bytes;pixels(p,w,h,pat);double times[2][9];int wins=0;unsigned iters=1200;for(int rep=0;rep<9;rep++){for(int jj=0;jj<2;jj++){int j=(jj+rep)%2;uint64_t a=ns();for(unsigned i=0;i<iters;i++)f[j](p,w,h,out);times[j][rep]=(ns()-a)/(1000.0*iters);}wins+=times[1][rep]<times[0][rep];}for(int j=0;j<2;j++)qsort(times[j],9,sizeof(double),cmp);printf("%ux%u %-16s %.3f %.3f us, wins new %d/9\n",w,h,names[pat],times[0][4],times[1][4],wins);fflush(stdout);}
 return 0;
}
