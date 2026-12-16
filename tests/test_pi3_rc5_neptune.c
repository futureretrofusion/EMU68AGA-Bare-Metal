#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../machine/Emu68/src/frf_usb/neptune/frf_neptune_config.h"
int main(void){
 const uint8_t cfg[]={9,2,57,0,2,7,0,0x80,50,
 9,4,0,0,1,3,1,2,0,9,0x21,0x11,1,0,1,0x22,66,0,
 7,5,0x81,3,8,0,10,
 9,4,1,0,0,1,2,0,0,
 9,4,1,1,0,1,2,0,0,
 5,0x24,1,2,3};
 frf_nep_config_summary s;uint16_t total;
 assert(sizeof cfg==57);
 assert(!frf_nep_config_header(cfg,9,1024,&total)&&total==57);
 assert(!frf_nep_config_scan(cfg,sizeof cfg,1024,&s));
 assert(s.value==7&&s.interfaces==2&&s.alternate==1&&s.endpoints==1&&s.hid==1&&s.audio==1&&s.unknown==2);
 for(size_t i=0;i<sizeof cfg;i++)assert(frf_nep_config_scan(cfg,i,1024,&s)<0);
 assert(frf_nep_config_scan(cfg,sizeof cfg,56,&s)<0);
 unsigned mutations=0;uint8_t b[sizeof cfg];
 for(size_t i=0;i<sizeof cfg;i++)for(unsigned j=0;j<256;j++){
  memcpy(b,cfg,sizeof b);b[i]=j;
  int rc=frf_nep_config_scan(b,sizeof b,1024,&s);
  if(!rc)assert(s.total<=sizeof b&&s.value);
  mutations++;
 }
 memcpy(b,cfg,sizeof b);b[9]=0;assert(frf_nep_config_scan(b,sizeof b,1024,&s)<0);
 memcpy(b,cfg,sizeof b);b[9]=8;assert(frf_nep_config_scan(b,sizeof b,1024,&s)<0);
 memcpy(b,cfg,sizeof b);b[27]=6;assert(frf_nep_config_scan(b,sizeof b,1024,&s)<0);
 memcpy(b,cfg,sizeof b);b[5]=0;assert(frf_nep_config_scan(b,sizeof b,1024,&s)<0);
 printf("PASS: composite HID/audio, alternate setting, config value 7, %zu truncations, %u byte mutations\n",sizeof cfg,mutations);
}
