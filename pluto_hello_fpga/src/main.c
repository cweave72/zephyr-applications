/*******************************************************************************
 *  @file: main.c
 *
 *  @brief: pluto_hello_fpga: Zephyr on CPU1 with the custom PL design.
 *
 *  Maps the PL peripherals of the table in fpga.h and connects the PL
 *  interrupt controller (WbIrqCtrl) to the GIC. Reads the product ID of the
 *  AD9363 through SPI.
*******************************************************************************/
#include <errno.h>
#include <stdbool.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "fpga.h"
#include "fpga_reg.h"
#include "WbIrqCtrl.h"
#include "ad9361_periph.h"

LOG_MODULE_REGISTER(pluto_hello_fpga, LOG_LEVEL_INF);

#define REGFILE_IRQNUM  1

#define CTRL    0*4
#define ICREG   1*4
#define CCREG   2*4

/* AD9363 product ID register. The AD9361 and the AD9363 have the same ID. */
#define RFIC_REG_PRODUCT_ID     0x037
#define RFIC_PRODUCT_ID_MASK    0xf8
#define RFIC_PRODUCT_ID         0x08
#define RFIC_REV_MASK           0x07

/* Macros for register access. */
#define PERIPH_POKE(reg, offset, val)\
    fpga_reg_write32((reg), (offset), (val))

#define PERIPH_PEEK(reg, offset, pval)\
    fpga_reg_read32((reg), (offset), (pval))

#define PERIPH_POKE_BIT(reg, offset, mask, state)\
    fpga_reg_writebit((reg), (offset), (mask), (state))

#define PERIPH_PEEK_BIT(reg, offset, mask)\
    fpga_reg_readbit((reg), (offset), (mask))

static void test_handler(void *ctx)
{
    uint32_t reg;
    (void)ctx;

    PERIPH_PEEK(&fpga_regfile, CCREG, &reg);
    LOG_INF("CCREG = 0x%08x", reg);

    /* Clear entire CCREG. */
    PERIPH_POKE_BIT(&fpga_regfile, CCREG, 0xfffffffe, 0);
}

static void force_irq(uint32_t num)
{
    PERIPH_POKE_BIT(&fpga_regfile, CCREG, 0x1 << num, 1);
}

/* Initializes the SPI peripheral and resets the AD9363. */
static int init_rfic(void)
{
    int ret;

    ret = ad9361_periph_init(&fpga_ad9361);
    if (ret != 0)
    {
        LOG_ERR("ad9361_periph_init failed (%d).", ret);
        return ret;
    }

    /* A CPU1 restart does not reset the PL. Thus the AD9363 can be out of
       reset here. Hold it in reset for 1 us or more, and wait for 1 us or
       more after the release (UG-570, RESETB). */
    ret = ad9361_periph_setChipRun(false);
    if (ret != 0)
    {
        return ret;
    }
    k_msleep(1);

    ret = ad9361_periph_setChipRun(true);
    if (ret != 0)
    {
        return ret;
    }
    k_msleep(1);

    return 0;
}

/* Reads and checks the product ID of the AD9363. */
static int read_rfic_id(void)
{
    uint8_t id;
    int ret;

    ret = ad9361_periph_regRead(RFIC_REG_PRODUCT_ID, &id);
    if (ret != 0)
    {
        LOG_ERR("AD9363 product ID read failed (%d).", ret);
        return ret;
    }

    if ((id & RFIC_PRODUCT_ID_MASK) != RFIC_PRODUCT_ID)
    {
        LOG_ERR("AD9363 product ID is incorrect: 0x%02x", id);
        return -ENODEV;
    }

    LOG_INF("AD9363 product ID = 0x%02x (revision %u)", id,
        id & RFIC_REV_MASK);
    return 0;
}

static WbIrqCtrl_entry_t regfile_entry = {
    .handler     = test_handler,
    .handler_ctx = NULL
};

int
main(void)
{
    bool rfic_ready;
    int ret;

    printk("pluto_hello_fpga: custom PL design on CPU1\n");

    ret = fpga_init();
    if (ret != 0)
    {
        LOG_ERR("fpga_init failed (%d).", ret);
        return ret;
    }

    ret = fpga_irq_init();
    if (ret != 0)
    {
        LOG_ERR("fpga_irq_init failed (%d).", ret);
        return ret;
    }

    LOG_INF("PL init done.");

    /* The IRQ test does not use the AD9363. Continue after an error. */
    rfic_ready = (init_rfic() == 0);

    /* Clear all ICREG and CCREG bits first. */
    PERIPH_POKE_BIT(&fpga_regfile, ICREG, 0xfffffffe, 0);
    PERIPH_POKE_BIT(&fpga_regfile, CCREG, 0xfffffffe, 0);

    /* Enable Regfile IRQ. */
    PERIPH_POKE_BIT(&fpga_regfile, ICREG, 0x2, 1);

    /* Enable WbIrqCtrl IRQs. */
    ret = WbIrqCtrl_register_handler(&regfile_entry, REGFILE_IRQNUM);
    if (ret < 0)
    {
        LOG_ERR("Error registering handler: %d", ret);
        return ret;
    }

    /* Enable the regfile irq source to the controller. */
    WbIrqCtrl_enable_irq(REGFILE_IRQNUM);

    while (1)
    {
        k_msleep(5000);

        /* Force the IRQ set. */
        force_irq(1);

        if (rfic_ready)
        {
            (void)read_rfic_id();
        }

        LOG_INF("Hello.");
    }

    return 0;
}
