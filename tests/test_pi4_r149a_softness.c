#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../machine/arm/aga_sharp.h"
int main(void) {
    unsigned n=0; uint32_t a[11],b[11];
    for(unsigned step=1;step<=65536;step+=13) {
        sharp_area_kernel(step,a); sharp_soft_kernel(step,0,b);
        assert(!memcmp(a,b,sizeof a));
        for(int s=0;s<=100;s+=10) {sharp_soft_kernel(step,s,b);assert(sharp_kernel_ok(b));n++;}
    }
    sharp_soft_kernel(32768,100,a);sharp_soft_kernel(32768,0,b);
    assert(memcmp(a,b,sizeof a));
    printf("PASS R149A: %u filter combinations, normalized phases, symmetry, exact zero-soft baseline\n",n);
}
