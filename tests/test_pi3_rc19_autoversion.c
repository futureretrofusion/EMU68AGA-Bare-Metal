#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "frf_pi3_build_version.h"
int main(void){
 assert(strcmp(FRF_PI3_RELEASE_VERSION,"1.128-Pi3 RC27")==0);
 assert(strcmp(FRF_PI3_RELEASE_NUMBER,"1.128")==0);
 assert(strcmp(FRF_PI3_RELEASE_RC,"RC19")==0);
 assert(strstr(FRF_PI3_RELEASE_MANIFEST,"AGA-STORM-1.128-SELECTIVE")!=0);
 puts("PASS: FRF Pi3 version generated consistently from machine/VERSION");
 return 0;
}
