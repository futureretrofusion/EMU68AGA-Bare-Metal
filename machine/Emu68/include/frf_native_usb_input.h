/* FRF bare-metal native USB input translation shared by Pi3 / Pi4 host adaptors.
 * USB lives on ARM CPU1; callbacks inject guest hardware-shaped input.
 * This module does NOT link AmigaOS, Poseidon, Circle or USB HID OS drivers. */
#ifndef FRF_NATIVE_USB_INPUT_H
#define FRF_NATIVE_USB_INPUT_H
#include <stdint.h>
void frf_native_usb_keyboard_report(const uint8_t report[8]);
void frf_native_usb_mouse_report(const uint8_t *report, unsigned len);
/* R144: report-mode mouse descriptor decoder. Returns zero for unsupported
   layouts; caller must leave the device in boot protocol in that case.
   Decoded report is four bytes: buttons, signed dx, signed dy, signed wheel. */
int frf_native_usb_mouse_set_descriptor_for(unsigned index,const uint8_t *desc,unsigned len);
int frf_native_usb_mouse_decode_for(unsigned index,const uint8_t *bytes,unsigned len,
                                    uint8_t normalized[4]);
/* R146-M3825: validate exact 0000:3825 descriptor before opting into
   6-byte mouse report mode. Every other mouse remains in boot protocol. */
int frf_native_usb_mouse_3825_report_ready_for(unsigned index,
             uint32_t vid,uint32_t pid,const uint8_t *desc,unsigned len);
extern volatile uint32_t frf_r144_wheel_up,frf_r144_wheel_down;
extern volatile uint32_t frf_r144_wheel_last,frf_r144_wheel_reports;
void frf_native_usb_pad_update(int x, int y, unsigned buttons, int hat);
void frf_native_usb_pad_release(void);
/* Pi3-compatible axes 2/3 + port2 POTGOR extra fire buttons. */
void frf_native_usb_pad_update_axes(int x,int y,int x2,int y2,unsigned buttons,int hat);
void frf_native_usb_pad_set_identity_for(unsigned index,uint32_t vid,uint32_t pid);
/* Private R166 HID mapping experiment. 1-based raw HID button positions;
   zero disables that Amiga fire button. Does not change Switch/ShanWan. */
int frf_native_usb_pad_set_profile_for(unsigned index,int invert_y,
                                      unsigned fire1,unsigned fire2,unsigned fire3);
extern volatile uint32_t frf_r166_pad_raw_buttons[8];
int frf_native_usb_pad_enable_shanwan_for(unsigned index);
int frf_native_usb_pad_enable_switchpro_for(unsigned index);
int frf_native_usb_pad_set_descriptor(const uint8_t *bytes, unsigned length);
int frf_native_usb_pad_set_descriptor_for(unsigned index,const uint8_t *bytes,unsigned length);
int frf_native_usb_pad_report(const uint8_t *bytes, unsigned length);
int frf_native_usb_pad_report_for(unsigned index,const uint8_t *bytes,unsigned length);

extern volatile uint32_t frf_native_usb_key_reports;
extern volatile uint32_t frf_native_usb_key_events;
extern volatile uint32_t frf_native_usb_mouse_reports;
extern volatile uint32_t frf_native_usb_pad_reports;
extern volatile uint32_t frf_native_usb_arm_reset_pending;
extern volatile uint32_t frf_native_usb_pad_resync_pending;
extern volatile uint32_t frf_native_usb_arm_reset_count;
/* CPU1 producer, core3 consumer: host OSD events never enter guest CIA. */
enum { FRF_OSD_TOGGLE=1, FRF_OSD_UP, FRF_OSD_DOWN, FRF_OSD_LEFT, FRF_OSD_RIGHT, FRF_OSD_SELECT, FRF_OSD_CLOSE };
void frf_native_usb_osd_allow(int on);
void frf_native_usb_osd_active(int on);
unsigned frf_native_usb_osd_pop(void);
#endif
