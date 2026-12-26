/* Host probe only: sizes reserved by the actual production full decoder path. */
#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>
extern uint64_t threadWorkCap[],threadPixCap[],threadFileBufCap[];
__attribute__((destructor)) static void print_caps(void){
 fprintf(stderr,"worker0 bytes work=%" PRIu64 " pixels=%" PRIu64 " input=%" PRIu64 "\n",threadWorkCap[0],threadPixCap[0],threadFileBufCap[0]);
}
