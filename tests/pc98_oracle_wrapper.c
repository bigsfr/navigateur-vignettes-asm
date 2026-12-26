#include <stdio.h>
#include <stdlib.h>
#include "recoil.h"
int main(int argc,char**argv){
 if(argc!=2)return 2;FILE*f=fopen(argv[1],"rb");if(!f)return 2;fseek(f,0,2);long n=ftell(f);rewind(f);
 unsigned char*b=malloc(n);if(fread(b,1,n,f)!=n)return 3;fclose(f);
 RECOIL*r=RECOIL_New();if(!RECOIL_Decode(r,argv[1],b,n))return 4;
 int w=RECOIL_GetWidth(r),h=RECOIL_GetHeight(r);const int*p=RECOIL_GetPixels(r);
 fwrite(&w,4,1,stdout);fwrite(&h,4,1,stdout);
 for(int i=0;i<w*h;i++){unsigned int px=p[i]|0xff000000;fwrite(&px,4,1,stdout);}RECOIL_Delete(r);free(b);return 0;
}
