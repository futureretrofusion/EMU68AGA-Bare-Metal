#include <stdint.h>
#include "frf_services.h"
#include "frf_usb_boot.h"
volatile uint8_t frf_usb_host_start_allowed;
volatile uint8_t frf_usb_boot_ready;
volatile uint8_t frf_usb_mouse_present;
volatile uint8_t frf_usb_mouse_seen;
volatile uint8_t frf_usb_mouse_buttons;
void frf_services_usb_backend_state(uint32_t state) { (void)state; }
int frf_usb_boot_cpu1_scan(void) { return 0; }
int frf_usb_boot_cpu1_load(uint32_t index, void *dst, uint32_t capacity) { (void)index; (void)dst; (void)capacity; return 0; }
void frf_usb_boot_clear(void) {}
int frf_usb_boot_cpu1_read_physical_blocks(uint64_t lba, uint16_t count, void *dst) { (void)lba; (void)count; (void)dst; return 0; }
int frf_usb_boot_cpu1_read_hdf_blocks(uint32_t index, uint64_t lba, uint16_t count, void *dst) { (void)index; (void)lba; (void)count; (void)dst; return 0; }

/* R76: xHCI metadata for async, standalone Pi4 input worker.
 * Retained in RAM so boot success is not blocked by diagnostics. */
volatile uint32_t frf_sdlog_xhci_stage;
volatile uint32_t frf_sdlog_xhci_error;
volatile uint32_t frf_r76_usb_keyboard_count,frf_r76_usb_mouse_count;
volatile uint32_t frf_r76_usb_gamepad_count,frf_r76_usb_mass_count;
#if defined(FRF_BOOT_POST)
extern void frf_boot_post_devices(void);
#endif
void frf_post_usb_devices(unsigned kb,unsigned ms,unsigned gp,unsigned msc) {
    __atomic_store_n(&frf_r76_usb_keyboard_count,kb,__ATOMIC_RELEASE);
    __atomic_store_n(&frf_r76_usb_mouse_count,ms,__ATOMIC_RELEASE);
    __atomic_store_n(&frf_r76_usb_gamepad_count,gp,__ATOMIC_RELEASE);
    __atomic_store_n(&frf_r76_usb_mass_count,msc,__ATOMIC_RELEASE);
#if defined(FRF_BOOT_POST)
    frf_boot_post_devices();
#endif
}

/* The ports of Bluetooth pads (frf_bt/frf_bt.c). A USB gamepad has port 2 here; without one the first Bluetooth pad takes it. */
#ifdef FRF_PI4_BT
extern void aga_virtual_joy_set(int port, uint16_t joydat, int fire), aga_virtual_pad_buttons(int port, uint32_t buttons);
extern void frf_bt_republish(void);
static uint16_t order[2];
int frf_pad_order_port(uint16_t key)
{
    const int usb = __atomic_load_n(&frf_r76_usb_gamepad_count, __ATOMIC_ACQUIRE) != 0u;
    if (!key) return -1;
    if (order[0] == key) return usb ? 0 : 1;
    return order[1] == key && !usb ? 0 : -1;
}
int frf_pad_order_claim(uint16_t key)
{
    if (order[0] != key && order[1] != key) { if (!order[0]) order[0] = key; else if (!order[1]) order[1] = key; }
    return frf_pad_order_port(key);
}
void frf_pad_order_release(uint16_t key)
{
    if (!key || (order[0] != key && order[1] != key)) return;
    const int usb = __atomic_load_n(&frf_r76_usb_gamepad_count, __ATOMIC_ACQUIRE) != 0u;
    if (order[0] == key) order[0] = order[1];
    order[1] = 0;
    for (int port = 0; port < (usb ? 1 : 2); port++) { aga_virtual_joy_set(port, 0, 0); aga_virtual_pad_buttons(port, 0); }
    frf_bt_republish();
}
#endif
