import pathlib,sys,subprocess,psutil,time,statistics,os
import argparse
ap=argparse.ArgumentParser();ap.add_argument('--fixtures',type=pathlib.Path,required=True);ap.add_argument('--nasm',required=True);ap.add_argument('--vc',type=pathlib.Path,required=True);ap.add_argument('--sdk',type=pathlib.Path,required=True);ap.add_argument('--sdk-version',required=True);ap.add_argument('--work',type=pathlib.Path,required=True);a=ap.parse_args()
ROOT=pathlib.Path(__file__).resolve().parents[3];d=a.work.resolve();assert d.is_dir();sys.path.insert(0,str(ROOT/'tests'/'jxl'));import test_v56 as h
t=d/'bench-pc';t.mkdir(exist_ok=True)
asm=h.HARNESS_ASM.replace('section .note.GNU-stack noalloc noexec nowrite progbits','').replace('%include "jxl.inc"','%define JXL_DC_PREVIEW_EXPERIMENT 1\n%include "jxl_vardct_native.inc"\n%include "jxl.inc"')
(t/'probe.asm').write_text(asm,encoding='ascii')
(t/'probe.c').write_text(r'''
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
extern int DecodeJxlNative(void*,uint64_t,uint32_t,void*);
int main(int argc,char **argv){
 if(argc!=4)return 2; FILE *f=fopen(argv[1],"rb");if(!f)return 2;fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);void *src=malloc(n);if(!src||fread(src,1,n,f)!=n)return 2;fclose(f);
 void *out=VirtualAlloc(NULL,4<<20,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE),*work=VirtualAlloc(NULL,32<<20,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);if(!out||!work)return 2;
 uint64_t info[16]={0};info[2]=(uintptr_t)out;info[3]=(uintptr_t)work;info[4]=32<<20;info[6]=4<<20;
 if(DecodeJxlNative(src,n,atoi(argv[2]),info)!=1||((uint32_t*)info)[24]!=0x4a584c44)return 3;
 size_t size=(size_t)((uint32_t*)info)[2]*((uint32_t*)info)[3]*4;f=fopen(argv[3],"wb");if(!f||fwrite(out,1,size,f)!=size)return 2;fclose(f);return 0;
}
''')
n=a.nasm;vc=a.vc;sdk=a.sdk;ver=a.sdk_version
subprocess.run([n,'-f','win64','-I',str(ROOT)+'\\',str(t/'probe.asm'),'-o',str(t/'wrapper.obj')],check=True)
inc=[vc/'include']+[sdk/'Include'/ver/i for i in ['ucrt','shared','um']]
lib=[vc/'lib'/'x64']+[sdk/'Lib'/ver/i/'x64' for i in ['ucrt','um']]
env=dict(os.environ);env['PATH']=str(vc/'bin'/'Hostx64'/'x64')+';'+env['PATH']
subprocess.run([str(vc/'bin'/'Hostx64'/'x64'/'cl.exe'),'/nologo','/O2','/W0','/Fe:'+str(t/'bench.exe'),'/Fo:'+str(t/'probe.obj')]+['/I'+str(i) for i in inc]+[str(t/'probe.c'),str(t/'wrapper.obj'),'/link']+['/LIBPATH:'+str(i) for i in lib],check=True,env=env,cwd=t)
def measure(c):
 start=time.perf_counter();p=subprocess.Popen(c,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL);proc=psutil.Process(p.pid);peak=0
 while p.poll() is None:
  try:peak=max(peak,proc.memory_info().peak_wset)
  except (psutil.NoSuchProcess,psutil.AccessDenied):pass
  time.sleep(.005)
 assert p.returncode==0
 return (time.perf_counter()-start)*1000,peak/1048576
print('PC background CPU snapshot',psutil.cpu_percent(interval=.5),flush=True)
for fn,w,hh in [('synthetic-4k-e7-d4.jxl',256,144),('synthetic-detail-4k-d4.jxl',256,144),('synthetic-text-1080-nopatches-d4.jxl',160,90)]:
 cmd_a=[str(t/'bench.exe'),str(a.fixtures/fn),str(w),str(t/'native.raw')];cmd_b=['ffmpeg','-v','error','-y','-i',str(a.fixtures/fn),'-vf',f'scale={w}:{hh}:flags=area','-f','rawvideo','-pix_fmt','bgra',str(t/'ref.raw')]
 A=[];B=[]
 for i in range(5):
  if i%2:B.append(measure(cmd_b));A.append(measure(cmd_a))
  else:A.append(measure(cmd_a));B.append(measure(cmd_b))
 print(fn,w,'native med ms,peakMiB',tuple(round(statistics.median(x),2) for x in zip(*A)),'reference',tuple(round(statistics.median(x),2) for x in zip(*B)),flush=True)
