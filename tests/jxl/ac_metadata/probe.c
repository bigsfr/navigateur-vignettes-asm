#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
typedef struct {void*g;uint64_t gn,bit;void*d;uint64_t dn;uint32_t w,h;int32_t*out;uint64_t cap;void*work;uint64_t wn;uint32_t precision,status;uint64_t next;int32_t*meta;uint64_t meta_cap;uint32_t count,tiles;uint64_t meta_next;} Args;
extern __attribute__((ms_abi)) int JxlVdcAcMetadata(Args*);
int main(int argc,char**argv){
 if(argc!=9)return 2;FILE*f=fopen(argv[1],"rb");if(!f)return 2;fseek(f,0,SEEK_END);long n=ftell(f);if(n<1||n>32*1024*1024)return 2;rewind(f);uint8_t*b=malloc(n);if(!b||fread(b,1,n,f)!=(size_t)n)return 2;
 size_t go=atoi(argv[2]),gn=atoi(argv[3]),bit=atoi(argv[4]),off=atoi(argv[5]),len=atoi(argv[6]);int w=atoi(argv[7]),h=atoi(argv[8]);
 if(go>n||gn>n-go||off>n||len>n-off||w<1||w>256||h<1||h>256)return 2;
 int32_t*out=calloc(w*h*3,4);void*work=calloc(1,32<<20);if(!out||!work)return 2;
 int32_t*meta=calloc(w*h*5,4); if(!meta)return 2; Args a={b+go,gn,bit,b+off,len,w,h,out,w*h*3,work,32<<20,0,0,0,meta,w*h*5,0,0,0};
 int r=JxlVdcAcMetadata(&a);
 fprintf(stderr,"rc %d precision %u detail %u next %llu\n",r,a.precision,a.status,(unsigned long long)a.next);
 fprintf(stderr,"count %u tiles %u meta_next %llu\n",a.count,a.tiles,(unsigned long long)a.meta_next);if(r){fwrite(out,4,w*h*3,stdout);fwrite(meta,4,2*a.count+2*a.tiles+w*h,stdout);}return 0;
}
