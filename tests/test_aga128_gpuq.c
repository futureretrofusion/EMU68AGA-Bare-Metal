#include <assert.h>
#include <stdio.h>
#include "../machine/arm/aga_gpuq.h"
int main(void){struct gpuq q={0};gpuq_reset(&q);
assert(gpuq_target(&q,1,2,100)==0);
gpuq_present(&q,3);assert(gpuq_begin(&q,1,4,100,50)==0);
gpuq_show(&q,0,1,4,100);gpuq_present(&q,5);
assert(gpuq_begin(&q,1,6,100,50)==1);
gpuq_show(&q,1,1,7,100);gpuq_present(&q,8);
assert(gpuq_begin(&q,1,9,100,50)==-1);
assert(q.waited==1);
assert(gpuq_begin(&q,2,10,100,50)==0);
gpuq_present(&q,12);
assert(gpuq_begin(&q,2,100,100,50)==-1);
assert(q.dropped==1);
puts("PASS AGA-STORM 1.128 GPU queue test");return 0;}
