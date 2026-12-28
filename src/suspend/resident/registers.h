/**
 * @file registers.h
 * @brief Registers for the assembly code and the panel
 * @ingroup suspend
 */

#ifndef SUSPEND_REGISTERS_H__
#define SUSPEND_REGISTERS_H__

#define PI_REGS_ADDRESS         0x04600000
#define PI_DRAM_ADDR            0x00
#define PI_CART_ADDR            0x04
#define PI_RD_LEN               0x08
#define PI_WR_LEN               0x0C
#define PI_STATUS               0x10
#define PI_STATUS_BUSY          0x0003
#define PI_STATUS_INTR          0x0008
#define PI_STATUS_CLEAR_INTR    0x0002

#define C0_WIRED                $6
#define C0_COUNT                $9
#define C0_ENTRY_HI             $10
#define C0_COMPARE              $11
#define C0_STATUS               $12
#define C0_CAUSE                $13
#define C0_EPC                  $14
#define C0_WATCH_LO             $18

#define CAUSE_TIMER             0x8000
#define CAUSE_RCP               0x0400
#define CAUSE_PRE_NMI           0x1000

#endif // SUSPEND_REGISTERS_H__
