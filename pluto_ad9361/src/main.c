/*******************************************************************************
 *  @file: main.c
 *
 *  @brief: pluto_ad9361: remote control of the AD9363 with the no-OS driver.
 *
 *  The application starts the RFIC with the settings of radio_cfg and checks the
 *  configuration. Then it starts a TCP RPC server on 192.168.3.2, port 3001
 *  (boards/pluto_cpu1.conf). It prints the status every 5 seconds. It requires
 *  the pluto_demo bitstream.
*******************************************************************************/
#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "fpga_reg.h"
#include "ad9361_if.h"
#include "rfic_check.h"
#include "rpc.h"

LOG_MODULE_REGISTER(pluto_ad9361, LOG_LEVEL_INF);

/* AD9361 peripheral in the pluto_demo address map. */
#define FPGA_AD9361_BASE    0x40020000U
#define FPGA_AD9361_SIZE    0x10000U

#define STATUS_PERIOD_MS    5000

/* Start settings. An RPC call can change them. */
static const ad9361_if_cfg_t radio_cfg = {
    .bandwidth      = AD9361_IF_BW_20M,
    .rx_lo_hz       = 2400000000ULL,
    .tx_lo_hz       = 2450000000ULL,
    .rx_gain_db     = {30, 30},
    .tx_atten_mdb   = {89750, 89750},
    .ref_clk_hz     = CONFIG_APP_REF_CLK_HZ,
    .ctrl_out_pointer = AD9361_IF_CTRL_OUT_OVERRANGE,
};

static fpga_reg_t fpga_ad9361;

/* Starts the RFIC and checks the configuration. */
static int
start_rfic(void)
{
    int64_t start;
    uint32_t num_fail;
    int ret;

    ret = fpga_reg_init(&fpga_ad9361, FPGA_AD9361_BASE, FPGA_AD9361_SIZE);
    if (ret != 0)
    {
        LOG_ERR("fpga_reg_init failed (%d).", ret);
        return ret;
    }
    ret = ad9361_if_init(&fpga_ad9361);
    if (ret != 0)
    {
        LOG_ERR("ad9361_if_init failed (%d).", ret);
        return ret;
    }

    start = k_uptime_get();
    ret = ad9361_if_configure(&radio_cfg);
    if (ret != 0)
    {
        LOG_ERR("ad9361_if_configure failed (%d).", ret);
        return ret;
    }
    LOG_INF("ad9361_if_configure: %lld ms.", k_uptime_get() - start);

    if (IS_ENABLED(CONFIG_APP_RFIC_DUMP))
    {
        rfic_dump();
    }
    num_fail = rfic_check();
    printk("Configuration check: %s, %u failed\n",
        (num_fail == 0) ? "PASS" : "FAIL", num_fail);
    return 0;
}

static void
print_status(void)
{
    static ad9361_if_status_t st;
    ad9361_if_overrange_t over = {0};
    int ret = ad9361_if_getStatus(&st);

    if (ret != 0)
    {
        printk("Status error: %d\n", ret);
        return;
    }
    if (!st.running)
    {
        printk("The RFIC is stopped.\n");
        return;
    }
    printk("lock: BBPLL %u, RX %u, TX %u, MMCM %u; state 0x%x; %d mdegC; "
        "RX %s, TX %s; SPI errors %u\n", st.bbpll_locked, st.rx.pll_locked,
        st.tx.pll_locked, st.mmcm_locked, st.ensm_state, st.temperature_mdegc,
        st.rx.on ? "on" : "off", st.tx.on ? "on" : "off", st.spi_errors);

    ret = ad9361_if_getOverRange(&over, false);
    if (ret == 0)
    {
        printk("RX1 over-range: LMT %u, ADC %u\n", over.lmt_high[0],
            over.adc_high[0]);
    }
}

int
main(void)
{
    size_t unused = 0;
    int ret;

    printk("pluto_ad9361: no-OS AD9361 driver on CPU1\n");

    /* After an error, an RPC call can start the RFIC. */
    (void)start_rfic();

    ret = rpc_init();
    if (ret < 0)
    {
        LOG_ERR("rpc_init failed (%d).", ret);
    }

    k_thread_stack_space_get(k_current_get(), &unused);
    LOG_INF("Main stack: %u of %u bytes used.",
        (unsigned int)(CONFIG_MAIN_STACK_SIZE - unused),
        CONFIG_MAIN_STACK_SIZE);

    while (1)
    {
        print_status();
        k_msleep(STATUS_PERIOD_MS);
    }

    return 0;
}
