/*******************************************************************************
 *  @file: main.c
 *
 *  @brief: pluto_net: Zephyr on CPU1 with the AMP pipe to Linux.
 *
 *  - Runs a TCP RPC server on 192.168.3.2, port 3001 (boards/pluto_cpu1.conf).
 *  - Sends back all bytes that Linux writes to /dev/amp_pipe0.
*******************************************************************************/
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "amp_pipe.h"
#include "rpc.h"

LOG_MODULE_REGISTER(pluto_net, LOG_LEVEL_INF);

int
main(void)
{
    static uint8_t buf[8192];
    ssize_t len;
    int ret;

    ret = rpc_init();
    if (ret < 0)
    {
        LOG_ERR("Error starting the RPC server: %d", ret);
    }

    LOG_INF("Data channel echo started.");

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
