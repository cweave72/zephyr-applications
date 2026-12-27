/*******************************************************************************
 *  @file: rfic_check.c
 *
 *  @brief: Configuration check of the RFIC.
 *
 *  The check calculates the clocks and the LO frequencies from the registers
 *  of the chip. It does not use the values that the driver stores. All accesses
 *  use ad9361_if.
*******************************************************************************/
#include <stdbool.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include "ad9361_if.h"
#include "rfic_check.h"

/* Maximum difference between a requested and a calculated frequency. */
#define FREQ_TOL_HZ     20

/* LO frequency range of the AD9363. */
#define LO_MIN_HZ       325000000ULL
#define LO_MAX_HZ       3800000000ULL

/* BBPLL frequency of the driver for all bandwidth modes with 30.72 MSPS. */
#define BBPLL_HZ        983040000ULL

/* RFIC registers. */
#define REG_TX_FILTER       0x002
#define REG_RX_FILTER       0x003
#define REG_LO_DIVIDERS     0x005
#define REG_BBPLL           0x00a
#define REG_CTRL_OUT        0x035
#define REG_BBPLL_FRACT     0x041   /* 3 registers, high byte first. */
#define REG_BBPLL_INT       0x044
#define REG_CLOCK_CTRL      0x045
#define REG_TX1_ATTEN       0x073   /* 2 registers, low byte first. */
#define REG_TX_CAL          0x0a7
#define REG_RX_LO           0x231   /* 5 registers, low byte first. */
#define REG_TX_LO           0x271
#define REG_REF_DIVIDE_1    0x2ab
#define REG_REF_DIVIDE_2    0x2ac

#define RFPLL_MODULUS       8388593U
#define BBPLL_MODULUS       2088960U
#define TX_CAL_OK           0x03
#define STATE_FDD           0xa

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
    uint8_t val = 0;
    int ret = ad9361_if_readRegs(addr, &val, 1);

    if (ret != 0)
    {
        num_fail++;
        printk("FAIL  register 0x%03x: read error %d\n", addr, ret);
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
    uint32_t code = ((reg(REG_REF_DIVIDE_1) & 1) << 1) |
        (reg(REG_REF_DIVIDE_2) >> 7);

    return calc_lo(scale_ref(code), REG_RX_LO,
        reg(REG_LO_DIVIDERS) & 0xf);
}

static uint64_t
tx_lo(void)
{
    uint32_t code = (reg(REG_REF_DIVIDE_2) >> 2) & 3;

    return calc_lo(scale_ref(code), REG_TX_LO,
        reg(REG_LO_DIVIDERS) >> 4);
}

static uint64_t
bbpll(void)
{
    uint64_t ref = scale_ref(reg(REG_CLOCK_CTRL) & 3);
    uint64_t f = ((reg(REG_BBPLL_FRACT) & 0x1f) << 16) |
        (reg(REG_BBPLL_FRACT + 1) << 8) | reg(REG_BBPLL_FRACT + 2);

    return ref * reg(REG_BBPLL_INT) + ref * f / BBPLL_MODULUS;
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

static uint32_t
tx_atten_mdb(void)
{
    /* The attenuation word has 9 bits. One step is 250 mdB. */
    return (((reg(REG_TX1_ATTEN + 1) & 1) << 8) | reg(REG_TX1_ATTEN)) * 250;
}

/* Reads the status. An error gives a FAIL line. */
static void
get_status(ad9361_if_status_t *st)
{
    check("Status", 0, -ad9361_if_getStatus(st), 0);
}

static void
check_clocks(const ad9361_if_status_t *st)
{
    uint32_t val = reg(REG_BBPLL);
    uint64_t adc = bbpll() >> (val & 7);
    uint64_t dac = adc >> ((val >> 3) & 1);

    check("BBPLL lock", 1, st->bbpll_locked, 0);
    check("RX PLL lock", 1, st->rx.pll_locked, 0);
    check("TX PLL lock", 1, st->tx.pll_locked, 0);
    check("DataClk MMCM lock", 1, st->mmcm_locked, 0);
    check("TX quad cal", TX_CAL_OK, reg(REG_TX_CAL) & TX_CAL_OK, 0);
    check("BBPLL [Hz]", BBPLL_HZ, bbpll(), FREQ_TOL_HZ);
    check("RX sample rate [Hz]", 30720000, adc / filter_divider(REG_RX_FILTER),
        FREQ_TOL_HZ);
    check("TX sample rate [Hz]", 30720000, dac / filter_divider(REG_TX_FILTER),
        FREQ_TOL_HZ);
}

static void
check_rf(const ad9361_if_cfg_t *cfg, const ad9361_if_status_t *start)
{
    static ad9361_if_status_t st;
    uint32_t atten;
    bool pending;

    check("State", STATE_FDD, start->ensm_state, 0);
    check("RX on", 1, start->rx.on, 0);
    check("TX on", 0, start->tx.on, 0);
    check("RX LO [Hz]", cfg->rx_lo_hz, rx_lo(), FREQ_TOL_HZ);
    check("TX LO [Hz]", cfg->tx_lo_hz, tx_lo(), FREQ_TOL_HZ);
    check("Bandwidth [Hz]", 20000000, start->bandwidth_hz, 0);
    check("CtrlOut pointer", cfg->ctrl_out_pointer, reg(REG_CTRL_OUT), 0);

    check("TX attenuation [mdB]", cfg->tx_atten_mdb[0], tx_atten_mdb(), 0);
    ad9361_if_setTxAtten(0, 80000, &atten);
    check("TX attenuation [mdB]", 80000, tx_atten_mdb(), 0);
    ad9361_if_setTxAtten(0, cfg->tx_atten_mdb[0], &atten);

    check("RX gain [dB]", cfg->rx_gain_db[0], start->rx_ch[0].gain.total_db, 0);
    for (int32_t request = 10; request <= 60; request += 25)
    {
        ad9361_if_setRxGain(0, request, &pending);
        get_status(&st);
        check("RX gain [dB]", request, st.rx_ch[0].gain.total_db, 0);
    }
    ad9361_if_setRxGain(0, cfg->rx_gain_db[0], &pending);
}

static void
check_lo_sweep(const ad9361_if_cfg_t *cfg)
{
    static const uint64_t freqs[] = {
        LO_MIN_HZ, 433920000, 750000000, 868000001, 1090000000, 1575420000,
        2000000000, 2400000000, 2999999999, 3500000000, LO_MAX_HZ};
    uint64_t actual;

    /* The functions return an error if the PLL does not lock. */
    ARRAY_FOR_EACH(freqs, i)
    {
        check("Sweep RX lock", 0, -ad9361_if_setRxLo(freqs[i], &actual), 0);
        check("Sweep TX lock", 0, -ad9361_if_setTxLo(freqs[i], &actual), 0);
        check("Sweep RX LO [Hz]", freqs[i], rx_lo(), FREQ_TOL_HZ);
        check("Sweep TX LO [Hz]", freqs[i], tx_lo(), FREQ_TOL_HZ);
    }

    ad9361_if_setRxLo(cfg->rx_lo_hz, &actual);
    ad9361_if_setTxLo(cfg->tx_lo_hz, &actual);
}

/******************************************************************************
    [docimport rfic_check]
*//**
    @brief Compares the registers of the RFIC with the settings of ad9361_if.
    Prints one PASS or FAIL line for each item. The function changes the LO
    frequencies, the RX gain, and the TX attenuation, and sets them back. It
    does not turn TX on. Call it after ad9361_if_configure(), in 1R1T with RX1
    and TX1.
    @return The number of FAIL lines.
******************************************************************************/
uint32_t
rfic_check(void)
{
    static ad9361_if_status_t st;
    ad9361_if_cfg_t cfg;

    num_fail = 0;
    ad9361_if_getCfg(&cfg);
    get_status(&st);
    ref_clk = st.ref_clk_hz;

    check_clocks(&st);
    check_rf(&cfg, &st);
    check_lo_sweep(&cfg);

    get_status(&st);
    check("RX gain at the end", cfg.rx_gain_db[0], st.rx_ch[0].gain.total_db,
        0);
    check("TX on at the end", 0, st.tx.on, 0);
    check("SPI errors", 0, st.spi_errors, 0);
    return num_fail;
}

/******************************************************************************
    [docimport rfic_dump]
*//**
    @brief Prints all RFIC registers, 16 on each line.
******************************************************************************/
void
rfic_dump(void)
{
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
