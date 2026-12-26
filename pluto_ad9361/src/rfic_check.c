/*******************************************************************************
 *  @file: rfic_check.c
 *
 *  @brief: Configuration check of the RFIC.
 *
 *  The check calculates the clocks and the LO frequencies from the registers
 *  of the chip. It does not use the values that the driver stores.
*******************************************************************************/
#include <stdbool.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include "ad9361_periph.h"
#include "rfic_check.h"

/* Maximum difference between a requested and a calculated frequency. */
#define FREQ_TOL_HZ     20

/* LO frequency range of the AD9363. */
#define LO_MIN_HZ       325000000ULL
#define LO_MAX_HZ       3800000000ULL

static struct no_os_spi_desc *spi;
static uint64_t ref_clk;
static uint32_t num_fail;

/* Prints one line of the check. */
static bool
check(const char *item, uint64_t requested, uint64_t actual, uint64_t tol)
{
    uint64_t diff = (requested > actual) ? (requested - actual) :
        (actual - requested);
    bool ok = (diff <= tol);

    if (!ok)
    {
        num_fail++;
    }
    printk("%s  %-22s requested %llu, actual %llu\n", ok ? "PASS" : "FAIL",
        item, requested, actual);
    return ok;
}

/* Reads a register. An error gives a FAIL line and the value 0. */
static uint32_t
reg(uint32_t addr)
{
    int32_t val = ad9361_spi_read(spi, addr);

    if (val < 0)
    {
        num_fail++;
        printk("FAIL  register 0x%03x: read error %d\n", addr, val);
        return 0;
    }
    return val;
}

/* Applies a reference clock scaler: 1, 1/2, 1/4, or 2. */
static uint64_t
scale_ref(uint32_t code)
{
    return (code == 3) ? (ref_clk * 2) : (ref_clk >> code);
}

static uint64_t
calc_lo(uint64_t ref, uint32_t first_reg, uint32_t vco_div)
{
    uint64_t n = ((reg(first_reg + 1) & 0x7) << 8) | reg(first_reg);
    uint64_t f = ((reg(first_reg + 4) & 0x7f) << 16) |
        (reg(first_reg + 3) << 8) | reg(first_reg + 2);

    return (ref * n + ref * f / RFPLL_MODULUS) >> (vco_div + 1);
}

static uint64_t
rx_lo(void)
{
    uint32_t code = ((reg(REG_REF_DIVIDE_CONFIG_1) & 1) << 1) |
        (reg(REG_REF_DIVIDE_CONFIG_2) >> 7);

    return calc_lo(scale_ref(code), REG_RX_INTEGER_BYTE_0,
        reg(REG_RFPLL_DIVIDERS) & 0xf);
}

static uint64_t
tx_lo(void)
{
    uint32_t code = (reg(REG_REF_DIVIDE_CONFIG_2) >> 2) & 3;

    return calc_lo(scale_ref(code), REG_TX_INTEGER_BYTE_0,
        reg(REG_RFPLL_DIVIDERS) >> 4);
}

static uint64_t
bbpll(void)
{
    uint64_t ref = scale_ref(reg(REG_CLOCK_CTRL) & 3);
    uint64_t f = ((reg(REG_FRACT_BB_FREQ_WORD_1) & 0x1f) << 16) |
        (reg(REG_FRACT_BB_FREQ_WORD_2) << 8) | reg(REG_FRACT_BB_FREQ_WORD_3);

    return ref * reg(REG_INTEGER_BB_FREQ_WORD) + ref * f / BBPLL_MODULUS;
}

/* Gives the total divider of the RX or TX digital filters. */
static uint32_t
filter_divider(uint32_t addr)
{
    uint32_t val = reg(addr);
    uint32_t fir = val & 3;
    uint32_t div = ((val >> 4) & 3) + 1;

    div *= (val & BIT(3)) ? 2 : 1;
    div *= (val & BIT(2)) ? 2 : 1;
    return div * ((fir == 0) ? 1 : BIT(fir - 1));
}

static bool
rx_locked(void)
{
    return (reg(REG_RX_CP_OVERRANGE_VCO_LOCK) & VCO_LOCK) != 0;
}

static bool
tx_locked(void)
{
    return (reg(REG_TX_CP_OVERRANGE_VCO_LOCK) & VCO_LOCK) != 0;
}

static bool
bbpll_locked(void)
{
    return (reg(REG_CH_1_OVERFLOW) & BBPLL_LOCK) != 0;
}

static uint32_t
ensm_state(void)
{
    return reg(REG_STATE) & 0xf;
}

static void
check_clocks(struct ad9361_rf_phy *phy, const ad9361_noos_cfg_t *cfg)
{
    uint64_t adc, dac;
    uint32_t val;
    bool locked = false;

    check("BBPLL lock", 1, bbpll_locked(), 0);
    check("RX PLL lock", 1, rx_locked(), 0);
    check("TX PLL lock", 1, tx_locked(), 0);
    check("TX quad cal", TX1_LO_CONV | TX1_SSB_CONV,
        reg(REG_QUAD_CAL_STATUS_TX1) & (TX1_LO_CONV | TX1_SSB_CONV), 0);

    val = reg(REG_BBPLL);
    adc = bbpll() >> (val & 7);
    dac = adc >> ((val >> 3) & 1);
    check("BBPLL [Hz]", phy->pdata->rx_path_clks[0], bbpll(),
        FREQ_TOL_HZ);
    check("ADC clock [Hz]", phy->pdata->rx_path_clks[1], adc,
        FREQ_TOL_HZ);
    check("DAC clock [Hz]", phy->pdata->tx_path_clks[1], dac,
        FREQ_TOL_HZ);
    check("RX sample rate [Hz]", cfg->sample_rate_hz,
        adc / filter_divider(REG_RX_ENABLE_FILTER_CTRL), FREQ_TOL_HZ);
    check("TX sample rate [Hz]", cfg->sample_rate_hz,
        dac / filter_divider(REG_TX_ENABLE_FILTER_CTRL), FREQ_TOL_HZ);

    /* The MMCM in the PL locks only at the DataClk frequency of the HDL. */
    ad9361_periph_setMmcmReset(true);
    k_msleep(1);
    ad9361_periph_setMmcmReset(false);
    k_msleep(10);
    ad9361_periph_isLocked(&locked);
    check("DataClk MMCM lock", 1, locked, 0);
}

static void
check_rf(struct ad9361_rf_phy *phy, const ad9361_noos_cfg_t *cfg)
{
    uint32_t val = 0;
    int32_t gain = 0;

    check("RX LO [Hz]", cfg->rx_lo_hz, rx_lo(),
        FREQ_TOL_HZ);
    check("TX LO [Hz]", cfg->tx_lo_hz, tx_lo(),
        FREQ_TOL_HZ);

    ad9361_get_rx_rf_bandwidth(phy, &val);
    check("RX bandwidth [Hz]", cfg->bandwidth_hz, val, 0);
    ad9361_get_tx_rf_bandwidth(phy, &val);
    check("TX bandwidth [Hz]", cfg->bandwidth_hz, val, 0);
    ad9361_get_rx_rf_port_input(phy, &val);
    check("RX RF port", phy->pdata->rf_rx_input_sel, val, 0);
    ad9361_get_tx_rf_port_output(phy, &val);
    check("TX RF port", phy->pdata->rf_tx_output_sel, val, 0);

    /* The attenuation word has 9 bits. One step is 250 mdB. */
    val = ((reg(REG_TX1_ATTEN_1) & 1) << 8) | reg(REG_TX1_ATTEN_0);
    check("TX attenuation [mdB]", cfg->tx_atten_mdb, val * 250, 0);
    ad9361_set_tx_attenuation(phy, 0, 80000);
    val = ((reg(REG_TX1_ATTEN_1) & 1) << 8) | reg(REG_TX1_ATTEN_0);
    check("TX attenuation [mdB]", 80000, val * 250, 0);
    ad9361_set_tx_attenuation(phy, 0, cfg->tx_atten_mdb);

    check("RX gain mode", RF_GAIN_MGC, reg(REG_AGC_CONFIG_1) & 3, 0);
    ad9361_get_rx_rf_gain(phy, 0, &gain);
    check("RX gain [dB]", cfg->rx_gain_db, gain, 0);
    for (int32_t request = 10; request <= 60; request += 25)
    {
        ad9361_set_rx_rf_gain(phy, 0, request);
        ad9361_get_rx_rf_gain(phy, 0, &gain);
        check("RX gain [dB]", request, gain, 0);
    }
    ad9361_set_rx_rf_gain(phy, 0, cfg->rx_gain_db);
}

static void
check_lo_sweep(struct ad9361_rf_phy *phy, const ad9361_noos_cfg_t *cfg)
{
    static const uint64_t freqs[] = {
        LO_MIN_HZ, 433920000, 750000000, 868000001, 1090000000, 1575420000,
        2000000000, 2400000000, 2999999999, 3500000000, LO_MAX_HZ};

    ARRAY_FOR_EACH(freqs, i)
    {
        ad9361_set_rx_lo_freq(phy, freqs[i]);
        ad9361_set_tx_lo_freq(phy, freqs[i]);
        check("Sweep RX LO [Hz]", freqs[i], rx_lo(), FREQ_TOL_HZ);
        check("Sweep TX LO [Hz]", freqs[i], tx_lo(), FREQ_TOL_HZ);
        check("Sweep RX, TX lock", 2, rx_locked() + tx_locked(), 0);
    }

    ad9361_set_rx_lo_freq(phy, cfg->rx_lo_hz);
    ad9361_set_tx_lo_freq(phy, cfg->tx_lo_hz);
}

static uint32_t
state_for_pins(bool rx_on, bool tx_on)
{
    /* In TDD mode, TXNRX must not change while ENABLE is high. */
    ad9361_periph_setRxOn(false);
    k_msleep(1);
    ad9361_periph_setTxOn(tx_on);
    k_msleep(1);
    ad9361_periph_setRxOn(rx_on);
    k_msleep(1);
    return ensm_state();
}

/* In FDD independent mode, the state is always FDD (UG-570). Thus the check
   uses TDD mode with pin control to prove that the two pins operate: ENABLE
   starts a burst, and TXNRX selects RX or TX. */
static void
check_state(struct ad9361_rf_phy *phy, const ad9361_noos_cfg_t *cfg)
{
    int32_t gain = 0;

    check("State after start", ENSM_STATE_FDD, ensm_state(), 0);

    ad9361_periph_setTrxExtCtrl(false);
    ad9361_periph_setRxOn(false);
    ad9361_periph_setTxOn(false);
    ad9361_set_en_state_machine_mode(phy, ENSM_MODE_ALERT);
    check("State ALERT", ENSM_STATE_ALERT, ensm_state(), 0);

    ad9361_spi_write(spi, REG_ENSM_MODE, 0);
    ad9361_spi_write(spi, REG_ENSM_CONFIG_1,
        LEVEL_MODE | ENABLE_ENSM_PIN_CTRL | TO_ALERT);
    check("TDD: pins off", ENSM_STATE_ALERT, state_for_pins(false, false), 0);
    check("TDD: RX_ON", ENSM_STATE_RX, state_for_pins(true, false), 0);
    check("TDD: TX_ON", ENSM_STATE_ALERT, state_for_pins(false, true), 0);
    check("TDD: RX_ON, TX_ON", ENSM_STATE_TX, state_for_pins(true, true), 0);
    check("TDD: pins off", ENSM_STATE_ALERT, state_for_pins(false, false), 0);

    ad9361_set_en_state_machine_mode(phy, ENSM_MODE_ALERT);
    ad9361_set_en_state_machine_mode(phy, ENSM_MODE_PINCTRL_FDD_INDEP);
    check("FDD independent mode", 1,
        (reg(REG_ENSM_CONFIG_2) & FDD_EXTERNAL_CTRL_ENABLE) != 0, 0);
    check("State FDD", ENSM_STATE_FDD, ensm_state(), 0);
    check("RX, TX lock", 2, rx_locked() + tx_locked(), 0);

    ad9361_periph_setRxOn(true);
    ad9361_get_rx_rf_gain(phy, 0, &gain);
    check("RX gain at the end", cfg->rx_gain_db, gain, 0);
}

/******************************************************************************
    [docimport rfic_check]
*//**
    @brief Compares the configuration of the RFIC with the requested values.
    Prints one PASS or FAIL line for each item. The function changes the LO
    frequencies, the RX gain, and the state. At the end, the RFIC has the
    requested settings and is in FDD independent mode, with RX on and TX off.
    @param[in] phy  Driver object from ad9361_noos_start().
    @param[in] cfg  Radio settings that ad9361_noos_start() used.
    @return The number of FAIL lines.
******************************************************************************/
uint32_t
rfic_check(struct ad9361_rf_phy *phy, const ad9361_noos_cfg_t *cfg)
{
    spi = phy->spi;
    ref_clk = phy->clk_refin->rate;
    num_fail = 0;

    check_clocks(phy, cfg);
    check_rf(phy, cfg);
    check_lo_sweep(phy, cfg);
    check_state(phy, cfg);
    check("SPI errors", 0, ad9361_noos_getSpiErrors(), 0);
    return num_fail;
}

/******************************************************************************
    [docimport rfic_print_status]
*//**
    @brief Prints the lock bits, state, temperature, gain, and RSSI.
    @param[in] phy  Driver object from ad9361_noos_start().
******************************************************************************/
void
rfic_print_status(struct ad9361_rf_phy *phy)
{
    struct rf_rssi rssi = {0};
    int32_t temp = 0;
    int32_t gain = 0;
    bool mmcm = false;

    spi = phy->spi;
    ad9361_get_temperature(phy, &temp);
    ad9361_get_rx_rf_gain(phy, 0, &gain);
    ad9361_get_rx_rssi(phy, 0, &rssi);
    ad9361_periph_isLocked(&mmcm);

    printk("lock: BBPLL %u, RX %u, TX %u, MMCM %u; state 0x%x; %d mdegC; "
        "gain %d dB; RSSI -%u mdB\n", bbpll_locked(), rx_locked(), tx_locked(),
        mmcm, ensm_state(), temp, gain,
        (uint32_t)(rssi.symbol * 1000ULL / MAX(rssi.multiplier, 1)));
}

/******************************************************************************
    [docimport rfic_dump]
*//**
    @brief Prints all RFIC registers, 16 on each line.
    @param[in] phy  Driver object from ad9361_noos_start().
******************************************************************************/
void
rfic_dump(struct ad9361_rf_phy *phy)
{
    spi = phy->spi;
    for (uint32_t addr = 0; addr < 0x400; addr += 16)
    {
        printk("R%03x:", addr);
        for (uint32_t i = 0; i < 16; i++)
        {
            printk(" %02x", reg(addr + i));
        }
        printk("\n");
    }
}
