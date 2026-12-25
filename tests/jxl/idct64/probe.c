#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
struct A {uint32_t w,h;float*in,*out,*tmp;uint64_t cap;};
extern __attribute__((ms_abi)) int JxlVIdctLarge(struct A*);
int main(int argc,char**argv){
 if(argc!=3)return 2;int w=atoi(argv[1]),h=atoi(argv[2]);if((w!=32&&w!=64)||(h!=32&&h!=64))return 2;
 int n=w*h;float *in=calloc(n,4),*out=calloc(n,4),*tmp=calloc(n,4);if(!in||!out||!tmp||fread(in,4,n,stdin)!=n)return 2;
 struct A a={w,h,in,out,tmp,n};if(!JxlVIdctLarge(&a))return 3;fwrite(out,4,n,stdout);return 0;
}
