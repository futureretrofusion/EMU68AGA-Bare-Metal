/* SPDX-License-Identifier: GPL-2.0-only
 * Experimental Pi4-only radio identification. Based on the PL011/pin
 * arrangement used by Astair86 AGA-STORM 1.124 tools/agaboot/bt.c.
 * No pairing, firmware patching, guest RAM, or radio power changes.
 * CPU1 only; fail closed if DT or UART ownership is not as expected. */
#include "frf_bt_hw.h"
#include "frf_bt_probe.h"
#include <string.h>
#include "support.h"
#include "devicetree.h"
#define GPIO 0xf2200000ull
#define UART 0xf2201000ull
#define DR 0x00u
#define ECR 0x04u
#define FR 0x18u
#define IBRD 0x24u
#define FBRD 0x28u
#define LCRH 0x2cu
#define CR 0x30u
#define IFLS 0x34u
#define IMSC 0x38u
#define ICR 0x44u
#define FSEL 0x0cu
#define PULL 0xecu
#define PIN_MASK 0xfffu
#define PULL_MASK 0xfu
uint32_t frf_bt_hw_status,frf_bt_hw_identity,frf_bt_hw_buffers,frf_bt_hw_detail;
static struct frf_bt_probe probe;
static uint32_t saved_fsel,saved_pull,saved_pull30,saved_uart[6];
static const unsigned offsets[]={CR,IBRD,FBRD,LCRH,IFLS,IMSC};
static uint32_t rd(uintptr_t a){uint32_t v=LE32(*(volatile uint32_t *)a);__asm__ volatile("dsb sy":::"memory");return v;}
static void wr(uintptr_t a,uint32_t v){*(volatile uint32_t *)a=LE32(v);__asm__ volatile("dsb sy":::"memory");}
static uint64_t now(void){uint64_t t;__asm__ volatile("isb; mrs %0,cntvct_el0":"=r"(t));return t;}
static void mask_write(uintptr_t a,uint32_t mask,uint32_t v){wr(a,(rd(a)&~mask)|(v&mask));}
static void set_status(unsigned st){__atomic_store_n(&frf_bt_hw_status,st,__ATOMIC_RELEASE);}
static int dt_ok(void){
 of_node_t *n=dt_find_node("/soc/serial@7e201000/bluetooth");
 if(!n)return 0;
 of_property_t *s=dt_find_property(n,"status");
 if(s&&(!s->op_value||!((s->op_length==5&&!memcmp(s->op_value,"okay",5))||(s->op_length==3&&!memcmp(s->op_value,"ok",3)))))return 0;
 n=dt_find_node("/soc/gpio@7e200000/uart0_pins");
 if(!n)return 0;
 of_property_t *pins=dt_find_property(n,"brcm,pins"),*fn=dt_find_property(n,"brcm,function");
 if(!pins||pins->op_length!=16||!fn||(fn->op_length!=4&&fn->op_length!=16))return 0;
 const uint32_t *p=pins->op_value,*f=fn->op_value;
 unsigned seen=0;
 for(unsigned i=0;i<4;i++){
  unsigned pin=BE32(p[i]);
  if(pin<30||pin>33||BE32(f[fn->op_length==4?0:i])!=7)return 0;
  seen|=1u<<(pin-30);
 }
 return seen==15;
}
static int get(void *unused,uint8_t *c){
 (void)unused;if(rd(UART+FR)&0x10)return 0;
 uint32_t v=rd(UART+DR);if(v&0xf00){wr(UART+ECR,0);return -1;}*c=v;return 1;
}
static int put(void *unused,uint8_t c){(void)unused;if(rd(UART+FR)&0x20)return 0;wr(UART+DR,c);return 1;}
static const struct frf_bt_io io={0,get,put};
static void restore(void){
 wr(UART+CR,0);wr(UART+LCRH,0);
 wr(UART+IBRD,saved_uart[1]);wr(UART+FBRD,saved_uart[2]);wr(UART+LCRH,saved_uart[3]);
 wr(UART+IFLS,saved_uart[4]);wr(UART+ICR,0x7ff);wr(UART+IMSC,saved_uart[5]);
 mask_write(GPIO+FSEL,PIN_MASK,saved_fsel);
 mask_write(GPIO+PULL,PULL_MASK,saved_pull);
 mask_write(GPIO+0xe8u,0xf0000000u,saved_pull30);
 wr(UART+CR,saved_uart[0]);
}
void frf_bt_hw_begin(void){
 if(__atomic_load_n(&frf_bt_hw_status,__ATOMIC_ACQUIRE)!=FRF_BT_HW_OFF)return;
 if(!dt_ok()){set_status(FRF_BT_HW_DT_REFUSED);return;}
 /* Refuse any enabled UART, nonempty RX/TX or busy transmitter.
  * No serial or Bluetooth takeover from another owner. */
 uint32_t fr=rd(UART+FR);
 if((rd(UART+CR)&1u)||(fr&8u)||!(fr&0x10u)||!(fr&0x80u)){
  set_status(FRF_BT_HW_UART_BUSY);return;
 }
 uint64_t hz;__asm__ volatile("mrs %0,cntfrq_el0":"=r"(hz));
 if(hz<1000000u||hz>1000000000u){set_status(FRF_BT_HW_FAILED);return;}
 saved_fsel=rd(GPIO+FSEL);saved_pull=rd(GPIO+PULL);saved_pull30=rd(GPIO+0xe8u);
 for(unsigned i=0;i<6;i++)saved_uart[i]=rd(UART+offsets[i]);
 wr(UART+CR,0);wr(UART+IMSC,0);wr(UART+LCRH,0);wr(UART+ICR,0x7ff);
 /* 48 MHz assumed, matching the donor's initial BCM2711 UART setup. */
 wr(UART+IBRD,26);wr(UART+FBRD,3);wr(UART+LCRH,0x70);
 mask_write(GPIO+0xe8u,0xf0000000u,0x10000000u); /* GPIO30 up, 31 none */
 mask_write(GPIO+PULL,PULL_MASK,4u); /* GPIO32 none, 33 up */
 mask_write(GPIO+FSEL,PIN_MASK,0xfffu);
 wr(UART+CR,0xc301u);
 if(!frf_bt_probe_start(&probe,now(),hz*3/4,hz/5)){
  restore();set_status(FRF_BT_HW_FAILED);return;
 }
 set_status(FRF_BT_HW_ACTIVE);
}
void frf_bt_hw_poll(void){
 if(__atomic_load_n(&frf_bt_hw_status,__ATOMIC_ACQUIRE)!=FRF_BT_HW_ACTIVE)return;
 frf_bt_probe_poll(&probe,&io,now(),16);
 if(probe.stage<FRF_BT_PROBE_READY)return;
 frf_bt_hw_identity=((uint32_t)probe.manufacturer<<16)|((uint32_t)probe.hci_version<<8)|probe.lmp_version;
 frf_bt_hw_buffers=((uint32_t)probe.acl_mtu<<16)|probe.acl_count;
 frf_bt_hw_detail=((uint32_t)probe.stage<<24)|((uint32_t)probe.hci.state<<16)|((uint32_t)probe.hci.status<<8)|probe.hci.rx.packets;
 restore();
 set_status(probe.stage==FRF_BT_PROBE_READY?FRF_BT_HW_READY:FRF_BT_HW_FAILED);
#ifdef FRF_BOOT_POST
 extern void frf_boot_post_devices(void);frf_boot_post_devices();
#endif
}
