/*******************************************************************************
 *  @file: main.c
 *
 *  @brief: pluto_ad9361: configures the AD9363 with the no-OS driver.
 *
 *  The application starts the RFIC with the settings of radio_cfg and checks the
 *  configuration one time. Then it prints the status every 5 seconds. It requires
 *  the pluto_demo bitstream.
*******************************************************************************/
#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "fpga_reg.h"
#include "ad9361_periph.h"
#include "ad9361_noos.h"
#include "rfic_check.h"

LOG_MODULE_REGISTER(pluto_ad9361, LOG_LEVEL_INF);

/* AD9361 peripheral in the pluto_demo address map. */
#define FPGA_AD9361_BASE    0x40020000U
#define FPGA_AD9361_SIZE    0x10000U

#define STATUS_PERIOD_MS    5000

static const ad9361_noos_cfg_t radio_cfg = {
    .rx_lo_hz       = 2400000000ULL,
    .tx_lo_hz       = 2450000000ULL,
    .bandwidth_hz   = 18000000,
    .sample_rate_hz = 30720000,
    .rx_gain_db     = 30,
    .tx_atten_mdb   = 89750,
    .ref_clk_hz     = CONFIG_APP_REF_CLK_HZ,
};

static fpga_reg_t fpga_ad9361;

/* Initializes the PL peripheral and starts the RFIC. */
static int
init_rfic(struct ad9361_rf_phy **phy)
{
    int64_t start;
    int ret;

    ret = fpga_reg_init(&fpga_ad9361, FPGA_AD9361_BASE, FPGA_AD9361_SIZE);
    if (ret != 0)
    {
        LOG_ERR("fpga_reg_init failed (%d).", ret);
        return ret;
    }

    ret = ad9361_periph_init(&fpga_ad9361);
    if (ret != 0)
    {
        LOG_ERR("ad9361_periph_init failed (%d).", ret);
        return ret;
    }

    start = k_uptime_get();
    ret = ad9361_noos_start(&radio_cfg, phy);
    if (ret != 0)
    {
        LOG_ERR("ad9361_noos_start failed (%d).", ret);
        return ret;
    }
    LOG_INF("ad9361_noos_start: %lld ms.", k_uptime_get() - start);
    return 0;
}

int
main(void)
{
    struct ad9361_rf_phy *phy = NULL;
    uint32_t num_fail;
    size_t unused = 0;
    int ret;

    printk("pluto_ad9361: no-OS AD9361 driver on CPU1\n");

    ret = init_rfic(&phy);
    if (ret != 0)
    {
        return ret;
    }

    if (IS_ENABLED(CONFIG_APP_RFIC_DUMP))
    {
        rfic_dump(phy);
    }

    num_fail = rfic_check(phy, &radio_cfg);
    k_thread_stack_space_get(k_current_get(), &unused);
    LOG_INF("Main stack: %u of %u bytes used.",
        (unsigned int)(CONFIG_MAIN_STACK_SIZE - unused),
        CONFIG_MAIN_STACK_SIZE);
    printk("Configuration check: %s, %u failed\n",
        (num_fail == 0) ? "PASS" : "FAIL", num_fail);

    while (1)
    {
        rfic_print_status(phy);
        k_msleep(STATUS_PERIOD_MS);
    }

    return 0;
}
