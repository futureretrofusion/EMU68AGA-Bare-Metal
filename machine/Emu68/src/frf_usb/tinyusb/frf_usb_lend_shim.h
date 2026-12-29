/* after TinyUSB's headers, in the files with our HID decoders */
#include "frf_usb_lend.h"
#define tuh_vid_pid_get(a,v,p)              (frf_lend_on?(bool)frf_lend_vid_pid(a,v,p):(tuh_vid_pid_get)(a,v,p))
#define tuh_descriptor_get_device_local(a,d) (frf_lend_on?(bool)frf_lend_device(a,d):(tuh_descriptor_get_device_local)(a,d))
#define tuh_hid_interface_protocol(a,i)     ((uint8_t)(frf_lend_on?frf_lend_protocol(i):(unsigned)(tuh_hid_interface_protocol)(a,i)))
#define tuh_hid_get_protocol(a,i)           ((uint8_t)(frf_lend_on?frf_lend_report_mode(i):(unsigned)(tuh_hid_get_protocol)(a,i)))
#define tuh_hid_receive_ready(a,i)          (!frf_lend_on && (tuh_hid_receive_ready)(a,i))
#define tuh_hid_receive_report(a,i)         (!frf_lend_on && (tuh_hid_receive_report)(a,i))
#define tuh_hid_set_protocol(a,i,p)         (!frf_lend_on && (tuh_hid_set_protocol)(a,i,p))
