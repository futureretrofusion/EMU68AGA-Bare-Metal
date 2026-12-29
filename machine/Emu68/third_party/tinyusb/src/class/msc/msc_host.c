/*
 * SPDX-FileCopyrightText: Copyright (c) 2019 Ha Thach (tinyusb.org)
 * SPDX-License-Identifier: MIT
 *
 * This file is part of the TinyUSB stack.
 */

#include "tusb_option.h"

#if CFG_TUH_ENABLED && CFG_TUH_MSC

#include "host/usbh.h"
#include "host/usbh_pvt.h"
#include "host/hcd.h"

#include "msc_host.h"

// Level where CFG_TUSB_DEBUG must be at least for this driver is logged
#ifndef CFG_TUH_MSC_LOG_LEVEL
  #define CFG_TUH_MSC_LOG_LEVEL   CFG_TUH_LOG_LEVEL
#endif

#define TU_LOG_DRV(...)   TU_LOG(CFG_TUH_MSC_LOG_LEVEL, __VA_ARGS__)

//--------------------------------------------------------------------+
// MACRO CONSTANT TYPEDEF
//--------------------------------------------------------------------+
enum {
  MSC_STAGE_IDLE = 0,
  MSC_STAGE_CMD,
  MSC_STAGE_DATA,
  MSC_STAGE_STATUS,
};

typedef struct {
  uint8_t itf_num;
  uint8_t ep_in;
  uint8_t ep_out;
  uint8_t max_lun;

  volatile bool configured; // Receive SET_CONFIGURE
  volatile bool mounted;    // Enumeration is complete

  // SCSI command data
  uint8_t stage;
  uint8_t csw_again;  // status stage already repeated once after a stall
  uint8_t recover;    // step of a running error recovery
  uint8_t gen;        // changes at unplug, so late control completions are ignored
  void* buffer;
  uint32_t data_xferred;
  tuh_msc_complete_cb_t complete_cb;
  uintptr_t complete_arg;

  struct {
    uint32_t block_size;
    uint32_t block_count;
  } capacity[CFG_TUH_MSC_MAXLUN];
} msch_interface_t;

typedef struct {
  TUH_EPBUF_TYPE_DEF(msc_cbw_t, cbw);
  TUH_EPBUF_TYPE_DEF(msc_csw_t, csw);
} msch_epbuf_t;

/* FRF RC15: trace each USB-MSC enumeration stage before the guest starts.
 * This is not a claim that the Amiga DOSDriver or filesystem has mounted.
 * Stage 1=open,2=GET_MAX_LUN,3=maxlun callback,4=TUR,
 * 5=request-sense,6=read-capacity,7=mounted,8=close.
 * status is the latest SCSI CSW status or USB control xfer result. */
static volatile uint32_t frf_msc_stage,frf_msc_fail,frf_msc_attempts;
void frf_msc_probe_snapshot(uint32_t out[3])
{
    if (!out) return;
    out[0]=frf_msc_stage;
    out[1]=frf_msc_fail;
    out[2]=frf_msc_attempts;
}
static void frf_msc_probe(unsigned stage,uint8_t addr,unsigned status)
{
    frf_msc_stage=((stage&255u)<<24)|((uint32_t)addr<<16)|(status&0xffffu);
}
static msch_interface_t _msch_itf[CFG_TUH_DEVICE_MAX];
static uint8_t _msch_gen[CFG_TUH_DEVICE_MAX];
CFG_TUH_MEM_SECTION static msch_epbuf_t _msch_epbuf[CFG_TUH_DEVICE_MAX];

TU_ATTR_ALWAYS_INLINE static inline msch_interface_t* get_itf(uint8_t daddr) {
  return &_msch_itf[daddr - 1];
}

TU_ATTR_ALWAYS_INLINE static inline msch_epbuf_t* get_epbuf(uint8_t daddr) {
  return &_msch_epbuf[daddr - 1];
}

// usbh_edpt_xfer() length is 16-bit: a larger data stage is split into transfers of this size,
// a multiple of every bulk max packet size so that only the last one can end short
#define MSCH_DATA_XFER_MAX 0xFC00u

static bool data_stage_xfer(uint8_t daddr, msch_interface_t* p_msc, const msc_cbw_t* cbw) {
  const uint8_t  ep_data = (cbw->dir & TUSB_DIR_IN_MASK) ? p_msc->ep_in : p_msc->ep_out;
  const uint16_t len     = (uint16_t) tu_min32(tu_le32toh(cbw->total_bytes) - p_msc->data_xferred, MSCH_DATA_XFER_MAX);
  return usbh_edpt_xfer(daddr, ep_data, (uint8_t*) p_msc->buffer + p_msc->data_xferred, len);
}

//--------------------------------------------------------------------+
// Bulk-Only error recovery (USB Mass Storage Class BOT 5.3.4, 6.7.2)
//--------------------------------------------------------------------+
enum { REC_NONE = 0, REC_DATA, REC_CSW, REC_RESET, REC_RESET_IN, REC_RESET_OUT };
static bool status_stage_xfer(uint8_t daddr, msch_interface_t* p_msc, msc_csw_t* csw);
static void recover_step(tuh_xfer_t* xfer);

// complete the command; status 0xFF tells the caller that the transport failed
static void msch_finish(uint8_t daddr, bool ok) {
  msch_interface_t* p_msc = get_itf(daddr);
  msch_epbuf_t* epbuf = get_epbuf(daddr);
  if (!ok) epbuf->csw.status = 0xFFu;
  p_msc->stage = MSC_STAGE_IDLE;
  p_msc->recover = REC_NONE;
  const tuh_msc_complete_cb_t cb = p_msc->complete_cb;
  p_msc->complete_cb = NULL;
  if (cb != NULL) {
    const tuh_msc_complete_data_t cb_data = { .cbw = &epbuf->cbw, .csw = &epbuf->csw,
                                              .scsi_data = p_msc->buffer, .user_arg = p_msc->complete_arg };
    (void) cb(daddr, &cb_data);
  }
}

static bool recover_send(uint8_t daddr, uint8_t rec, uint8_t rtype, uint8_t req, uint8_t index) {
  msch_interface_t* p_msc = get_itf(daddr);
  const tusb_control_request_t request = { .bmRequestType = rtype, .bRequest = req, .wValue = 0,
                                           .wIndex = tu_htole16((uint16_t) index), .wLength = 0 };
  tuh_xfer_t xfer = { .daddr = daddr, .ep_addr = 0, .setup = &request, .buffer = NULL,
                      .complete_cb = recover_step, .user_data = ((uintptr_t) p_msc->gen << 8) | rec };
  p_msc->recover = rec;
  return tuh_control_xfer(&xfer);
}
static void recover_reset(uint8_t daddr) {
  if (!recover_send(daddr, REC_RESET, 0x21, MSC_REQ_RESET, get_itf(daddr)->itf_num)) msch_finish(daddr, false);
}
static void recover_step(tuh_xfer_t* xfer) {
  const uint8_t daddr = xfer->daddr;
  if (daddr == 0 || daddr > CFG_TUH_DEVICE_MAX) return;
  msch_interface_t* p_msc = get_itf(daddr);
  if (!p_msc->configured || (uint8_t) (xfer->user_data >> 8) != p_msc->gen) return;
  switch ((uint8_t) xfer->user_data) {
    case REC_DATA:   // the data endpoint was stalled: halt cleared, the status follows as usual
    case REC_CSW: {
      const bool in = (uint8_t) xfer->user_data == REC_CSW || (get_epbuf(daddr)->cbw.dir & TUSB_DIR_IN_MASK);
      p_msc->recover = REC_NONE;
      if (xfer->result != XFER_RESULT_SUCCESS) { recover_reset(daddr); break; }
      (void) hcd_edpt_clear_stall(usbh_get_rhport(daddr), daddr, in ? p_msc->ep_in : p_msc->ep_out);
      if (!status_stage_xfer(daddr, p_msc, &get_epbuf(daddr)->csw)) msch_finish(daddr, false);
      break;
    }
    case REC_RESET:
      if (!recover_send(daddr, REC_RESET_IN, 0x02, TUSB_REQ_CLEAR_FEATURE, p_msc->ep_in)) msch_finish(daddr, false);
      break;
    case REC_RESET_IN:
      (void) hcd_edpt_clear_stall(usbh_get_rhport(daddr), daddr, p_msc->ep_in);
      if (!recover_send(daddr, REC_RESET_OUT, 0x02, TUSB_REQ_CLEAR_FEATURE, p_msc->ep_out)) msch_finish(daddr, false);
      break;
    default:
      (void) hcd_edpt_clear_stall(usbh_get_rhport(daddr), daddr, p_msc->ep_out);
      msch_finish(daddr, false);
      break;
  }
}
// A drive that stopped answering: stop the transfer, reset the interface, then report the failure.
void frf_msch_abort(uint8_t daddr) {
  msch_interface_t* p_msc = get_itf(daddr);
  if (!p_msc->configured || p_msc->stage == MSC_STAGE_IDLE || p_msc->recover) return;
  if (usbh_edpt_busy(daddr, p_msc->ep_in)) (void) tuh_edpt_abort_xfer(daddr, p_msc->ep_in);
  if (usbh_edpt_busy(daddr, p_msc->ep_out)) (void) tuh_edpt_abort_xfer(daddr, p_msc->ep_out);
  recover_reset(daddr);
}
uint32_t frf_msch_transferred(uint8_t daddr) { return get_itf(daddr)->data_xferred; }

static bool status_stage_xfer(uint8_t daddr, msch_interface_t* p_msc, msc_csw_t* csw) {
  p_msc->stage = MSC_STAGE_STATUS;
  return usbh_edpt_xfer(daddr, p_msc->ep_in, (uint8_t*) csw, (uint16_t) sizeof(msc_csw_t));
}

//--------------------------------------------------------------------+
// Weak stubs: invoked if no strong implementation is available
//--------------------------------------------------------------------+
TU_ATTR_WEAK void tuh_msc_mount_cb(uint8_t dev_addr) {
  (void) dev_addr;
}

TU_ATTR_WEAK void tuh_msc_umount_cb(uint8_t dev_addr) {
  (void) dev_addr;
}

//--------------------------------------------------------------------+
// PUBLIC API
//--------------------------------------------------------------------+
uint8_t tuh_msc_get_maxlun(uint8_t dev_addr) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  return p_msc->max_lun;
}

uint32_t tuh_msc_get_block_count(uint8_t dev_addr, uint8_t lun) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  return p_msc->capacity[lun].block_count;
}

uint32_t tuh_msc_get_block_size(uint8_t dev_addr, uint8_t lun) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  return p_msc->capacity[lun].block_size;
}

bool tuh_msc_mounted(uint8_t dev_addr) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  return p_msc->mounted;
}

bool tuh_msc_ready(uint8_t dev_addr) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  TU_VERIFY(p_msc->mounted);
  const bool epin_busy = usbh_edpt_busy(dev_addr, p_msc->ep_in);
  const bool epout_busy = usbh_edpt_busy(dev_addr, p_msc->ep_out);
  return !epin_busy && !epout_busy;
}

//--------------------------------------------------------------------+
// PUBLIC API: SCSI COMMAND
//--------------------------------------------------------------------+
static inline void cbw_init(msc_cbw_t* cbw, uint8_t lun) {
  tu_memclr(cbw, sizeof(msc_cbw_t));
  cbw->signature = tu_htole32(MSC_CBW_SIGNATURE);
  cbw->tag       = tu_htole32(0x54555342u); // TUSB wire LE
  cbw->lun       = lun;
}

/* Regression helper builds the same CBW fields used by the real
 * READ10/WRITE10 routines. Verify their wire byte order on ARM64-BE. */
void frf_msc_probe_cbw_wire(uint8_t out[12], uint32_t bytes)
{
    msc_cbw_t cbw;
    cbw_init(&cbw,0u);
    cbw.total_bytes=tu_htole32(bytes);
    memcpy(out,&cbw,12u);
}

bool tuh_msc_scsi_command(uint8_t daddr, msc_cbw_t const* cbw, void* data,
                          tuh_msc_complete_cb_t complete_cb, uintptr_t arg) {
  msch_interface_t* p_msc = get_itf(daddr);
  TU_VERIFY(p_msc->configured && p_msc->stage == MSC_STAGE_IDLE);

  // claim endpoint
  TU_VERIFY(usbh_edpt_claim(daddr, p_msc->ep_out));
  msch_epbuf_t* epbuf = get_epbuf(daddr);

  epbuf->cbw = *cbw;
  p_msc->buffer = data;
  p_msc->complete_cb = complete_cb;
  p_msc->complete_arg = arg;
  p_msc->stage = MSC_STAGE_CMD;
  p_msc->data_xferred = 0;
  p_msc->csw_again = 0;

  if (!usbh_edpt_xfer(daddr, p_msc->ep_out, (uint8_t*) &epbuf->cbw, sizeof(msc_cbw_t))) {
    (void) usbh_edpt_release(daddr, p_msc->ep_out);
    p_msc->stage = MSC_STAGE_IDLE;
    return false;
  }

  return true;
}

bool tuh_msc_read_capacity(uint8_t dev_addr, uint8_t lun, scsi_read_capacity10_resp_t* response,
                           tuh_msc_complete_cb_t complete_cb, uintptr_t arg) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  TU_VERIFY(p_msc->configured);

  msc_cbw_t cbw;
  cbw_init(&cbw, lun);

  cbw.total_bytes = tu_htole32(sizeof(scsi_read_capacity10_resp_t));
  cbw.dir        = TUSB_DIR_IN_MASK;
  cbw.cmd_len    = sizeof(scsi_read_capacity10_t);
  cbw.command[0] = SCSI_CMD_READ_CAPACITY_10;

  return tuh_msc_scsi_command(dev_addr, &cbw, response, complete_cb, arg);
}

bool tuh_msc_inquiry(uint8_t dev_addr, uint8_t lun, scsi_inquiry_resp_t* response,
                     tuh_msc_complete_cb_t complete_cb, uintptr_t arg) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  TU_VERIFY(p_msc->mounted);

  msc_cbw_t cbw;
  cbw_init(&cbw, lun);

  cbw.total_bytes = tu_htole32(sizeof(scsi_inquiry_resp_t));
  cbw.dir         = TUSB_DIR_IN_MASK;
  cbw.cmd_len     = sizeof(scsi_inquiry_t);

  scsi_inquiry_t const cmd_inquiry = {
      .cmd_code     = SCSI_CMD_INQUIRY,
      .alloc_length = sizeof(scsi_inquiry_resp_t)
  };
  memcpy(cbw.command, &cmd_inquiry, cbw.cmd_len); //-V1086

  return tuh_msc_scsi_command(dev_addr, &cbw, response, complete_cb, arg);
}

bool tuh_msc_test_unit_ready(uint8_t dev_addr, uint8_t lun, tuh_msc_complete_cb_t complete_cb, uintptr_t arg) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  TU_VERIFY(p_msc->configured);

  msc_cbw_t cbw;
  cbw_init(&cbw, lun);

  cbw.total_bytes = 0;
  cbw.dir        = TUSB_DIR_OUT;
  cbw.cmd_len    = sizeof(scsi_test_unit_ready_t);
  cbw.command[0] = SCSI_CMD_TEST_UNIT_READY;
  cbw.command[1] = lun; // according to wiki TODO need verification

  return tuh_msc_scsi_command(dev_addr, &cbw, NULL, complete_cb, arg);
}

bool tuh_msc_request_sense(uint8_t dev_addr, uint8_t lun, void* response,
                           tuh_msc_complete_cb_t complete_cb, uintptr_t arg) {
  msc_cbw_t cbw;
  cbw_init(&cbw, lun);

  cbw.total_bytes = tu_htole32(18u); // TODO sense response
  cbw.dir         = TUSB_DIR_IN_MASK;
  cbw.cmd_len     = sizeof(scsi_request_sense_t);

  scsi_request_sense_t const cmd_request_sense = {
      .cmd_code     = SCSI_CMD_REQUEST_SENSE,
      .alloc_length = 18
  };
  memcpy(cbw.command, &cmd_request_sense, cbw.cmd_len); //-V1086

  return tuh_msc_scsi_command(dev_addr, &cbw, response, complete_cb, arg);
}

bool tuh_msc_read10(uint8_t dev_addr, uint8_t lun, void* buffer, uint32_t lba, uint16_t block_count,
                    tuh_msc_complete_cb_t complete_cb, uintptr_t arg) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  TU_VERIFY(p_msc->mounted);

  msc_cbw_t cbw;
  cbw_init(&cbw, lun);

  const uint32_t block_size = p_msc->capacity[lun].block_size;
  TU_VERIFY(block_count <= UINT32_MAX / tu_max32(block_size, 1)); // CBW data length is 32-bit
  cbw.total_bytes = tu_htole32(block_count * block_size);
  cbw.dir = TUSB_DIR_IN_MASK;
  cbw.cmd_len = sizeof(scsi_read10_t);

  scsi_read10_t const cmd_read10 = {
      .cmd_code    = SCSI_CMD_READ_10,
      .lba         = tu_htonl(lba),
      .block_count = tu_htons(block_count)
  };
  memcpy(cbw.command, &cmd_read10, cbw.cmd_len); //-V1086

  return tuh_msc_scsi_command(dev_addr, &cbw, buffer, complete_cb, arg);
}

bool tuh_msc_write10(uint8_t dev_addr, uint8_t lun, void const* buffer, uint32_t lba, uint16_t block_count,
                     tuh_msc_complete_cb_t complete_cb, uintptr_t arg) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  TU_VERIFY(p_msc->mounted);

  msc_cbw_t cbw;
  cbw_init(&cbw, lun);

  const uint32_t block_size = p_msc->capacity[lun].block_size;
  TU_VERIFY(block_count <= UINT32_MAX / tu_max32(block_size, 1)); // CBW data length is 32-bit
  cbw.total_bytes = tu_htole32(block_count * block_size);
  cbw.dir         = TUSB_DIR_OUT;
  cbw.cmd_len     = sizeof(scsi_write10_t);

  scsi_write10_t const cmd_write10 = {
      .cmd_code    = SCSI_CMD_WRITE_10,
      .lba         = tu_htonl(lba),
      .block_count = tu_htons(block_count)
  };
  memcpy(cbw.command, &cmd_write10, cbw.cmd_len); //-V1086

  return tuh_msc_scsi_command(dev_addr, &cbw, (void*) (uintptr_t) buffer, complete_cb, arg);
}

#if 0
// MSC interface Reset (not used now)
bool tuh_msc_reset(uint8_t dev_addr) {
  tusb_control_request_t const new_request = {
    .bmRequestType_bit = {
      .recipient = TUSB_REQ_RCPT_INTERFACE,
      .type      = TUSB_REQ_TYPE_CLASS,
      .direction = TUSB_DIR_OUT
    },
    .bRequest = MSC_REQ_RESET,
    .wValue   = 0,
    .wIndex   = tu_htole16((uint16_t)p_msc->itf_num),
    .wLength  = 0
  };
  TU_ASSERT( usbh_control_xfer( dev_addr, &new_request, NULL ) );
}
#endif

//--------------------------------------------------------------------+
// CLASS-USBH API
//--------------------------------------------------------------------+
bool msch_init(void) {
  TU_LOG_DRV("sizeof(msch_interface_t) = %u\r\n", sizeof(msch_interface_t));
  TU_LOG_DRV("sizeof(msch_epbuf_t) = %u\r\n", sizeof(msch_epbuf_t));
  tu_memclr(_msch_itf, sizeof(_msch_itf));
  return true;
}

bool msch_deinit(void) {
  return true;
}

void msch_close(uint8_t dev_addr) {
  TU_VERIFY(dev_addr <= CFG_TUH_DEVICE_MAX,);
  msch_interface_t* p_msc = get_itf(dev_addr);
  TU_VERIFY(p_msc->configured,);
  frf_msc_probe(8u, dev_addr, (unsigned)p_msc->mounted);

  TU_LOG_DRV("  MSCh close addr = %d\r\n", dev_addr);

  // invoke Application Callback
  if (p_msc->mounted) {
    tuh_msc_umount_cb(dev_addr);
  }

  tu_memclr(p_msc, sizeof(msch_interface_t));
  ++_msch_gen[dev_addr - 1];
}

bool msch_xfer_cb(uint8_t dev_addr, uint8_t ep_addr, xfer_result_t event, uint32_t xferred_bytes) {
  msch_interface_t* p_msc = get_itf(dev_addr);
  msch_epbuf_t* epbuf = get_epbuf(dev_addr);
  msc_cbw_t const * cbw = &epbuf->cbw;
  msc_csw_t       * csw = &epbuf->csw;

  if (p_msc->recover) return true;   // a transfer that ended while the interface is being reset

  switch (p_msc->stage) {
    case MSC_STAGE_CMD:
      if (ep_addr != p_msc->ep_out || event != XFER_RESULT_SUCCESS || xferred_bytes != sizeof(msc_cbw_t)) {
        recover_reset(dev_addr);
      } else if (tu_le32toh(cbw->total_bytes) && p_msc->buffer) {
        p_msc->stage = MSC_STAGE_DATA;
        if (!data_stage_xfer(dev_addr, p_msc, cbw)) recover_reset(dev_addr);
      } else if (!status_stage_xfer(dev_addr, p_msc, csw)) {
        recover_reset(dev_addr);
      }
      break;

    case MSC_STAGE_DATA:
      p_msc->data_xferred += xferred_bytes;
      if (event == XFER_RESULT_STALLED) {
        if (!recover_send(dev_addr, REC_DATA, 0x02, TUSB_REQ_CLEAR_FEATURE, ep_addr)) msch_finish(dev_addr, false);
      } else if (event != XFER_RESULT_SUCCESS) {
        recover_reset(dev_addr);
      } else if (xferred_bytes == MSCH_DATA_XFER_MAX && p_msc->data_xferred < tu_le32toh(cbw->total_bytes)) {
        if (!data_stage_xfer(dev_addr, p_msc, cbw)) recover_reset(dev_addr);
      } else if (!status_stage_xfer(dev_addr, p_msc, csw)) {
        recover_reset(dev_addr);
      }
      break;

    case MSC_STAGE_STATUS:
      if (event == XFER_RESULT_STALLED && !p_msc->csw_again) {
        p_msc->csw_again = 1;
        if (!recover_send(dev_addr, REC_CSW, 0x02, TUSB_REQ_CLEAR_FEATURE, p_msc->ep_in)) msch_finish(dev_addr, false);
      } else if (event != XFER_RESULT_SUCCESS || xferred_bytes != sizeof(msc_csw_t) ||
                 csw->signature != tu_htole32(MSC_CSW_SIGNATURE) || csw->tag != cbw->tag || csw->status > 1u) {
        recover_reset(dev_addr);
      } else {
        msch_finish(dev_addr, true);
      }
      break;

    default:
      break;
  }

  return true;
}

//--------------------------------------------------------------------+
// MSC Enumeration
//--------------------------------------------------------------------+
static void config_get_maxlun_complete(tuh_xfer_t* xfer);

uint16_t msch_open(uint8_t rhport, uint8_t dev_addr, const tusb_desc_interface_t *desc_itf, uint16_t max_len) {
  (void) rhport;
  TU_VERIFY(MSC_SUBCLASS_SCSI == desc_itf->bInterfaceSubClass && MSC_PROTOCOL_BOT == desc_itf->bInterfaceProtocol, 0);
  ++frf_msc_attempts;
  frf_msc_probe(1u,dev_addr,desc_itf->bNumEndpoints);

  // msc driver length is fixed
  const uint16_t drv_len =
    (uint16_t)(sizeof(tusb_desc_interface_t) + desc_itf->bNumEndpoints * sizeof(tusb_desc_endpoint_t));
  TU_ASSERT(drv_len <= max_len, 0);

  msch_interface_t           *p_msc   = get_itf(dev_addr);
  const tusb_desc_endpoint_t *ep_desc = (const tusb_desc_endpoint_t *)tu_desc_next(desc_itf);

  for (uint32_t i = 0; i < 2; i++) {
    TU_ASSERT(TUSB_DESC_ENDPOINT == ep_desc->bDescriptorType && TUSB_XFER_BULK == ep_desc->bmAttributes.xfer, 0);
    TU_ASSERT(tuh_edpt_open(dev_addr, ep_desc), 0);

    if (TUSB_DIR_IN == tu_edpt_dir(ep_desc->bEndpointAddress)) {
      p_msc->ep_in = ep_desc->bEndpointAddress;
    } else {
      p_msc->ep_out = ep_desc->bEndpointAddress;
    }

    ep_desc = (tusb_desc_endpoint_t const*) tu_desc_next(ep_desc);
  }

  p_msc->itf_num = desc_itf->bInterfaceNumber;

  return drv_len;
}

bool msch_set_config(uint8_t daddr, uint8_t itf_num) {
  msch_interface_t* p_msc = get_itf(daddr);
  TU_ASSERT(p_msc->itf_num == itf_num);
  p_msc->configured = true;
  p_msc->gen = _msch_gen[daddr - 1];
  frf_msc_probe(2u,daddr,itf_num);

  //------------- Get Max Lun -------------//
  TU_LOG_DRV("MSC Get Max Lun\r\n");
  tusb_control_request_t const request = {
      .bmRequestType_bit = {
          .recipient = TUSB_REQ_RCPT_INTERFACE,
          .type      = TUSB_REQ_TYPE_CLASS,
          .direction = TUSB_DIR_IN
      },
      .bRequest = MSC_REQ_GET_MAX_LUN,
      .wValue   = 0,
      .wIndex   = tu_htole16((uint16_t)itf_num),
      .wLength  = tu_htole16(1u)
  };

  uint8_t* enum_buf = usbh_get_enum_buf();
  tuh_xfer_t xfer = {
      .daddr       = daddr,
      .ep_addr     = 0,
      .setup       = &request,
      .buffer      = enum_buf,
      .complete_cb = config_get_maxlun_complete,
      .user_data    = 0
  };
  TU_ASSERT(tuh_control_xfer(&xfer));

  return true;
}

static void config_get_maxlun_complete(tuh_xfer_t* xfer) {
  uint8_t const daddr = xfer->daddr;
  msch_interface_t* p_msc = get_itf(daddr);
  frf_msc_probe(3u,daddr,(unsigned)xfer->result);

  // MAXLUN's response is minus 1 by specs, STALL means 1
  if (XFER_RESULT_SUCCESS == xfer->result) {
    uint8_t* enum_buf = usbh_get_enum_buf();
    p_msc->max_lun = enum_buf[0] + 1;
  } else {
    p_msc->max_lun = 1;
  }

  if (p_msc->max_lun > CFG_TUH_MSC_MAXLUN) p_msc->max_lun = CFG_TUH_MSC_MAXLUN;

  // Enumeration ends here. A drive that is still spinning up, or a card reader with an empty slot, used to be
  // asked again and again before this point, and no other USB device could be set up in the meantime.
  // Readiness, capacity and media changes of every LUN are watched by frf_tinyusb_msc_bridge.c.
  p_msc->mounted = true;
  frf_msc_probe(7u, daddr, p_msc->max_lun);
  tuh_msc_mount_cb(daddr);
  usbh_driver_set_config_complete(daddr, p_msc->itf_num);
}

#endif
