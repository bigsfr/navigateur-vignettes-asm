#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define M __attribute__((ms_abi))
extern M int JxlVNaturalOrder(uint32_t,uint32_t,uint32_t*,uint64_t);
extern M int JxlVScatterOrder(void*);
struct A {uint32_t*nat,*lh;int32_t*scan,*out;uint32_t*scratch,count,cap;};
int main(int argc,char**argv){
 if(argc!=4)return 2;int x=atoi(argv[1]),y=atoi(argv[2]),mode=atoi(argv[3]);if(x<1||x>32||y<1||y>32)return 2;
 uint32_t n=64*x*y,*nat=calloc(n,4),*lh=calloc(n,4),*scratch=calloc(n,4);int32_t*scan=calloc(n,4),*out=calloc(n,4);
 if(!nat||!lh||!scratch||!scan||!out)return 2;
 if(!JxlVNaturalOrder(x,y,nat,n))return 3;
 if(mode==0){fwrite(nat,4,n,stdout);return 0;}
 if(fread(lh,4,n,stdin)!=n||fread(scan,4,n,stdin)!=n)return 2;
 struct A a={nat,mode==1?lh:NULL,scan,out,scratch,n,n};
 int rc=JxlVScatterOrder(&a);if(!rc)return 3;fwrite(out,4,n,stdout);return 0;
}
