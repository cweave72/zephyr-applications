/*******************************************************************************
 *  @file: fpga.h
 *
 *  @brief: PL peripheral table of the custom PL design.
 *
 *  FPGA_PERIPH_TABLE has one X() entry for each PL peripheral. Each entry
 *  gives one fpga_reg_t object with the name fpga_<name>. To add a
 *  peripheral, add one entry to the table. Use the base address and the
 *  size of the top-level HDL address map.
*******************************************************************************/
#ifndef FPGA_H
#define FPGA_H

#include "fpga_reg.h"

/* X(name, base_addr, size)
 *   name       Object name suffix: the object is fpga_<name>.
 *   base_addr  Physical base address (bytes).
 *   size       Size of the register space (bytes).
 */
#define FPGA_PERIPH_TABLE(X)\
    /*  name     base_addr    size     */\
    X(irqctrl,  0x40000000U, 0x10000U) /* WbIrqCtrl */\
    X(regfile,  0x40010000U, 0x10000U) /* WbRegFile */\
    X(ad9361,   0x40020000U, 0x10000U) /* AD9361    */

/* Declare one fpga_reg_t object for each table entry. */
#define FPGA_PERIPH_DECLARE(name, base_addr, size)\
    extern fpga_reg_t fpga_##name;
FPGA_PERIPH_TABLE(FPGA_PERIPH_DECLARE)
#undef FPGA_PERIPH_DECLARE

/******************************************************************************
    [docexport fpga_init]
*//**
    @brief Initializes the fpga_reg_t objects of all table entries.
    @return 0 on success. On error, the negative errno of the first entry
    that failed. The function then removes the mappings of all entries.
******************************************************************************/
int
fpga_init(void);

/******************************************************************************
    [docexport fpga_deinit]
*//**
    @brief Removes the mappings of all table entries.
******************************************************************************/
void
fpga_deinit(void);

/******************************************************************************
    [docexport fpga_irq_init]
*//**
    @brief Initializes WbIrqCtrl and connects WbIrqCtrl_ISR() to the GIC.
    Call after fpga_init(). Register the handlers and enable the IRQs of the
    PL peripherals after this function.
    @return 0 on success, negative errno on error.
******************************************************************************/
int
fpga_irq_init(void);
#endif
