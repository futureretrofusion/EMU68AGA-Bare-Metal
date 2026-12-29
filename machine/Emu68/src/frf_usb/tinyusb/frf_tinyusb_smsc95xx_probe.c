/* SPDX-License-Identifier: GPL-2.0-only
 * FRF Pi3B LAN9514 TinyUSB passive discovery; RC16 read-only hardware probe.
 * Physical Pi3B 0424:EC00 USB Ethernet controller is behind the LAN9514 hub.
 * This does NOT initialize the chip, enable RX/TX, read its MAC, or claim
 * that a SANA-II or IP network interface is online. All DWC2 work stays on
 * the pre-existing TinyUSB CPU1 task. No additional USB host stack.
 *
 * Hardware fact: LAN95xx READ_REGISTER vendor IN request 0xA1 with
 * bmRequestType=0xC0, wIndex=register, 4 LE response bytes.
 * Upstream reference: flype44/smsc95xx.class v0.17 (MPL-2.0),
 * rsta2/circle SMSC951x USB Ethernet, Microchip LAN9514 manual.
 */
#include <stdint.h>
#include <string.h>
#include "tusb.h"
#include "host/usbh_pvt.h"

#define FRF_LAN95_VID    0x0424u
#define FRF_LAN95_PID    0xec00u
#define FRF_LAN9500_PID  0x9500u
#define FRF_LAN7800_PID  0x7800u /* Pi3B+ LAN7515 Ethernet function */
#define FRF_LAN95_IDREV  0x0000u

extern void kprintf(const char *fmt,...);
extern void frf_post_native_usb_device_event(uint32_t,uint32_t,uint32_t,uint32_t);

struct frf_lan95_probe {
    uint8_t addr, itf, status, reserved;
    uint32_t id_rev, errors, attempted;
    uint8_t reg_data[64] __attribute__((aligned(64)));
};
static struct frf_lan95_probe lan95;

void frf_smsc95xx_probe_snapshot(uint32_t out[4]) {
    if (!out) return;
    out[0]=((uint32_t)lan95.status<<24)|((uint32_t)lan95.addr<<16)|lan95.itf;
    out[1]=lan95.id_rev;
    out[2]=lan95.errors;
    out[3]=lan95.attempted;
}

bool frf_lan95_init(void) {
    memset(&lan95,0,sizeof lan95);
    return true;
}
bool frf_lan95_deinit(void) { return true; }

uint16_t frf_lan95_open(uint8_t rhport,uint8_t addr,
    const tusb_desc_interface_t *itf, uint16_t remain) {
    (void)rhport;
    uint16_t vid=0,pid=0;
    if (!itf || remain < sizeof(tusb_desc_interface_t)) return 0;
    if (!tuh_vid_pid_get(addr,&vid,&pid) ||
        vid!=FRF_LAN95_VID ||
        (pid!=FRF_LAN95_PID && pid!=FRF_LAN9500_PID && pid!=FRF_LAN7800_PID) ||
        lan95.addr || itf->bAlternateSetting!=0 ||
        itf->bInterfaceNumber!=0) return 0;
    if (remain < sizeof(tusb_desc_interface_t) ||
        itf->bLength < sizeof(tusb_desc_interface_t)) return 0;

    uint16_t n=itf->bLength;
    uint8_t endpoints=0;
    const uint8_t *d=(const uint8_t*)itf;
    /* Consume the entire vendor network interface so HID and MSC continue
     * to see their original, unrelated interfaces. Do not open bulk
     * channels in this read-only detection candidate. */
    while ((uint32_t)n+2u<=remain) {
        const uint8_t size=d[n], kind=d[n+1];
        if (size<2u || (uint32_t)n+size>remain ||
            kind==TUSB_DESC_INTERFACE) break;
        if (kind==TUSB_DESC_ENDPOINT) ++endpoints;
        n=(uint16_t)(n+size);
    }
    if (endpoints<2u) return 0;
    lan95.addr=addr;
    lan95.itf=itf->bInterfaceNumber;
    lan95.status=1u;
    ++lan95.attempted;
    frf_post_native_usb_device_event(addr,((uint32_t)vid<<16)|pid,
            ((uint32_t)itf->bInterfaceClass<<24)|
            ((uint32_t)itf->bInterfaceSubClass<<16)|
            ((uint32_t)itf->bInterfaceProtocol<<8)|
            itf->bInterfaceNumber,4u);
    kprintf("[FRF-LAN95] Pi3B/B+ vendor USB Ethernet candidate %04x:%04x addr=%u endpoints=%u\n",
            vid,pid,addr,endpoints);
    return n;
}
static void smsc_id_done(tuh_xfer_t *xfer) {
    const uint8_t a=xfer->daddr;
    if (lan95.addr!=a) return;  /* hot-unplug during EP0 transfer */
    if (xfer->result==XFER_RESULT_SUCCESS && xfer->actual_len==4u) {
        lan95.id_rev=(uint32_t)lan95.reg_data[0] |
                     ((uint32_t)lan95.reg_data[1]<<8) |
                     ((uint32_t)lan95.reg_data[2]<<16) |
                     ((uint32_t)lan95.reg_data[3]<<24);
        lan95.status=3u;
        kprintf("[FRF-LAN95] READ_REG ID_REV=%08x on USB address %u (READ-ONLY)\n",
                lan95.id_rev,a);
    } else {
        lan95.status=0xe1u;
        ++lan95.errors;
        kprintf("[FRF-LAN95] ID_REV USB control xfer error result=%u len=%u\n",
                (unsigned)xfer->result,(unsigned)xfer->actual_len);
    }
    usbh_driver_set_config_complete(a,lan95.itf);
}
bool frf_lan95_set_config(uint8_t addr,uint8_t itf) {
    if (!lan95.addr || addr!=lan95.addr || itf!=lan95.itf)
        return false;
    const tusb_control_request_t req = {
        .bmRequestType=0xc0u,
        .bRequest=0xa1u,
        .wValue=0u,
        .wIndex=tu_htole16(FRF_LAN95_IDREV),
        .wLength=tu_htole16(4u)
    };
    tuh_xfer_t xfer={
        .daddr=addr,
        .ep_addr=0u,
        .setup=&req,
        .buffer=lan95.reg_data,
        .complete_cb=smsc_id_done,
        .user_data=0u
    };
    lan95.status=2u;
    if (!tuh_control_xfer(&xfer)) {
        lan95.status=0xe2u;
        ++lan95.errors;
        kprintf("[FRF-LAN95] could not queue ID_REV control read\n");
        usbh_driver_set_config_complete(addr,itf);
    }
    return true;
}
bool frf_lan95_xfer(uint8_t addr,uint8_t ep,xfer_result_t result,
                      uint32_t count) {
    (void)addr;(void)ep;(void)result;(void)count;
    /* No opened interrupt or bulk endpoint in passive-probe build. */
    return true;
}
void frf_lan95_close(uint8_t addr) {
    if (addr==lan95.addr) {
        kprintf("[FRF-LAN95] USB Ethernet unplugged, address=%u\n",addr);
        lan95.addr=0u;
        lan95.status=0u;
        lan95.id_rev=0u;
    }
}
const usbh_class_driver_t frf_lan95_probe_driver={
    "FRF-LAN-READONLY",frf_lan95_init,frf_lan95_deinit,frf_lan95_open,
    frf_lan95_set_config,frf_lan95_xfer,frf_lan95_close
};
