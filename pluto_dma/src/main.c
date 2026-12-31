/*******************************************************************************
 *  @file: main.c
 *
 *  @brief: pluto_dma: AXI DMA receive test on CPU1.
 *
 *  The PL sends count packets to the S2MM channel of the AXI DMA. Word i of a
 *  packet has the value i. The PKTLEN register sets the packet length. The
 *  application checks each word, each length, and the PL packet counter.
*******************************************************************************/
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>
#include "fpga.h"
#include "fpga_reg.h"
#include "WbIrqCtrl.h"
#include "AxiDmaSg.h"
#include "AxiDmaSg_rx.h"
#ifdef CONFIG_APP_PIPE
#include "amp_pipe.h"
#endif

LOG_MODULE_REGISTER(pluto_dma, LOG_LEVEL_INF);

/* WbIrqCtrl IRQ number of s2mm_introut. */
#define DMA_RX_IRQNUM   3

/* WbReg32 CTRL. Bit 1 (BitOut(1)) is the TestTrigger probe of the ILA. */
#define REG_CTRL        0x0
#define CTRL_TRIGGER    BIT(1)

/* WbReg32 RW1: packet length in words. */
#define REG_PKTLEN      0x10

#define WORD_BYTES      sizeof(uint32_t)
#define MAX_PKT_WORDS   (CONFIG_AXIDMASG_NUM_DATABLKS * 64 / WORD_BYTES)

/* Status stream words. The DMA writes them to the descriptor app words. */
#define STS_PKT_COUNT   0
#define STS_NUM_WORDS   5

BUILD_ASSERT(CONFIG_APP_PKT_WORDS <= MAX_PKT_WORDS,
    "A packet must fit in one DMA buffer.");

/* Packet lengths of the sweep, in words. */
static const uint32_t sweep[] = { 64, 256, 1024, 2048, MAX_PKT_WORDS };

typedef struct stats_t
{
    uint32_t packets;       /* Packets with a check. */
    uint64_t bytes;         /* Bytes in these packets. */
    uint32_t len_errs;      /* Packets with an incorrect length. */
    uint32_t data_errs;     /* Packets with an incorrect data word. */
    uint32_t sts_errs;      /* Packets with an incorrect status word. */
    uint32_t seq_errs;      /* Jumps of the PL packet counter. */
#ifdef CONFIG_APP_COPY
    uint64_t copy_cycles;   /* Time of the copies in hardware cycles. */
#endif
#ifdef CONFIG_APP_PIPE
    uint64_t pipe_cycles;   /* Time of the pipe writes in hardware cycles. */
    uint32_t pipe_errs;     /* Packets that the pipe did not accept. */
    int bad_pipe;           /* First result of a failed write. */
#endif
    /* First error of each type. */
    uint32_t bad_len;
    uint32_t bad_idx;
    uint32_t bad_word;
    uint32_t bad_sts_idx;
    uint32_t bad_sts;
} stats_t;

/* The mutex protects the data below. The RX callback and main() use it. */
static K_MUTEX_DEFINE(mut);
static stats_t stats;
static uint32_t len_new;        /* Value in the PKTLEN register. */
static uint32_t len_old;        /* Value before the last write. */
static bool len_settled;        /* A packet with the length len_new came. */

#ifdef CONFIG_APP_COPY
/* Copy of one packet in cached memory. Only the RX thread uses it. */
static uint32_t copy_buf[MAX_PKT_WORDS] __aligned(64);
#endif

#ifdef CONFIG_APP_PIPE
/* The RX thread is in amp_pipe_write(). */
static atomic_t pipe_busy;
#endif

/******************************************************************************
    pulse_trigger
*//**
    @brief Sends one pulse to the TestTrigger probe of the ILA.
******************************************************************************/
static void
pulse_trigger(void)
{
    (void)fpga_reg_writebit(&fpga_regfile, REG_CTRL, CTRL_TRIGGER, 1);
    (void)fpga_reg_writebit(&fpga_regfile, REG_CTRL, CTRL_TRIGGER, 0);
}

#ifndef CONFIG_APP_PIPE
/******************************************************************************
    check_data
*//**
    @brief Compares each word with its index.
    @param[in] words  Received data.
    @param[in] num  Number of words.
    @return Index of the first incorrect word. num if all words are correct.
******************************************************************************/
static uint32_t
check_data(const uint32_t *words, uint32_t num)
{
    uint32_t i;

    for (i = 0; i < num; i++)
    {
        if (words[i] != i)
        {
            break;
        }
    }
    return i;
}
#endif

/******************************************************************************
    check_status
*//**
    @brief Compares the constant status words with the values of the PL.
    @param[in] sts  Status words.
    @return Index of the first incorrect word. STS_NUM_WORDS if all words are
    correct.
******************************************************************************/
static uint32_t
check_status(const uint32_t *sts)
{
    static const uint32_t expected[STS_NUM_WORDS] = {
        0, 0xaaaaaaaaU, 0xbbbbbbbbU, 0xccccccccU, 0xddddddddU
    };
    uint32_t i;

    for (i = STS_PKT_COUNT + 1; i < STS_NUM_WORDS; i++)
    {
        if (sts[i] != expected[i])
        {
            break;
        }
    }
    return i;
}

#ifdef CONFIG_APP_COPY
/******************************************************************************
    copy_packet
*//**
    @brief Copies a packet to copy_buf and measures the time. Interrupts are
    off during the copy, so the time contains no ISR.
    @param[in] data  Packet in the DMA buffer.
    @param[in] len  Number of bytes. Not more than one DMA buffer.
    @return Time of the copy in hardware cycles.
******************************************************************************/
static uint32_t
copy_packet(const uint8_t *data, uint32_t len)
{
    unsigned int key;
    uint32_t start, cycles;

    key = irq_lock();
    start = k_cycle_get_32();
    memcpy(copy_buf, data, len);
    cycles = k_cycle_get_32() - start;
    irq_unlock(key);

    return cycles;
}
#endif

/******************************************************************************
    rx_packet
*//**
    @brief DMA callback. Checks one packet. Runs in the RX thread of AxiDmaSg.
    Sends a trigger pulse for each packet with an error.
******************************************************************************/
static void
rx_packet(void *ctx, uint8_t *data, uint32_t len, uint32_t *user)
{
    static bool first = true;
    static uint32_t last_count;
    const uint32_t *words = (const uint32_t *)data;
    uint32_t num = len / WORD_BYTES;
    uint32_t count = user[STS_PKT_COUNT];
    uint32_t idx, sts_idx;
    bool seq_ok, len_ok;

    ARG_UNUSED(ctx);

    seq_ok = (count == last_count + 1);
    last_count = count;

    /* The PL sends packets before the DMA starts. Thus the first packet can
       be the last part of a packet. */
    if (first)
    {
        first = false;
        return;
    }

#ifdef CONFIG_APP_COPY
    uint32_t cycles = copy_packet(data, len);
    words = copy_buf;
#endif

#ifdef CONFIG_APP_PIPE
    /* Linux checks the data. The write waits while the ring is full. */
    uint32_t start = k_cycle_get_32();
    atomic_set(&pipe_busy, 1);
    ssize_t sent = amp_pipe_write(data, len, K_FOREVER);
    atomic_set(&pipe_busy, 0);
    uint32_t cycles = k_cycle_get_32() - start;
    idx = num;
#else
    idx = check_data(words, num);
#endif
    sts_idx = check_status(user);

    k_mutex_lock(&mut, K_FOREVER);

    /* After a write to PKTLEN, packets with the old length can still come. */
    len_ok = (len == len_new * WORD_BYTES);
    if (len_ok)
    {
        len_settled = true;
    }
    else if (!len_settled)
    {
        len_ok = (len == len_old * WORD_BYTES);
    }

    stats.packets++;
    stats.bytes += len;
#ifdef CONFIG_APP_COPY
    stats.copy_cycles += cycles;
#endif
#ifdef CONFIG_APP_PIPE
    stats.pipe_cycles += cycles;
    if ((sent != (ssize_t)len) && (stats.pipe_errs++ == 0))
    {
        stats.bad_pipe = (int)sent;
    }
#endif

    if (!len_ok && (stats.len_errs++ == 0))
    {
        stats.bad_len = len;
    }
    if ((idx != num) && (stats.data_errs++ == 0))
    {
        stats.bad_idx = idx;
        stats.bad_word = words[idx];
    }
    if ((sts_idx != STS_NUM_WORDS) && (stats.sts_errs++ == 0))
    {
        stats.bad_sts_idx = sts_idx;
        stats.bad_sts = user[sts_idx];
    }
    if (!seq_ok)
    {
        stats.seq_errs++;
    }

    k_mutex_unlock(&mut);

    if (!len_ok || (idx != num) || (sts_idx != STS_NUM_WORDS) || !seq_ok)
    {
        pulse_trigger();
    }
}

/******************************************************************************
    set_pkt_words
*//**
    @brief Writes the packet length to the PL and reads it back.
    @param[in] words  Packet length in 32-bit words.
    @return 0 on success, negative errno on error.
******************************************************************************/
static int
set_pkt_words(uint32_t words)
{
    uint32_t readback = 0;
    int ret;

    k_mutex_lock(&mut, K_FOREVER);

    ret = fpga_reg_write32(&fpga_regfile, REG_PKTLEN, words);
    if (ret == 0)
    {
        ret = fpga_reg_read32(&fpga_regfile, REG_PKTLEN, &readback);
    }
    if ((ret == 0) && (readback != words))
    {
        ret = -EIO;
    }
    if (ret == 0)
    {
        len_old = len_new;
        len_new = words;
        len_settled = false;
    }

    k_mutex_unlock(&mut);

    if (ret != 0)
    {
        LOG_ERR("PKTLEN write failed (%d): wrote %u, read %u.", ret, words,
            readback);
    }
    return ret;
}

#ifdef CONFIG_APP_PIPE
/******************************************************************************
    cpu_load
*//**
    @brief Calculates the CPU1 load since the last call.
    @return Load in percent.
******************************************************************************/
static uint32_t
cpu_load(void)
{
    static uint64_t last_idle, last_total;
    k_thread_runtime_stats_t rt;
    uint64_t idle, total;

    if (k_thread_runtime_stats_all_get(&rt) != 0)
    {
        return 0;
    }
    idle = rt.idle_cycles - last_idle;
    total = rt.execution_cycles - last_total;
    last_idle = rt.idle_cycles;
    last_total = rt.execution_cycles;

    return (total == 0) ? 0 : (uint32_t)(100U - (idle * 100U) / total);
}
#endif

/******************************************************************************
    report
*//**
    @brief Prints the results since the last report, and clears them. Sends a
    trigger pulse if no packet came, or no packet with the new length.
    @param[in] elapsed_ms  Time since the last report.
    @return true if the sweep can select the next length.
******************************************************************************/
static bool
report(uint32_t elapsed_ms)
{
    stats_t s;
    uint32_t words;
    bool settled, pass;

    k_mutex_lock(&mut, K_FOREVER);
    s = stats;
    memset(&stats, 0, sizeof(stats));
    words = len_new;
    settled = len_settled;
    k_mutex_unlock(&mut);

    pass = settled && (s.packets > 0) && (s.len_errs == 0) &&
           (s.data_errs == 0) && (s.sts_errs == 0) && (s.seq_errs == 0);

#ifdef CONFIG_APP_PIPE
    uint32_t load = cpu_load();

    if ((s.packets == 0) && (atomic_get(&pipe_busy) != 0))
    {
        printk("WAIT  %4u words: the pipe is full. Start pipe_check on Linux.\n",
            words);
        return false;
    }
    pass = pass && (s.pipe_errs == 0);
#endif

    /* rx_packet() cannot find these failures. */
    if ((s.packets == 0) || !settled)
    {
        pulse_trigger();
    }

    printk("%s  %4u words: %u packets, %u KB/s, errors: length %u, data %u, "
        "status %u, sequence %u\n",
        pass ? "PASS" : "FAIL", words, s.packets,
        (uint32_t)(s.bytes / MAX(elapsed_ms, 1U)),
        s.len_errs, s.data_errs, s.sts_errs, s.seq_errs);

#ifdef CONFIG_APP_COPY
    if (s.copy_cycles != 0)
    {
        printk("      Copy: %u KB/s, %u ns for each packet\n",
            (uint32_t)(s.bytes * sys_clock_hw_cycles_per_sec() /
                s.copy_cycles / 1000U),
            (uint32_t)(k_cyc_to_ns_floor64(s.copy_cycles) / s.packets));
    }
#endif

#ifdef CONFIG_APP_PIPE
    if (s.packets != 0)
    {
        printk("      Pipe: %u ns for each write, CPU1 load %u%%\n",
            (uint32_t)(k_cyc_to_ns_floor64(s.pipe_cycles) / s.packets), load);
    }
    if (s.pipe_errs != 0)
    {
        printk("      Pipe errors: %u, first result %d\n", s.pipe_errs,
            s.bad_pipe);
    }
#endif

    if (s.packets == 0)
    {
        printk("      No packets.\n");
    }
    else if (!settled)
    {
        printk("      No packet with the new length.\n");
    }
    if (s.len_errs != 0)
    {
        printk("      First length error: %u bytes, expected %u\n",
            s.bad_len, words * (uint32_t)WORD_BYTES);
    }
    if (s.data_errs != 0)
    {
        printk("      First data error: word %u = 0x%08x\n", s.bad_idx,
            s.bad_word);
    }
    if (s.sts_errs != 0)
    {
        printk("      First status error: app word %u = 0x%08x\n",
            s.bad_sts_idx, s.bad_sts);
    }

    /* A pipe that waits keeps packets with the old length. Do not change the
       length again before these packets are gone. */
    return settled || !IS_ENABLED(CONFIG_APP_PIPE);
}

static WbIrqCtrl_entry_t dma_rx_entry = {
    .handler     = AxiDmaSg_rx_isr,
    .handler_ctx = NULL
};

/******************************************************************************
    start_dma
*//**
    @brief Initializes the DMA, connects its IRQ, and starts the reception.
    @return 0 on success, negative on error.
******************************************************************************/
static int
start_dma(void)
{
    int ret;

    /* This also resets the DMA core. */
    ret = AxiDmaSg_init(&fpga_dma);
    if (ret != 0)
    {
        LOG_ERR("AxiDmaSg_init failed (%d).", ret);
        return ret;
    }

    ret = WbIrqCtrl_register_handler(&dma_rx_entry, DMA_RX_IRQNUM);
    if (ret == 0)
    {
        ret = WbIrqCtrl_enable_irq(DMA_RX_IRQNUM);
    }
    if (ret != 0)
    {
        LOG_ERR("DMA IRQ setup failed (%d).", ret);
        return ret;
    }

    AxiDmaSg_rx_init(rx_packet, NULL);
    return 0;
}

int
main(void)
{
    bool do_sweep = (CONFIG_APP_PKT_WORDS == 0);
    size_t step = 0;
    int64_t t_last;
    int ret;

    printk("pluto_dma: AXI DMA receive test on CPU1\n");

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

    /* A CPU1 restart does not reset the PL. Clear the trigger bit. */
    (void)fpga_reg_writebit(&fpga_regfile, REG_CTRL, CTRL_TRIGGER, 0);

    /* Set the length before the DMA reset. The reset removes old data. */
    ret = set_pkt_words(do_sweep ? sweep[0] : CONFIG_APP_PKT_WORDS);
    if (ret != 0)
    {
        return ret;
    }

    ret = start_dma();
    if (ret != 0)
    {
        return ret;
    }

    t_last = k_uptime_get();
    while (1)
    {
        k_sleep(K_SECONDS(CONFIG_APP_REPORT_SECONDS));
        if (report((uint32_t)k_uptime_delta(&t_last)) && do_sweep)
        {
            step = (step + 1) % ARRAY_SIZE(sweep);
            (void)set_pkt_words(sweep[step]);
        }
    }

    return 0;
}
