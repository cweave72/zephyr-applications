/*******************************************************************************
 *  @file: fpga.c
 *
 *  @brief: fpga_reg_t objects of the PL peripheral table (fpga.h), and the
 *  connection of the PL interrupt controller (WbIrqCtrl) to the GIC.
 *
 *  WbIrqCtrl drives IRQ_F2P[0]. The PS7 setting PCW_IRQ_F2P_MODE is REVERSE.
 *  In REVERSE mode, the N IRQ_F2P inputs connect to the top N bits of the
 *  16-bit PS interrupt bus: IRQ_F2P[k] is bus bit 16-N+k (PS7 IP template,
 *  processing_system7.ttcl). With N = 1, IRQ_F2P[0] is bus bit 15. Bus bits
 *  15..8 are GIC IDs 91..84 (UG585, table 7-4). Thus the GIC ID is 91.
 *
 *  If the PL design changes the number of IRQ_F2P inputs, the GIC ID
 *  changes. Calculate FPGA_IRQCTRL_GIC_IRQ again.
*******************************************************************************/
#include <zephyr/kernel.h>
#include <zephyr/irq.h>
#include <zephyr/logging/log.h>
#include <zephyr/dt-bindings/interrupt-controller/arm-gic.h>
#include "WbIrqCtrl.h"
#include "fpga.h"

LOG_MODULE_REGISTER(fpga, LOG_LEVEL_INF);

/* GIC ID of IRQ_F2P[0] (see the file header). */
#define FPGA_IRQCTRL_GIC_IRQ    91

/* Same priority as the timer (zynq7000.dtsi). */
#define FPGA_IRQCTRL_PRIO       IRQ_DEFAULT_PRIORITY

/* Define one fpga_reg_t object for each table entry. */
#define FPGA_PERIPH_DEFINE(name, base_addr, size)\
    fpga_reg_t fpga_##name;
FPGA_PERIPH_TABLE(FPGA_PERIPH_DEFINE)
#undef FPGA_PERIPH_DEFINE

/******************************************************************************
    [docimport fpga_init]
*//**
    @brief Initializes the fpga_reg_t objects of all table entries.
    @return 0 on success. On error, the negative errno of the first entry
    that failed. The function then removes the mappings of all entries.
******************************************************************************/
int
fpga_init(void)
{
    int ret;

    /* Macro which stamps out initializations for mapped FPGA peripherals. */
#define FPGA_PERIPH_INIT(name, base_addr, size)                              \
    ret = fpga_reg_init(&fpga_##name, (base_addr), (size));                  \
    if (ret != 0)                                                            \
    {                                                                        \
        LOG_ERR("%s: init failed (%d): base_addr=0x%08x, size=0x%x",         \
            #name, ret, (base_addr), (size));                                \
        fpga_deinit();                                                       \
        return ret;                                                          \
    }                                                                        \
    LOG_DBG("%s: base_addr=0x%08x, size=0x%x", #name, (base_addr), (size));

    FPGA_PERIPH_TABLE(FPGA_PERIPH_INIT)
#undef FPGA_PERIPH_INIT

    return 0;
}

/******************************************************************************
    [docimport fpga_deinit]
*//**
    @brief Removes the mappings of all table entries.
******************************************************************************/
void
fpga_deinit(void)
{
    /* fpga_reg_deinit() ignores an object that is not mapped. */
#define FPGA_PERIPH_DEINIT(name, base_addr, size)\
    fpga_reg_deinit(&fpga_##name);

    FPGA_PERIPH_TABLE(FPGA_PERIPH_DEINIT)
#undef FPGA_PERIPH_DEINIT
}

/******************************************************************************
    [docimport fpga_irq_init]
*//**
    @brief Initializes WbIrqCtrl and connects WbIrqCtrl_ISR() to the GIC.
    Call after fpga_init(). Register the handlers and enable the IRQs of the
    PL peripherals after this function.
    @return 0 on success, negative errno on error.
******************************************************************************/
int
fpga_irq_init(void)
{
    int ret;

    /* Disable all PL IRQs before the GIC enables the line. */
    ret = WbIrqCtrl_init(&fpga_irqctrl);
    if (ret != 0)
    {
        LOG_ERR("WbIrqCtrl_init failed (%d).", ret);
        return ret;
    }

    /* The WbIrqCtrl output is a level: flags 0 (level trigger). */
    IRQ_CONNECT(FPGA_IRQCTRL_GIC_IRQ, FPGA_IRQCTRL_PRIO, WbIrqCtrl_ISR,
        NULL, 0);
    irq_enable(FPGA_IRQCTRL_GIC_IRQ);

    LOG_INF("WbIrqCtrl connected to GIC IRQ %u.",
        (unsigned int)FPGA_IRQCTRL_GIC_IRQ);
    return 0;
}
