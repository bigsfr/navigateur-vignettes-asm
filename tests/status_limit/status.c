#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#define MS __attribute__((ms_abi))
extern void MS UpdateStatus(void);
extern uint32_t count,droppedCount,readyCount,failCount,blockedGen,activeDecode;
extern char szFmtStatusLimit[],szFmtStatus[],szFmtStatusBlocked[];
static char selected;
static char displayed[512];
int MS wsprintfA(char *out,const char *fmt,unsigned a,unsigned b,unsigned c,unsigned d){
    if(fmt==szFmtStatusLimit){selected='L'; return sprintf(out,fmt,a,b,c,d);}
    if(fmt==szFmtStatusBlocked){selected='B'; *out=0; return 0;}
    assert(fmt==szFmtStatus);selected='N';*out=0;return 0;
}
uint64_t MS GetTickCount64(void){return 0;}
int MS SetWindowTextA(uintptr_t hwnd,const char* text){(void)hwnd;strcpy(displayed,text);return 1;}
int main(void){
    count=16384; readyCount=50; failCount=3;
    UpdateStatus();assert(selected=='N');
    droppedCount=1; UpdateStatus();assert(selected=='L');assert(strstr(displayed,"16384 fichiers affiches, 1 ignores"));
    droppedCount=987654;UpdateStatus();assert(strstr(displayed,"987654 ignores"));
    blockedGen=1;activeDecode=1;UpdateStatus();assert(selected=='B');
    blockedGen=0;activeDecode=0;droppedCount=0;UpdateStatus();assert(selected=='N');
    puts("PASS: normal, one omitted, many omitted, blocked priority, return to normal");
}
