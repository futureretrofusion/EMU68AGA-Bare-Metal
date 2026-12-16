#include "tusb_config.h"
#include <stdio.h>
#if CFG_TUH_DEVICE_MAX != 16
#error "RC18 needs original device maximum unchanged"
#endif
#if CFG_TUH_DWC2_ENDPOINT_MAX < 20
#error "16 endpoint records cannot support three hubs, four devices, 5 HIDs plus MSC"
#endif
#if CFG_TUH_DWC2_ENDPOINT_MAX > 255
#error "DWC2 record index is uint8_t"
#endif
int main(void) {
  const unsigned hubs=3,devices=4,existing_hid=5,new_msc=3;
  const unsigned projected=2*hubs+devices+existing_hid+new_msc;
  if (CFG_TUH_DWC2_ENDPOINT_MAX<projected) return 1;
  printf("PASS RC18 DWC2 software endpoints=%u; RC16 load estimate=%u + MSC records=%u = %u; USB devices=%u\n",
         CFG_TUH_DWC2_ENDPOINT_MAX,2*hubs+devices+existing_hid,
         new_msc,projected,CFG_TUH_DEVICE_MAX);
  return 0;
}
