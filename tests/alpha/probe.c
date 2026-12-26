#define main original_main
#include "../profile/probe.c"
#undef main
extern MS unsigned char *ThumbCheckerBgra(const unsigned char*,unsigned,unsigned,unsigned char*);
extern MS uint32_t ThumbAlphaMix4(const uint32_t*,unsigned,unsigned);
extern MS unsigned char *ScratchBuf(void*);
static unsigned char expected(unsigned char c,unsigned a,unsigned x,unsigned y){
 unsigned bg=176+48*((x/8^y/8)&1);return (c*a+bg*(255-a)+127)/255;
}
static void check(const unsigned char *raw,const unsigned char *display,unsigned w,unsigned h){
 for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
  const unsigned char*p=raw+4*(y*w+x); const unsigned char*d=display+4*(y*w+x);
  for(unsigned c=0;c<3;c++)if(d[c]!=expected(p[c],p[3],x,y)){fprintf(stderr,"checker mismatch %u,%u c%u raw=%u alpha=%u display=%u expected=%u\n",x,y,c,p[c],p[3],d[c],expected(p[c],p[3],x,y));abort();}
  assert(d[3]==255);
 }
}
static void units(void){
 unsigned char *s=malloc(262144),*d=malloc(262144),*copy=malloc(262144);
 for(unsigned w=1;w<=256;w++){
  unsigned h=1+w%19,n=w*h*4;
  for(unsigned i=0;i<n;i++)s[i]=rand();
  s[3]=0;memcpy(copy,s,n);assert(ThumbCheckerBgra(s,w,h,d)==d);check(s,d,w,h);assert(!memcmp(s,copy,n));
  for(unsigned i=3;i<n;i+=4)s[i]=255;memset(d,0x66,n);assert(ThumbCheckerBgra(s,w,h,d)==s);
  for(unsigned i=0;i<n;i++)assert(d[i]==0x66);
 }
 for(unsigned i=0;i<10000;i++){
  uint32_t p[4];for(unsigned j=0;j<4;j++)p[j]=(uint32_t)rand()^((uint32_t)rand()<<16);
  unsigned x=rand()%256,y=rand()%256,w[]={ (256-x)*(256-y),(256-x)*y,x*(256-y),x*y};
  uint64_t a=0,c[3]={0};for(unsigned j=0;j<4;j++){unsigned aw=(p[j]>>24)*w[j];a+=aw;for(unsigned k=0;k<3;k++)c[k]+=((p[j]>>(8*k))&255)*aw;}
  uint32_t e=(uint32_t)((a+32768)>>16)<<24;if(e)for(unsigned k=0;k<3;k++)e|=(uint32_t)((c[k]+a/2)/a)<<(8*k);
  assert(ThumbAlphaMix4(p,x,y)==e);
 }
 printf("256 geometries, immutable raw/copy-free opaque, 10000 premultiplied samples exact\n");
 memset(s,255,262144);uint64_t t=ns();for(unsigned i=0;i<2000;i++)ThumbCheckerBgra(s,256,256,d);double opaque=(ns()-t)/2000000.0;
 for(unsigned i=3;i<262144;i+=4)s[i]=128;t=ns();for(unsigned i=0;i<2000;i++)ThumbCheckerBgra(s,256,256,d);printf("checker 256x256 mean cloud opaque scan %.3f us, mixed %.3f us\n",opaque,(ns()-t)/2000000.0);
 free(s);free(d);free(copy);
}
int main(int argc,char**argv){
 setvbuf(stdout,NULL,_IONBF,0);assert(argc>=3);units();generation=scanGen=1;qpcFreq=1000000000;hLog=1;snprintf(cacheDir,300,"%s/",argv[1]);cacheReady=dcCacheReady=1;BuildExtHash();ProfileInit();
 for(unsigned ti=0;ti<3;ti++){thumbSize=(unsigned[]){64,160,256}[ti];
 for(int j=2;j<argc;j++){uint8_t e[384]={0};struct stat st;assert(!stat(argv[j],&st));strcpy((char*)e+32,argv[j]);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,thumbSize);p32(e,296,generation);p32(e,4,TestRoute(argv[j]));
 struct B*b=TestDecode(e,0);if(!b){printf("refusal %d detail %u\n",g32(e,348),g32(e,368));abort();}
 unsigned n=b->w*b->h*4,alpha=g32(e,300);unsigned char *raw=ScratchBuf(e)+32;
 unsigned amin=255,amax=0;for(unsigned i=3;i<n;i+=4){if(raw[i]<amin)amin=raw[i];if(raw[i]>amax)amax=raw[i];}
 printf("fixture %d target %u actual %ux%u semantic %u alpha %u..%u\n",j-2,thumbSize,b->w,b->h,alpha,amin,amax);
 if(alpha)check(raw,b->p,b->w,b->h);
 if(j==3||j==4){assert(alpha==1);unsigned y=b->h/2;
  const unsigned char*p=raw+4*(y*b->w+b->w/7);assert(p[0]==0&&p[1]==0&&p[2]==0&&p[3]==255);
  p=raw+4*(y*b->w+b->w/2);assert(p[0]==0&&p[1]==0&&p[2]==255&&p[3]==128);
 }
 if(strstr(argv[j],"reserved.tga"))assert(alpha==0);
 if(strstr(argv[j],"test.qoi")){assert(alpha==1&&amin==128&&amax==128);}

 if(ti==1&&j==2){FILE*f=fopen("alpha-display.bin","wb");assert(f);fwrite(b->p,1,n,f);fclose(f);f=fopen("alpha-raw.bin","wb");assert(f);fwrite(raw,1,n,f);fclose(f);}
 unsigned char*save=malloc(n);memcpy(save,b->p,n);unsigned char*r=malloc(n);memcpy(r,raw,n);TestStore(e);DeleteObject(b);
 p32(e,300,0);b=TestDecode(e,0);assert(b&&g32(e,336)=='C'&&g32(e,300)==alpha&&!memcmp(save,b->p,n)&&!memcmp(r,ScratchBuf(e)+32,n));DeleteObject(b);free(save);free(r);
 }}
 printf("cold/warm display + semantic flags + raw pixels identical\n");return 0;
}
