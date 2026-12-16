/* SPDX-License-Identifier: MPL-2.0
 * EMU68AGA: Neptune 6.3-derived USB descriptor iterator for bare-metal.
 * Protocol-only layer: no Poseidon/Neptune AmigaOS ABI or USB hardware ownership.
 * Unknown class/vendor descriptors are preserved as raw wire spans.
 */
#ifndef FRF_NEPTUNE_USB_DESCRIPTOR_SCAN_H
#define FRF_NEPTUNE_USB_DESCRIPTOR_SCAN_H
#include <stdint.h>
#include <stddef.h>
#include "FRF_NEPTUNE_USB_NUMBERS.h"
enum {
 FRF_NEP_DESC_OK=0,FRF_NEP_DESC_DONE=1,FRF_NEP_DESC_ARG=-1,
 FRF_NEP_DESC_TRUNC=-2,FRF_NEP_DESC_MALFORMED=-3
};
typedef struct {
 const uint8_t *data; size_t total; size_t offset;
 uint8_t interface_number, alt, class_id, subclass, protocol, in_interface;
} frf_nep_desc_iter;
typedef struct {
 const uint8_t *raw; size_t offset;
 uint8_t length,type,interface_number,alt,class_id,subclass,protocol,in_interface;
} frf_nep_desc_view;
static inline uint16_t frf_nep_le16(const uint8_t *p) {
 return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1]<<8));
}
static inline uint32_t frf_nep_le32(const uint8_t *p) {
 return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static inline int frf_nep_desc_begin(frf_nep_desc_iter *it,
                                     const uint8_t *raw,size_t received,
                                     uint8_t parent_type) {
 if(!it||!raw)return FRF_NEP_DESC_ARG;
 if(parent_type!=FRF_NEP_UDT_CONFIGURATION && parent_type!=FRF_NEP_UDT_BOS)return FRF_NEP_DESC_ARG;
 if(received<((parent_type==FRF_NEP_UDT_BOS)?5u:9u))return FRF_NEP_DESC_TRUNC;
 if(raw[1]!=parent_type)return FRF_NEP_DESC_MALFORMED;
 size_t minimum=(parent_type==FRF_NEP_UDT_BOS)?5u:9u;
 if(raw[0]<minimum)return FRF_NEP_DESC_MALFORMED;
 size_t total=frf_nep_le16(raw+2);
 if(total<raw[0])return FRF_NEP_DESC_MALFORMED;
 if(total>received)return FRF_NEP_DESC_TRUNC;
 it->data=raw;it->total=total;it->offset=0;it->in_interface=0;
 it->interface_number=0xff;it->alt=0;it->class_id=0;
 it->subclass=0;it->protocol=0;
 return FRF_NEP_DESC_OK;
}
static inline int frf_nep_desc_next(frf_nep_desc_iter *it,
                                    frf_nep_desc_view *view){
 if(!it||!view||!it->data)return FRF_NEP_DESC_ARG;
 if(it->offset>=it->total)return FRF_NEP_DESC_DONE;
 size_t rem=it->total-it->offset;
 if(rem<2)return FRF_NEP_DESC_TRUNC;
 const uint8_t *raw=it->data+it->offset;
 uint8_t len=raw[0],type=raw[1];
 if(len<2)return FRF_NEP_DESC_MALFORMED;
 if(len>rem)return FRF_NEP_DESC_TRUNC;
 if(type==FRF_NEP_UDT_INTERFACE) {
  if(len<9)return FRF_NEP_DESC_MALFORMED;
  it->in_interface=1;it->interface_number=raw[2];it->alt=raw[3];
  it->class_id=raw[5];it->subclass=raw[6];it->protocol=raw[7];
 } else if(type==FRF_NEP_UDT_ENDPOINT && len<7) {
  return FRF_NEP_DESC_MALFORMED;
 }
 *view=(frf_nep_desc_view){raw,it->offset,len,type,it->interface_number,it->alt,
                           it->class_id,it->subclass,it->protocol,it->in_interface};
 it->offset+=len;
 return FRF_NEP_DESC_OK;
}
#endif /* FRF_NEPTUNE_USB_DESCRIPTOR_SCAN_H */
