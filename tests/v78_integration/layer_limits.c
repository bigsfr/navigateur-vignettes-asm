/* True application test for the layer preview contract and global file cap. */
#define main profile_main
#include "../profile/probe.c"
#undef main
extern MS unsigned char *ScratchBuf(void*);
static void entry(uint8_t *e,const char *path){struct stat st;assert(!stat(path,&st));assert(strlen(path)<260);memset(e,0,384);strcpy((char*)e+32,path);p64(e,16,st.st_size);p64(e,24,ft(&st));p32(e,292,160);p32(e,296,generation);p32(e,4,TestRoute((char*)path));assert(g32(e,4)=='S');}
int main(int argc,char **argv){
 assert(argc==5);generation=scanGen=1;qpcFreq=1000000000;thumbSize=160;hLog=0;BuildExtHash();cacheReady=dcCacheReady=1;ProfileInit();
 snprintf(cacheDir,300,"%s/",argv[1]);unsigned char ref[160*160*4],save[160*160*4];FILE*f=fopen(argv[4],"rb");assert(f&&fread(ref,1,sizeof ref,f)==sizeof ref);fclose(f);
 uint8_t e[384];entry(e,argv[2]);struct B*b=TestDecode(e,0);assert(b&&b->w==160&&b->h==160&&g32(e,300)==1&&g32(e,336)=='P'&&!memcmp(ref,ScratchBuf(e)+32,sizeof ref));
 for(unsigned y=0;y<160;y++)for(unsigned x=0;x<160;x++){unsigned i=4*(y*160+x),a=ref[i+3],bg=176+48*((x/8^y/8)&1);for(unsigned c=0;c<3;c++)assert(b->p[i+c]==(ref[i+c]*a+bg*(255-a)+127)/255);assert(b->p[i+3]==255);}
 memcpy(save,b->p,sizeof save);TestStore(e);DeleteObject(b);b=TestDecode(e,0);assert(b&&g32(e,336)=='C'&&!memcmp(save,b->p,sizeof save));DeleteObject(b);
 entry(e,argv[3]);b=TestDecode(e,0);assert(b&&b->w==160&&b->h==160&&g32(e,336)=='P'&&g32(e,300)==1&&!memcmp(ref,ScratchBuf(e)+32,sizeof ref)&&!memcmp(save,b->p,sizeof save));
 assert(threadFileBufCap[0]==10485760);TestStore(e);DeleteObject(b);b=TestDecode(e,0);assert(b&&g32(e,336)=='C'&&!memcmp(save,b->p,sizeof save));DeleteObject(b);
 printf("PASS 3-layer ORA merged composite exact with transparent checker, warm exact; >64MiB well-formed ORA accepted selectively, buffer capped 10MiB\n");
 return 0;
}
