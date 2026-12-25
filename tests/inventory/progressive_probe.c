#define main inventory_main
#include "inventory_probe.c"
#undef main
#include <pthread.h>
#include <unistd.h>
#include <stdatomic.h>
uint64_t queueTicket;uint32_t queueCount,visStart,visEnd,windowGen;
extern MS int ClaimQueueIndex(void);extern MS void PublishQueueBounds(int,int);
static _Atomic int done;
typedef struct {uint32_t sw,sh,ow,oh;void*out,*work;uint64_t wc;uint32_t scale,fmt;uint64_t oc,need;uint32_t detail,other[15];} Info;
extern MS int DecodePngNative(const void*,uint64_t,uint32_t,Info*);
static unsigned char png[4096];static size_t pnglen;static void*work;static unsigned char out[256];
static void first_decode(void){Info z={0};z.out=out;z.work=work;z.wc=16<<20;z.oc=sizeof out;assert(DecodePngNative(png,pnglen,160,&z)==1&&z.sw==8&&z.sh==8&&z.ow==8&&z.oh==8);for(int j=0;j<64;j++)assert(!memcmp(out+4*j,"\0\0\xff\xff",4));}

static void*producer(void*p){char b[64];for(int i=0;i<19008;i++){snprintf(b,sizeof b,"C:\\synthetic\\%09d.bmp",i);AddFile(b,b,'B',i);if(i%512==0)usleep(3000);}atomic_store(&done,1);return NULL;}
int main(int argc,char**argv){assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f);pnglen=fread(png,1,sizeof png,f);fclose(f);assert(pnglen&&pnglen<sizeof png);work=malloc(16<<20);assert(work);reset();pthread_t th;double first=-1,decoded=-1,start=now();assert(!pthread_create(&th,NULL,producer,NULL));unsigned claims=0,last=0;uint8_t visited[19008]={0};
 while(!atomic_load(&done)||last!=count){uint32_t n=__atomic_load_n(&count,__ATOMIC_ACQUIRE);if(n!=last){PublishQueueBounds(0,n<64?n:64);last=n;}
  int ix=ClaimQueueIndex();if(ix>=0){assert((unsigned)ix<queueCount && (unsigned)ix<__atomic_load_n(&count,__ATOMIC_ACQUIRE));uint8_t*e=entries+(uint64_t)ix*ES;assert(g32(e,4)=='B'&&g32(e,16)==(unsigned)ix);if(!visited[ix]){visited[ix]=1;claims++;if(first<0){first=now()-start;first_decode();decoded=now()-start;}}}
  else usleep(100);
 }
 assert(!pthread_join(th,NULL));double end=now()-start;assert(count==19008&&first>=0&&decoded>=first&&decoded<end&&visited[0]);
 // Frozen ticket: appended count cannot expand queue until UI publishes.
 reset();add(1);PublishQueueBounds(0,1);assert(ClaimQueueIndex()==0);add(1);assert(queueCount==1&&ClaimQueueIndex()==-1);PublishQueueBounds(0,2);assert(ClaimQueueIndex()==0&&ClaimQueueIndex()==1&&ClaimQueueIndex()==-1);
 // Advance viewport to last item of large inventory, claim visible first including last.
 reset();add(19008);PublishQueueBounds(18976,19008);int i,got=0;for(int j=0;j<32;j++){i=ClaimQueueIndex();assert(i==18976+j);if(i==19007)got=1;}assert(got);selIndex=19007;char pathbuf[260];assert(InventoryCopySelectedPath(pathbuf)&&!strcmp(pathbuf,"C:\\synthetic\\000019007.bmp"));
 printf("progressive producer: first claimed %.3f ms, exact native PNG pixels %.3f ms vs completed inventory %.3f ms (simulated slow enumerator, not GDI paint), %u distinct claims; frozen count and last-item queue/selection OK\n",first,decoded,end,claims);
 munmap(entries,(uint64_t)MAX*ES);free(work);return 0;}
