/* SPDX-License-Identifier: MPL-2.0
 * FRF: length-bounded USB configuration validation, no host ownership.
 */
#ifndef FRF_NEPTUNE_CONFIG_H
#define FRF_NEPTUNE_CONFIG_H
#include "FRF_NEPTUNE_USB_DESCRIPTOR_SCAN.h"
#include "FRF_USB_WIRE_LAYOUTS.h"
typedef struct {
 uint16_t total, interfaces, alternate, endpoints, unknown;
 uint8_t value, hid, msc, audio, hub, vendor;
} frf_nep_config_summary;
static inline int frf_nep_config_header(const uint8_t *raw,size_t actual,size_t capacity,uint16_t *total){
 if(!raw||!total||actual<9||capacity<9)return FRF_NEP_DESC_TRUNC;
 if(raw[0]<9||raw[1]!=FRF_NEP_UDT_CONFIGURATION||!raw[5])return FRF_NEP_DESC_MALFORMED;
 uint16_t n=frf_usb_read_le16(raw+2);
 if(n<raw[0])return FRF_NEP_DESC_MALFORMED;
 if(n>capacity)return FRF_NEP_DESC_TRUNC;
 *total=n;return FRF_NEP_DESC_OK;
}
static inline int frf_nep_config_scan(const uint8_t *raw,size_t actual,size_t capacity,frf_nep_config_summary *summary){
 if(!summary)return FRF_NEP_DESC_ARG;
 *summary=(frf_nep_config_summary){0};
 uint16_t total=0;int rc=frf_nep_config_header(raw,actual,capacity,&total);
 if(rc)return rc;
 frf_nep_desc_iter it={0};frf_nep_desc_view v={0};
 rc=frf_nep_desc_begin(&it,raw,actual,FRF_NEP_UDT_CONFIGURATION);
 if(rc)return rc;
 frf_nep_config_summary s={.total=total,.value=raw[5]};
 while((rc=frf_nep_desc_next(&it,&v))==FRF_NEP_DESC_OK){
  if(v.type==FRF_NEP_UDT_CONFIGURATION){if(v.offset)return FRF_NEP_DESC_MALFORMED;}
  else if(v.type==FRF_NEP_UDT_INTERFACE){
   if(v.alt){s.alternate++;continue;}
   s.interfaces++;
   switch(v.class_id){
    case FRF_NEP_HID_CLASSCODE: s.hid++;break;
    case 8: s.msc++;break;case 1:s.audio++;break;case 9:s.hub++;break;
    case 255:s.vendor++;break;
   }
  }else if(v.type==FRF_NEP_UDT_ENDPOINT){
   if(!v.in_interface)return FRF_NEP_DESC_MALFORMED;
   s.endpoints++;
  }else{s.unknown++;}
 }
 if(rc!=FRF_NEP_DESC_DONE)return rc;
 *summary=s;return FRF_NEP_DESC_OK;
}
#endif
