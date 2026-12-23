/*******************************************************************************
 *  @file: main.c
 *
 *  @brief: pluto_test_eth: test of the eth_amppipe driver on Pluto CPU1.
 *
 *  The address is 192.168.3.2 (prj.conf). The application has:
 *  - The ICMP echo of the network stack (ping).
 *  - A TCP echo server, port 12001.
 *  - A TCP and a UDP speed test server, port 5001 (iperf version 2).
 *  - The data channel echo on /dev/amp_pipe0, so that a test can use the data
 *    rings and the network rings at the same time.
*******************************************************************************/
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/zperf.h>
#include "amp_pipe.h"
#include "TcpEcho.h"

LOG_MODULE_REGISTER(pluto_test_eth, LOG_LEVEL_INF);

#define ECHO_PORT   12001
#define ZPERF_PORT  5001

static TcpEcho tcp_echo;

/* user_data is the name of the protocol. */
static void
zperf_cb(enum zperf_status status, struct zperf_results *result,
         void *user_data)
{
    const char *name = user_data;
    uint32_t kbps = 0;

    if (status == ZPERF_SESSION_ERROR)
    {
        LOG_ERR("%s speed test error", name);
    }
    if (status != ZPERF_SESSION_FINISHED)
    {
        return;
    }
    if (result->time_in_us > 0)
    {
        kbps = (uint32_t)(result->total_len * 8U * 1000U / result->time_in_us);
    }
    LOG_INF("%s received %u KB, %u kbit/s, %u packets lost", name,
            (uint32_t)(result->total_len / 1024U), kbps,
            result->nb_packets_lost);
}

static void
start_servers(void)
{
    static uint8_t tcp_buf[4096];
    struct zperf_download_params params = { .port = ZPERF_PORT };
    int ret;

    ret = TcpEcho_init(&tcp_echo, ECHO_PORT, tcp_buf, sizeof(tcp_buf), 4096,
                       "tcp_echo", 8);
    if (ret < 0)
    {
        LOG_ERR("Error starting the TCP echo server: %d", ret);
    }

    ret = zperf_tcp_download(&params, zperf_cb, "TCP");
    if (ret < 0)
    {
        LOG_ERR("Error starting the TCP speed test server: %d", ret);
    }

    ret = zperf_udp_download(&params, zperf_cb, "UDP");
    if (ret < 0)
    {
        LOG_ERR("Error starting the UDP speed test server: %d", ret);
    }
}

int
main(void)
{
    static uint8_t buf[8192];
    ssize_t len;

    start_servers();
    LOG_INF("Servers started.");

    while (1)
    {
        len = amp_pipe_read(buf, sizeof(buf), K_FOREVER);
        if (len > 0)
        {
            len = amp_pipe_write(buf, len, K_FOREVER);
        }
        if (len < 0)
        {
            LOG_ERR("Data channel stopped: %d", (int)len);
            return 0;
        }
    }
}
