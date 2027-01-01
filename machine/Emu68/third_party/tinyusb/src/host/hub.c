/*
 * SPDX-FileCopyrightText: Copyright (c) 2019 Ha Thach (tinyusb.org)
 * SPDX-License-Identifier: MIT
 *
 * This file is part of the TinyUSB stack.
 */

#include "tusb_option.h"

#if (CFG_TUH_ENABLED && CFG_TUH_HUB)

#include "hcd.h"
#include "usbh.h"
#include "usbh_pvt.h"
#include "hub.h"

// Debug level, TUSB_CFG_DEBUG must be at least this level for debug message
#define HUB_DEBUG   2
#define TU_LOG_DRV(...)   TU_LOG(HUB_DEBUG, __VA_ARGS__)

// consecutive failed status-change polls before the hub or a port status is read directly
#define HUB_POLL_FAIL_THRESHOLD  3

//--------------------------------------------------------------------+
// MACRO CONSTANT TYPEDEF
//--------------------------------------------------------------------+
typedef struct {
  uint8_t itf_num;
  uint8_t ep_in;

  // from hub descriptor
  uint8_t bNbrPorts;
  uint8_t bPwrOn2PwrGood_2ms; // port power on to good, in 2ms unit
  // uint16_t wHubCharacteristics;
  bool mtt;

  uint8_t poll_failed_count; // consecutive failed status-change interrupt polls
  uint8_t recover_port;      // last status read by the recovery: 0 = hub, 1..bNbrPorts = port
  uint8_t initial_scan_port; // one-shot, sequential port scan after power-good
  uint8_t status_bytes;      // width of hub change bitmap (ports 0..bNbrPorts)
} hub_interface_t;

typedef struct {
  TUH_EPBUF_DEF(status_change, 4); // interrupt endpoint
  TUH_EPBUF_DEF(ctrl_buf, CFG_TUH_HUB_BUFSIZE);
} hub_epbuf_t;

static hub_interface_t hub_itfs[CFG_TUH_HUB];
CFG_TUH_MEM_SECTION static hub_epbuf_t hub_epbufs[CFG_TUH_HUB];


TU_ATTR_ALWAYS_INLINE static inline hub_interface_t* get_hub_itf(uint8_t daddr) {
  return &hub_itfs[daddr-1-CFG_TUH_DEVICE_MAX];
}

TU_ATTR_ALWAYS_INLINE static inline hub_epbuf_t* get_hub_epbuf(uint8_t daddr) {
  return &hub_epbufs[daddr-1-CFG_TUH_DEVICE_MAX];
}

// last port GET_STATUS response, kept in ctrl_buf until the next data-stage request to this hub
TU_ATTR_ALWAYS_INLINE static inline const hub_port_status_response_t* get_port_status(uint8_t daddr) {
  return (const hub_port_status_response_t*) (uintptr_t) get_hub_epbuf(daddr)->ctrl_buf;
}

#if CFG_TUSB_DEBUG >= HUB_DEBUG
static char const* const _hub_feature_str[] = {
  [HUB_FEATURE_PORT_CONNECTION          ] = "PORT_CONNECTION",
  [HUB_FEATURE_PORT_ENABLE              ] = "PORT_ENABLE",
  [HUB_FEATURE_PORT_SUSPEND             ] = "PORT_SUSPEND",
  [HUB_FEATURE_PORT_OVER_CURRENT        ] = "PORT_OVER_CURRENT",
  [HUB_FEATURE_PORT_RESET               ] = "PORT_RESET",
  [HUB_FEATURE_PORT_POWER               ] = "PORT_POWER",
  [HUB_FEATURE_PORT_LOW_SPEED           ] = "PORT_LOW_SPEED",
  [HUB_FEATURE_PORT_CONNECTION_CHANGE   ] = "PORT_CONNECTION_CHANGE",
  [HUB_FEATURE_PORT_ENABLE_CHANGE       ] = "PORT_ENABLE_CHANGE",
  [HUB_FEATURE_PORT_SUSPEND_CHANGE      ] = "PORT_SUSPEND_CHANGE",
  [HUB_FEATURE_PORT_OVER_CURRENT_CHANGE ] = "PORT_OVER_CURRENT_CHANGE",
  [HUB_FEATURE_PORT_RESET_CHANGE        ] = "PORT_RESET_CHANGE",
  [HUB_FEATURE_PORT_TEST                ] = "PORT_TEST",
  [HUB_FEATURE_PORT_INDICATOR           ] = "PORT_INDICATOR",
};
#endif

//--------------------------------------------------------------------+
// HUB
//--------------------------------------------------------------------+
/* Form USB hub class requests in ON-WIRE little-endian layout, even on
 * AArch64 BIG-ENDIAN EMU68AGA. R10 had a second flaw: the class SET_PORT_POWER
 * request sent hub port 1 as wire index 0x0100 (256), not port 1. */
tusb_control_request_t frf_hub_make_port_feature_request(uint8_t hub_port,
                                                          uint8_t feature,
                                                          uint8_t request) {
  tusb_control_request_t const setup = {
    .bmRequestType = (uint8_t)(0x20u | (hub_port ? 0x03u : 0u)),
    .bRequest = request,
    .wValue = tu_htole16((uint16_t)feature),
    .wIndex = tu_htole16((uint16_t)hub_port),
    .wLength = 0u
  };
  return setup;
}

bool hub_port_clear_feature(uint8_t hub_addr, uint8_t hub_port, uint8_t feature,
                            tuh_xfer_cb_t complete_cb, uintptr_t user_data) {
  tusb_control_request_t const request =
    frf_hub_make_port_feature_request(hub_port, feature, HUB_REQUEST_CLEAR_FEATURE);

  tuh_xfer_t xfer = {
    .daddr       = hub_addr,
    .ep_addr     = 0,
    .setup       = &request,
    .buffer      = NULL,
    .complete_cb = complete_cb,
    .user_data   = user_data
  };

  TU_LOG_DRV("HUB Clear Feature: %s, addr = %u port = %u\r\n", _hub_feature_str[feature], hub_addr, hub_port);
  TU_ASSERT(tuh_control_xfer(&xfer));
  return true;
}

bool hub_port_set_feature(uint8_t hub_addr, uint8_t hub_port, uint8_t feature,
                          tuh_xfer_cb_t complete_cb, uintptr_t user_data) {
  tusb_control_request_t const request =
    frf_hub_make_port_feature_request(hub_port, feature, HUB_REQUEST_SET_FEATURE);

  tuh_xfer_t xfer = {
    .daddr       = hub_addr,
    .ep_addr     = 0,
    .setup       = &request,
    .buffer      = NULL,
    .complete_cb = complete_cb,
    .user_data   = user_data
  };

  TU_LOG_DRV("HUB Set Feature: %s, addr = %u port = %u\r\n", _hub_feature_str[feature], hub_addr, hub_port);
  TU_ASSERT(tuh_control_xfer(&xfer));
  return true;
}

tusb_control_request_t frf_hub_make_status_request(uint8_t hub_port) {
  const tusb_control_request_t setup = {
    .bmRequestType = (uint8_t)(0xa0u | (hub_port ? 0x03u : 0u)),
    .bRequest = HUB_REQUEST_GET_STATUS,
    .wValue = 0u,
    .wIndex = tu_htole16((uint16_t)hub_port),
    .wLength = tu_htole16(4u)
  };
  return setup;
}

tusb_control_request_t frf_hub_make_descriptor_request(void) {
  const tusb_control_request_t setup = {
    .bmRequestType = 0xa0u,
    .bRequest = HUB_REQUEST_GET_DESCRIPTOR,
    .wValue = tu_htole16(0x2900u),
    .wIndex = 0u,
    .wLength = tu_htole16(sizeof(hub_desc_cs_t))
  };
  return setup;
}

bool hub_port_get_status(uint8_t hub_addr, uint8_t hub_port, void* resp,
                         tuh_xfer_cb_t complete_cb, uintptr_t user_data) {
  tusb_control_request_t const request=frf_hub_make_status_request(hub_port);

  tuh_xfer_t xfer = {
    .daddr       = hub_addr,
    .ep_addr     = 0,
    .setup       = &request,
    .buffer      = (hub_port != 0) ? get_hub_epbuf(hub_addr)->ctrl_buf : resp,
    .complete_cb = complete_cb,
    .user_data   = user_data
  };

  TU_LOG_DRV("HUB Get Port Status: addr = %u port = %u\r\n", hub_addr, hub_port);
  TU_VERIFY(tuh_control_xfer(&xfer));
  return true;
}

bool hub_port_get_status_local(uint8_t hub_addr, uint8_t hub_port, hub_port_status_response_t* resp) {
  (void) hub_port;
  *resp = *get_port_status(hub_addr);
  return true;
}

//--------------------------------------------------------------------+
// CLASS-USBH API (don't require to verify parameters)
//--------------------------------------------------------------------+
bool hub_init(void) {
  tu_memclr(hub_itfs, sizeof(hub_itfs));
  return true;
}

bool hub_deinit(void) {
  return true;
}

uint16_t hub_open(uint8_t rhport, uint8_t dev_addr, const tusb_desc_interface_t *itf_desc, uint16_t max_len) {
  (void)rhport;
  TU_VERIFY(TUSB_CLASS_HUB == itf_desc->bInterfaceClass && 0 == itf_desc->bInterfaceSubClass, 0);

  const uint16_t itf_ep_len = sizeof(tusb_desc_interface_t) + sizeof(tusb_desc_endpoint_t);
  uint16_t       drv_len    = itf_ep_len;
  TU_ASSERT(drv_len <= max_len, 0);

  hub_interface_t             *p_hub        = get_hub_itf(dev_addr);
  const tusb_desc_interface_t *desc_itf_use = itf_desc; // interface to use for endpoint open

  // Check device descriptor for MTT hub (bDeviceProtocol == 2)
  // MTT hub has 2 alt settings: alt 0 is STT (protocol 1), alt 1 is MTT (protocol 2)
  // Consume both alt settings and use alt setting 1 for endpoint
  tusb_desc_device_t desc_dev;
  if (tuh_descriptor_get_device_local(dev_addr, &desc_dev) && desc_dev.bDeviceProtocol == HUB_PROTOCOL_HIGH_SPEED_MTT) {
    drv_len += itf_ep_len;
    TU_ASSERT(drv_len <= max_len, 0);
    const tusb_desc_interface_t *desc_alt1 = (const tusb_desc_interface_t *)((const uint8_t *)itf_desc + itf_ep_len);
    TU_ASSERT(desc_alt1->bDescriptorType == TUSB_DESC_INTERFACE && desc_alt1->bInterfaceClass == TUSB_CLASS_HUB &&
                desc_alt1->bInterfaceProtocol == HUB_PROTOCOL_HIGH_SPEED_MTT,
              0);
    p_hub->mtt   = true;
    desc_itf_use = desc_alt1;
  }

  // Interrupt Status endpoint
  const tusb_desc_endpoint_t *desc_ep = (const tusb_desc_endpoint_t *)tu_desc_next(desc_itf_use);
  TU_ASSERT(TUSB_DESC_ENDPOINT == desc_ep->bDescriptorType && TUSB_XFER_INTERRUPT == desc_ep->bmAttributes.xfer, 0);
  TU_ASSERT(tuh_edpt_open(dev_addr, desc_ep), 0);

  p_hub->itf_num = itf_desc->bInterfaceNumber;
  p_hub->ep_in   = desc_ep->bEndpointAddress;

  return drv_len;
}

void hub_close(uint8_t dev_addr) {
  TU_VERIFY(dev_addr > CFG_TUH_DEVICE_MAX, );
  hub_interface_t* p_hub = get_hub_itf(dev_addr);

  if (p_hub->ep_in) {
    TU_LOG_DRV("  HUB close addr = %d\r\n", dev_addr);
    tu_memclr(p_hub, sizeof( hub_interface_t));
  }
}

bool hub_edpt_status_xfer(uint8_t daddr) {
  hub_interface_t* p_hub = get_hub_itf(daddr);
  hub_epbuf_t* p_epbuf = get_hub_epbuf(daddr);

  TU_VERIFY(p_hub->ep_in != 0); // closed
  TU_VERIFY(usbh_edpt_claim(daddr, p_hub->ep_in));
  // USB hub interrupt bitmap is ceil((number_of_ports+1) / 8), not always 1 byte.
  if (!usbh_edpt_xfer(daddr, p_hub->ep_in, p_epbuf->status_change, p_hub->status_bytes)) {
    usbh_edpt_release(daddr, p_hub->ep_in);
    return false;
  }

  return true;
}

//--------------------------------------------------------------------+
// Set Configure
//--------------------------------------------------------------------+
static void config_set_port_power (tuh_xfer_t* xfer);
static void config_port_power_complete (tuh_xfer_t* xfer);
static void config_get_hub_descriptor(tuh_xfer_t* xfer);
static void hub_scan_next(uintptr_t);
static void hub_scan_status(tuh_xfer_t*);
static void hub_scan_cleared(tuh_xfer_t*);
extern void frf_pi3_hub_scan_trace(uint8_t,uint8_t,uint16_t,uint16_t);

bool hub_set_config(uint8_t daddr, uint8_t itf_num) {
  hub_interface_t* p_hub = get_hub_itf(daddr);
  TU_ASSERT(itf_num == p_hub->itf_num);

  if (p_hub->mtt) {
    // Set Alternate Setting 1 for MTT hub
    TU_ASSERT(tuh_interface_set(daddr, itf_num, 1, config_get_hub_descriptor, 0));
  } else {
    tuh_xfer_t xfer;
    xfer.daddr     = daddr;
    xfer.ep_addr   = 0;
    xfer.user_data = 0;
    config_get_hub_descriptor(&xfer);
  }

  return true;
}

static void config_get_hub_descriptor(tuh_xfer_t* xfer) {
  tusb_control_request_t const request=frf_hub_make_descriptor_request();

  xfer->setup       = &request;
  xfer->buffer      = get_hub_epbuf(xfer->daddr)->ctrl_buf;
  xfer->complete_cb = config_set_port_power;

  TU_ASSERT(tuh_control_xfer(xfer), );
}

static void config_set_port_power (tuh_xfer_t* xfer) {
  TU_ASSERT(XFER_RESULT_SUCCESS == xfer->result, );

  uint8_t const daddr = xfer->daddr;
  hub_interface_t* p_hub = get_hub_itf(daddr);
  hub_epbuf_t* p_epbuf = get_hub_epbuf(daddr);

  // only use the number of ports in the hub descriptor
  hub_desc_cs_t const* desc_hub = (hub_desc_cs_t const*) p_epbuf->ctrl_buf;
  p_hub->bNbrPorts = desc_hub->bNbrPorts;
  p_hub->bPwrOn2PwrGood_2ms = desc_hub->bPwrOn2PwrGood;
  // The existing TinyUSB endpoint buffer reserves four bytes for hub change
  // bits, sufficient for up to 31 ports, with bit zero for hub status.
  TU_ASSERT(p_hub->bNbrPorts >= 1u && p_hub->bNbrPorts <= 31u, );
  p_hub->status_bytes = (uint8_t)((p_hub->bNbrPorts + 8u) / 8u);

  // May need to GET_STATUS

  // Set Port Power to be able to detect connection, starting with port 1
  uint8_t const hub_port = 1;
  hub_port_set_feature(daddr, hub_port, HUB_FEATURE_PORT_POWER, config_port_power_complete, 0);
}

static void config_port_power_complete (tuh_xfer_t* xfer) {
  uint8_t const daddr = xfer->daddr;
  hub_interface_t* p_hub = get_hub_itf(daddr);
  if (!p_hub->ep_in) return; // hub unplugged meanwhile
  // FRF RC55: one port that refuses its power request does not cost the hub's other ports

  uint8_t const current_port=(uint8_t)tu_le16toh(xfer->setup->wIndex);
  if (current_port == p_hub->bNbrPorts) {
    // Enumeration of devices connected before hub power-up can otherwise
    // miss its port-change event, especially on Pi3B/B+ and external hubs.
    // Wait for the hub's descriptor-defined power-good delay, then perform
    // serialized GET_STATUS on each downstream port before starting IRQ polls.
    p_hub->initial_scan_port = 0;
    const uint32_t settle_ms = (uint32_t)p_hub->bPwrOn2PwrGood_2ms * 2u + 25u;
    if (!usbh_defer_func_ms_async(settle_ms, hub_scan_next, daddr)) {
      // Do not strand hub configuration if the defer queue is full.
      if (!hub_edpt_status_xfer(daddr)) TU_MESS_FAILED();
      usbh_driver_set_config_complete(daddr, p_hub->itf_num);
    }
  } else {
    // power next port
    uint8_t const hub_port = (uint8_t)(current_port + 1u);
    hub_port_set_feature(daddr, hub_port, HUB_FEATURE_PORT_POWER, config_port_power_complete, 0);
  }
}

// One-shot powered-port scan. Works for both Pi3B/B+ internal hubs and
// external multiport hubs. The hub's EP0 is shared, so only one status/clear
// request may be outstanding at any time. Normal interrupt polling starts only
// after scanning all ports. Device attach events use the existing TinyUSB
// enumerator and therefore do not bypass TT/split transaction handling.
static void hub_scan_finish(uint8_t daddr) {
  hub_interface_t* h = get_hub_itf(daddr);
  if (!h->ep_in) return; // hub unplugged during deferred enumeration
  h->initial_scan_port = 0;
  if (!hub_edpt_status_xfer(daddr)) TU_MESS_FAILED();
  usbh_driver_set_config_complete(daddr, h->itf_num);
}
static void hub_scan_attach(uint8_t daddr, uint8_t port) {
  const hcd_event_t event = {
    .rhport = usbh_get_rhport(daddr),
    .event_id = HCD_EVENT_DEVICE_ATTACH,
    .connection = {.hub_addr = daddr, .hub_port = port}
  };
  hcd_event_handler(&event, false);
}
static void hub_scan_next(uintptr_t hub_param) {
  const uint8_t daddr = (uint8_t)hub_param;
  hub_interface_t* h = get_hub_itf(daddr);
  if (!h->ep_in) return;
  if (++h->initial_scan_port > h->bNbrPorts) {
    hub_scan_finish(daddr);
    return;
  }
  const uint8_t port = h->initial_scan_port;
  if (!hub_port_get_status(daddr, port, NULL, hub_scan_status, port)) {
    // Control transfers of other devices have the queue: try this port again shortly instead of leaving the
    // remaining ports unscanned. Without a timer slot, finish as before.
    --h->initial_scan_port;
    if (!usbh_defer_func_ms_async(10, hub_scan_next, daddr)) hub_scan_finish(daddr);
  }
}
static void hub_scan_status(tuh_xfer_t* xfer) {
  const uint8_t daddr = xfer->daddr, port = (uint8_t)xfer->user_data;
  hub_interface_t* h = get_hub_itf(daddr);
  if (!h->ep_in) return;
  if (xfer->result == XFER_RESULT_SUCCESS) {
    const hub_port_status_response_t* ps = get_port_status(daddr);
    const uint16_t status = frf_hub_status_bits(ps);
    const uint16_t change = frf_hub_change_bits(ps);
    frf_pi3_hub_scan_trace(daddr,port,status,change);
    if (change & 1u) {
      // Clear the latched connection-change first to avoid duplicate attach.
      if (hub_port_clear_feature(daddr, port, HUB_FEATURE_PORT_CONNECTION_CHANGE,
                                 hub_scan_cleared, (uintptr_t)(port | ((status & 1u) ? 0x100u : 0u)))) {
        return;
      }
    } else if (status & 1u) {
      hub_scan_attach(daddr, port);
    }
  } else {
    frf_pi3_hub_scan_trace(daddr,port,0xfffeu,(uint16_t)xfer->result);
  }
  hub_scan_next(daddr);
}
static void hub_scan_cleared(tuh_xfer_t* xfer) {
  const uint8_t daddr = xfer->daddr;
  if (!get_hub_itf(daddr)->ep_in) return;
  const uint8_t port = (uint8_t)xfer->user_data;
  if (xfer->result == XFER_RESULT_SUCCESS && (xfer->user_data & 0x100u))
    hub_scan_attach(daddr, port);
  hub_scan_next(daddr);
}

// A hub reports plugging and unplugging only through its status endpoint. Should a request for it ever fail to be
// queued, that hub would stay deaf: look twice a second, and queue it again after three seconds without one.
extern bool frf_usbh_enumerating(void);
void frf_hub_watch(uint32_t now) {
  static uint32_t next;
  static uint8_t idle[CFG_TUH_HUB];
  if ((int32_t)(now - next) < 0) return;
  next = now + 500u;
  const bool enumerating = frf_usbh_enumerating();
  for (uint8_t i = 0; i < CFG_TUH_HUB; i++) {
    const uint8_t daddr = (uint8_t)(CFG_TUH_DEVICE_MAX + 1u + i);
    const hub_interface_t* h = get_hub_itf(daddr);
    if (!h->ep_in || !h->status_bytes || enumerating || usbh_edpt_busy(daddr, h->ep_in)) idle[i] = 0;
    else if (++idle[i] >= 6u) { idle[i] = 0; (void) hub_edpt_status_xfer(daddr); }
  }
}

//--------------------------------------------------------------------+
// Connection Changes
//--------------------------------------------------------------------+
enum {
  STATE_IDLE = 0,
  STATE_HUB_STATUS,
  STATE_CLEAR_CHANGE,
  STATE_CHECK_CONN,
  STATE_COMPLETE
};

static void process_new_status(tuh_xfer_t* xfer);

// callback as response of interrupt endpoint polling
bool hub_xfer_cb(uint8_t daddr, uint8_t ep_addr, xfer_result_t result, uint32_t xferred_bytes) {
  (void) xferred_bytes;
  (void) ep_addr;

  bool processed = false; // true if new status is processed
  hub_interface_t* p_hub = get_hub_itf(daddr);

  if (result == XFER_RESULT_SUCCESS) {
    p_hub->poll_failed_count = 0;
    hub_epbuf_t *p_epbuf = get_hub_epbuf(daddr);
    const uint8_t status_change = p_epbuf->status_change[0];
    bool any_change = false;
    for (uint8_t i=0; i<p_hub->status_bytes; i++) {
      if (p_epbuf->status_change[i]) any_change = true;
    }
    TU_LOG_DRV("  Hub Status Change = 0x%02X\r\n", status_change);

    if (!any_change) {
      // The status change event was neither for the hub, nor for any of its ports.
      // This shouldn't happen, but it does with some devices. Re-Initiate the interrupt poll.
      processed = false;
    } else if (tu_bit_test(status_change, 0)) {
      // Hub bit 0 is for the hub device events
      processed = hub_get_status(daddr, p_epbuf->ctrl_buf, process_new_status, STATE_HUB_STATUS);
    } else {
      // Hub bits 1 to n are hub port events
      for (uint8_t port=1; port <= p_hub->bNbrPorts; port++) {
        if (p_epbuf->status_change[port / 8u] & (uint8_t)(1u << (port % 8u))) {
          processed = hub_port_get_status(daddr, port, NULL, process_new_status, STATE_CLEAR_CHANGE);
          break; // after completely processed one port, we will re-queue the status poll and handle next one
        }
      }
    }
  } else if (result == XFER_RESULT_FAILED || result == XFER_RESULT_STALLED || result == XFER_RESULT_TIMEOUT) {
    // A poll that keeps failing never reports a change (e.g. a downstream unplug). Fall back to reading
    // one status per round over EP0, ports 1..bNbrPorts then the hub, so a latched change still goes the
    // normal path. This does not repair the status endpoint itself.
    if (p_hub->bNbrPorts && ++p_hub->poll_failed_count >= HUB_POLL_FAIL_THRESHOLD) {
      p_hub->poll_failed_count = 0;
      const uint8_t port = (p_hub->recover_port < p_hub->bNbrPorts) ? (uint8_t) (p_hub->recover_port + 1) : 0;
      TU_LOG_DRV("HUB status poll keeps failing, addr = %u: read port %u status\r\n", daddr, port);
      processed = hub_port_get_status(daddr, port, get_hub_epbuf(daddr)->ctrl_buf, process_new_status,
                                      port ? STATE_CLEAR_CHANGE : STATE_HUB_STATUS);
      if (processed) {
        p_hub->recover_port = port;
      }
    }
  } else {
    p_hub->poll_failed_count = 0;
  }

  // If new status event is processed: next status pool is queued by usbh.c after handled this request
  // Otherwise re-queue the status poll here
  if (!processed) {
    TU_ASSERT(hub_edpt_status_xfer(daddr));
  }

  return true;
}

static void process_new_status(tuh_xfer_t* xfer) {
  const uint8_t daddr = xfer->daddr;

  // usbh fails a removed hub's requests after hub_close(): nothing to re-arm
  TU_VERIFY(get_hub_itf(daddr)->ep_in != 0,);

  if (xfer->result != XFER_RESULT_SUCCESS) {
    TU_ASSERT(hub_edpt_status_xfer(daddr),);
    return;
  }

  const uint8_t port_num = (uint8_t) tu_le16toh(xfer->setup->wIndex);
  const hub_port_status_response_t *port_status = get_port_status(daddr);
  const uintptr_t state = xfer->user_data;
  bool processed = false; // true if new status is processed

  switch (state) {
    case STATE_HUB_STATUS: {
      hub_status_response_t hub_status = *((const hub_status_response_t *) (uintptr_t) xfer->buffer);
      TU_LOG_DRV("HUB Got hub status, addr = %u, status = %04x\r\n", daddr, hub_status.change.value);
      if ((tu_le16toh(hub_status.change.value) & 0x0001u)) {
        TU_LOG_DRV("  Local Power Change\r\n");
        processed = hub_clear_feature(daddr, HUB_FEATURE_HUB_LOCAL_POWER_CHANGE,
                                      process_new_status, STATE_COMPLETE);
      } else if ((tu_le16toh(hub_status.change.value) & 0x0002u)) {
        TU_LOG_DRV("  Over Current\r\n");
        processed = hub_clear_feature(daddr, HUB_FEATURE_HUB_OVER_CURRENT_CHANGE,
                                      process_new_status, STATE_COMPLETE);
      }
      break;
    }

    case STATE_CLEAR_CHANGE:
      // Get port status complete --> clear change
      if ((frf_hub_change_bits(port_status) & 0x0001u)) {
        // Connection change
        // Port is powered and enabled
        //TU_VERIFY(port_status.status_current.port_power && port_status.status_current.port_enable, );

        // Acknowledge Port Connection Change
        processed = hub_port_clear_feature(daddr, port_num, HUB_FEATURE_PORT_CONNECTION_CHANGE,
                                           process_new_status, STATE_CHECK_CONN);
      } else if ((frf_hub_change_bits(port_status) & 0x0002u)) {
        processed = hub_port_clear_feature(daddr, port_num, HUB_FEATURE_PORT_ENABLE_CHANGE,
                                           process_new_status, STATE_COMPLETE);
      } else if ((frf_hub_change_bits(port_status) & 0x0004u)) {
        processed = hub_port_clear_feature(daddr, port_num, HUB_FEATURE_PORT_SUSPEND_CHANGE,
                                           process_new_status, STATE_COMPLETE);
      } else if ((frf_hub_change_bits(port_status) & 0x0008u)) {
        processed = hub_port_clear_feature(daddr, port_num, HUB_FEATURE_PORT_OVER_CURRENT_CHANGE,
                                           process_new_status, STATE_COMPLETE);
      } else if ((frf_hub_change_bits(port_status) & 0x0010u)) {
        processed = hub_port_clear_feature(daddr, port_num, HUB_FEATURE_PORT_RESET_CHANGE,
                                           process_new_status, STATE_COMPLETE);
      }
      break;

    case STATE_CHECK_CONN: {
      const hcd_event_t event = {
        .rhport     = usbh_get_rhport(daddr),
        .event_id   = (frf_hub_status_bits(port_status) & 0x0001u) ? HCD_EVENT_DEVICE_ATTACH : HCD_EVENT_DEVICE_REMOVE,
        .connection = {
          .hub_addr = daddr,
          .hub_port = port_num
        }
      };
      hcd_event_handler(&event, false);
      // skip status for attach event, usbh will do it after handled this enumeration
      processed = (event.event_id == HCD_EVENT_DEVICE_ATTACH);
      break;
    }

    case STATE_COMPLETE:
    default:
      processed = false; // complete this status, queue next status
      break;

  }

  if (!processed) {
    TU_ASSERT(hub_edpt_status_xfer(daddr),);
  }
}

#endif
