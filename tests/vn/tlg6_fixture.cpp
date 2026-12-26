// Development only. Build with the separate KiriKiri krt_tlg reference sources.
// Emits independently encoded, generated samples with an unambiguous BGRA oracle.
#include <krt/tlg/Tlg.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#include <string>
int main(int argc,char**argv){
 if(argc!=7)return 1;
 int w=atoi(argv[2]),h=atoi(argv[3]),a=atoi(argv[4]),p=atoi(argv[5]);bool wrapper=atoi(argv[6]);
 if(w<1||h<1||w>1024||h>1024)return 2;
 std::vector<uint8_t> rgb(w*h*4),image,back;
 unsigned seed=1234567;
 for(int y=0;y<h;y++)for(int x=0;x<w;x++)for(int c=0;c<4;c++){
   seed=1664525u*seed+1013904223u;
   uint8_t v=p==0?0:p==1?255:p==2?((x*37+y*53+c*47)&255):p==3?((seed>>24)&255):p==4?(x^y):((x/(c+1))*17+(y/(4-c))*41);
   rgb[(y*w+x)*4+c]=c==3&&!a?255:v;
 }
 krt::tlg::Tags tags;if(wrapper)tags.emplace_back("mode","alpha");std::string err;
 if(!krt::tlg::encodeTlg6(rgb.data(),w,h,a,tags,image,err))return 3;
 int dw=0,dh=0;if(!krt::tlg::decodeTlg(image.data(),image.size(),dw,dh,back,nullptr,nullptr,err)||dw!=w||dh!=h||back!=rgb)return 4;
 std::ofstream(argv[1],std::ios::binary).write((char*)image.data(),image.size());
 std::ofstream(std::string(argv[1])+".bgra",std::ios::binary).write((char*)rgb.data(),rgb.size());
}
