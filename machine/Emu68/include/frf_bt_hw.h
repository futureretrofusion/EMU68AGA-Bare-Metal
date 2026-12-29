/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FRF_BT_HW_H
#define FRF_BT_HW_H
#include <stdint.h>
enum { FRF_BT_HW_OFF,FRF_BT_HW_ACTIVE,FRF_BT_HW_READY,FRF_BT_HW_DT_REFUSED,
 FRF_BT_HW_UART_BUSY,FRF_BT_HW_FAILED };
extern uint32_t frf_bt_hw_status,frf_bt_hw_identity,frf_bt_hw_buffers,frf_bt_hw_detail;
void frf_bt_hw_begin(void);
void frf_bt_hw_poll(void);
#endif
