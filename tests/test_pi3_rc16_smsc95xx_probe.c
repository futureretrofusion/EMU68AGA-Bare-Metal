/* RC16 unit harness. Mock USB descriptor/control transport ONLY;
 * does not imply Pi3B wired Ethernet hardware was tested.
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "tusb.h"
#include "host/usbh_pvt.h"
extern const usbh_class_driver_t frf_lan95_probe_driver;
extern void frf_smsc95xx_probe_snapshot(uint32_t out[4]);
static unsigned vidpid=0x0424ec00u,control_sent,finished,events;
void kprintf(const char *fmt,...){(void)fmt;}
void frf_post_native_usb_device_event(uint32_t a,uint32_t v,uint32_t info,uint32_t category)
{assert(a==4 && (v==0x0424ec00u || v==0x04247800u) && category==4 && info);++events;}
bool tuh_vid_pid_get(uint8_t a,uint16_t *v,uint16_t *p)
{assert(a==4); *v=(uint16_t)(vidpid>>16);*p=(uint16_t)vidpid;return true;}
void usbh_driver_set_config_complete(uint8_t a,uint8_t i)
{assert(a==4 && i==0);++finished;}
bool tuh_control_xfer(tuh_xfer_t *x)
{
    ++control_sent;
    assert(x && x->daddr==4 && x->ep_addr==0 &&
           x->setup && x->setup->bmRequestType==0xc0 &&
           x->setup->bRequest==0xa1 &&
           tu_le16toh(x->setup->wIndex)==0x0000 &&
           tu_le16toh(x->setup->wLength)==4);
    uint8_t *buf=(uint8_t *)x->buffer;
    buf[0]=0x34;buf[1]=0x12;buf[2]=0x78;buf[3]=0x56;
    x->result=XFER_RESULT_SUCCESS;
    x->actual_len=4;
    x->complete_cb(x);
    return true;
}
int main(void)
{
    uint8_t desc[]={
      9,4,0,0,3,0xff,0,0,0,
      7,5,0x81,2,0x00,2,0,
      7,5,0x02,2,0x00,2,0,
      7,5,0x83,3,16,0,8
    };
    uint32_t d[4]={0};
    assert(frf_lan95_probe_driver.init());
    assert(!frf_lan95_probe_driver.open(0,4,0,0));
    assert(!frf_lan95_probe_driver.open(0,4,(tusb_desc_interface_t*)desc,2));
    vidpid=0x24040078u;
    assert(!frf_lan95_probe_driver.open(0,4,(tusb_desc_interface_t*)desc,sizeof desc));
    assert(!control_sent && !events);
    vidpid=0x0424ec00u;
    assert(frf_lan95_probe_driver.open(0,4,(tusb_desc_interface_t*)desc,sizeof desc)==sizeof desc);
    assert(events==1 && control_sent==0);
    assert(frf_lan95_probe_driver.set_config(4,0));
    assert(control_sent==1 && finished==1);
    frf_smsc95xx_probe_snapshot(d);
    assert((d[0]>>24)==3 && ((d[0]>>16)&255)==4 &&
           d[1]==0x56781234u && d[2]==0 && d[3]==1);
    frf_lan95_probe_driver.close(4);
    frf_smsc95xx_probe_snapshot(d);
    assert(d[0]==0 && d[1]==0);
    vidpid=0x04247800u;
    assert(frf_lan95_probe_driver.open(0,4,(tusb_desc_interface_t*)desc,sizeof desc)==sizeof desc);
    assert(frf_lan95_probe_driver.set_config(4,0));
    assert(control_sent==2 && finished==2 && events==2);
    frf_lan95_probe_driver.close(4);
    puts("PASS: Pi3B LAN9514 and Pi3B+ LAN7515 identification; Pi3B LAN9514 exact VID:PID match, ID_REV LE read, class complete, safe detach");
    return 0;
}
