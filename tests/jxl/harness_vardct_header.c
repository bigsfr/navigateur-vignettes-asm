/* Header/TOC ONLY. No user image pixels are decoded or written. */
#define _GNU_SOURCE
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define MS __attribute__((ms_abi))
#define CAP (64+2048*16)
extern MS int JxlVarDctProbe(const uint8_t *,uint64_t,void *,uint64_t);
typedef struct {void *base,*ptr;size_t total,usable;} Guard;
static Guard guarded(size_t n,int mode) {
    size_t ps=(size_t)sysconf(_SC_PAGESIZE), usable=((n+ps-1)/ps)*ps;
    if(!usable)usable=ps;
    void *base=mmap(NULL,usable+2*ps,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(base==MAP_FAILED||mprotect((char*)base+ps,usable,PROT_READ|PROT_WRITE))exit(2);
    return (Guard){base,(char*)base+ps+(mode?0:usable-n),usable+2*ps,usable};
}
int main(int argc,char **argv){
    if(argc!=4)return 2;
    int mode=atoi(argv[2]);size_t cap=strtoull(argv[3],NULL,10);
    if((mode!=0&&mode!=1)||cap>CAP)return 2;
    struct rlimit a={256ULL<<20,256ULL<<20},cpu={3,3},core={0,0};
    setrlimit(RLIMIT_AS,&a);setrlimit(RLIMIT_CPU,&cpu);setrlimit(RLIMIT_CORE,&core);
    int fd=open(argv[1],O_RDONLY);struct stat st;
    if(fd<0||fstat(fd,&st)||st.st_size<0||st.st_size>32L*1024*1024)return 2;
    Guard in=guarded((size_t)st.st_size,mode),out=guarded(cap,mode);
    size_t pos=0;while(pos<(size_t)st.st_size){ssize_t n=read(fd,(char*)in.ptr+pos,(size_t)st.st_size-pos);if(n<=0)return 2;pos+=(size_t)n;}close(fd);
    if(mprotect((char*)in.base+sysconf(_SC_PAGESIZE),in.usable,PROT_READ))return 2;
    memset(out.ptr,0xaf,cap);
    int rc=JxlVarDctProbe(in.ptr,st.st_size,out.ptr,cap);
    const uint32_t *p=out.ptr;uint64_t start=0;
    if(cap>=64)memcpy(&start,p+10,8);
    printf("%d",rc);
    if(cap<CAP){
      for(size_t i=0;i<cap;i++)if(((uint8_t*)out.ptr)[i]!=0xaf)return 3;
    }else{
      /* A failed probe must never publish usable entry count. */
      if(rc!=1&&p[12]!=0)return 3;
      printf(" %u %u %u %u %u %u %u %u %llu %u %u",p[0],p[1],p[2],p[4],p[5],p[6],p[7],p[8],(unsigned long long)start,p[9],p[12]);
      if(p[12]>2048)return 3;
      if(rc==1){
        uint64_t prev=start;
        for(uint32_t i=0;i<p[12];i++){
          uint64_t e[2];memcpy(e,(uint8_t*)out.ptr+64+16*i,16);
          if(e[0]!=prev||e[1]>UINT64_MAX-prev)return 3;
          prev+=e[1];
          printf(" %llu:%llu",(unsigned long long)e[0],(unsigned long long)e[1]);
        }
      }
    }
    puts("");return 0;
}
