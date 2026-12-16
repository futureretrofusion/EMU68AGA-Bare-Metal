/* FRF bare-metal USB wire-format helpers, independent of Poseidon/Neptune ABI.
 * Standard USB 2.0 descriptor layouts / BOT CBW+CSW, all multi-byte fields
 * represented as byte arrays to avoid alignment and host-endian assumptions.
 * These structs are for decoding wire bytes, NOT Amiga IORequest structures.
 */
#ifndef FRF_USB_WIRE_LAYOUTS_H
#define FRF_USB_WIRE_LAYOUTS_H
#include <stdint.h>
#include <stddef.h>
static inline uint16_t frf_usb_read_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static inline uint32_t frf_usb_read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) |
           ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static inline void frf_usb_write_le16(uint8_t *p, uint16_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8);
}
static inline void frf_usb_write_le32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8);
    p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24);
}
struct frf_usb_setup_wire {
    uint8_t bm_request_type, b_request, w_value[2], w_index[2], w_length[2];
};
struct frf_usb_device_descriptor_wire {
    uint8_t b_length,b_descriptor_type,bcd_usb[2];
    uint8_t b_device_class,b_device_subclass,b_device_protocol,b_max_packet_size0;
    uint8_t id_vendor[2],id_product[2],bcd_device[2];
    uint8_t i_manufacturer,i_product,i_serial_number,b_num_configurations;
};
struct frf_usb_config_descriptor_wire {
    uint8_t b_length,b_descriptor_type,w_total_length[2],b_num_interfaces;
    uint8_t b_configuration_value,i_configuration,bm_attributes,b_max_power;
};
struct frf_usb_interface_descriptor_wire {
    uint8_t b_length,b_descriptor_type,b_interface_number,b_alternate_setting;
    uint8_t b_num_endpoints,b_interface_class,b_interface_subclass;
    uint8_t b_interface_protocol,i_interface;
};
struct frf_usb_endpoint_descriptor_wire {
    uint8_t b_length,b_descriptor_type,b_endpoint_address,bm_attributes;
    uint8_t w_max_packet_size[2],b_interval;
};
struct frf_usb_hid_descriptor_wire {
    uint8_t b_length,b_descriptor_type,bcd_hid[2],b_country_code;
    uint8_t b_num_descriptors,b_report_descriptor_type,w_report_descriptor_length[2];
};
struct frf_usb_bot_cbw_wire {
    uint8_t signature[4],tag[4],data_transfer_length[4];
    uint8_t bm_flags,b_lun,b_cb_length,cb[16];
};
struct frf_usb_bot_csw_wire {
    uint8_t signature[4],tag[4],data_residue[4],status;
};
struct frf_usb_hub_port_status_wire {
    uint8_t status[2],change[2];
};
_Static_assert(sizeof(struct frf_usb_setup_wire)==8, "USB setup must be 8 bytes");
_Static_assert(sizeof(struct frf_usb_device_descriptor_wire)==18, "USB device desc");
_Static_assert(sizeof(struct frf_usb_config_descriptor_wire)==9, "USB config desc");
_Static_assert(sizeof(struct frf_usb_interface_descriptor_wire)==9, "USB interface desc");
_Static_assert(sizeof(struct frf_usb_endpoint_descriptor_wire)==7, "USB endpoint desc");
_Static_assert(sizeof(struct frf_usb_hid_descriptor_wire)==9, "HID descriptor min");
_Static_assert(sizeof(struct frf_usb_bot_cbw_wire)==31, "BOT CBW");
_Static_assert(sizeof(struct frf_usb_bot_csw_wire)==13, "BOT CSW");
_Static_assert(sizeof(struct frf_usb_hub_port_status_wire)==4, "Hub port status");
#endif
