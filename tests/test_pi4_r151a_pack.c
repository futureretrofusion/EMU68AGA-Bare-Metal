#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../machine/arm/frf_snap_pack.h"
int main(void){
 const size_t n=2u<<20;
 uint8_t *a=malloc(n),*b=malloc(n+n/128+2),*c=malloc(n);assert(a&&b&&c);
 for(size_t i=0;i<n;i++)a[i]=(i%4096<3000)?0:(uint8_t)(i*37u);
 size_t m=frf_snap_pack(a,n,b,n+n/128+2);
 assert(m&&m<n&&frf_snap_unpack(b,m,c,n)&&!memcmp(a,c,n));
 assert(!frf_snap_unpack(b,m-1,c,n));assert(!frf_snap_unpack(b,m,c,n-1));
 assert(!frf_snap_pack(a,n,b,1));
 uint8_t bad[]={128,0};assert(!frf_snap_unpack(bad,2,c,1));
 for(size_t k=1;k<=1024;k++){
   for(size_t i=0;i<k;i++)a[i]=(uint8_t)(i*17+k);
   size_t z=frf_snap_pack(a,k,b,k+k/128+2);assert(z);
   assert(frf_snap_unpack(b,z,c,k)&&!memcmp(a,c,k));
 }
 printf("PASS R151A: PackBits roundtrip 2 MiB and 1024 boundary sizes; truncation/overflow/control rejection; %zu bytes packed\n",m);
 free(a);free(b);free(c);
}
