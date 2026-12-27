/*******************************************************************************
 *  @file: rpc.c
 *
 *  @brief: ProtoRpc server over TCP with COBS framing.
 *
 *  The host reads the list of callsets from the server. To add a callset, add
 *  it to the callsets table.
*******************************************************************************/
#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "TcpRpcServer.h"
#include "ProtoRpc.h"
#include "ad9361_rpc.h"
#include "RtosUtilsRpc.h"
#include "RtosUtilsRpc.pb.h"
#include "rpc.h"

LOG_MODULE_DECLARE(pluto_ad9361);

/* The no-OS driver runs in the RPC thread. */
#define RPC_STACK_SIZE  (16*1024)
#define RPC_PRIO        8

static ProtoRpc_Callset_Entry callsets[] = {
    PROTORPC_ADD_CALLSET(0, ad9361_rpc_resolver, ad9361_Callset),
    PROTORPC_ADD_CALLSET(1, RtosUtilsRpc_resolver, rtosutils_Callset),
};

static TcpRpcServer tcp_rpc;
static ProtoRpc rpc;

int
rpc_init(void)
{
    uint32_t size = 0;
    uint32_t k;

    for (k = 0; k < PROTORPC_ARRAY_LENGTH(callsets); k++)
    {
        size = MAX(size, callsets[k].size);
    }

    rpc.call_frame             = k_malloc(ProtoRpcHeader_size + size);
    rpc.reply_frame            = k_malloc(ProtoRpcHeader_size + size);
    rpc.callset_call_buf       = k_malloc(size);
    rpc.callset_call_buf_size  = size;
    rpc.callset_reply_buf      = k_malloc(size);
    rpc.callset_reply_buf_size = size;
    rpc.callsets               = callsets;
    rpc.num_callsets           = PROTORPC_ARRAY_LENGTH(callsets);

    if (!rpc.call_frame || !rpc.reply_frame ||
        !rpc.callset_call_buf || !rpc.callset_reply_buf)
    {
        LOG_ERR("Error allocating the RPC buffers.");
        return -ENOMEM;
    }

    return TcpRpcServer_init(&tcp_rpc, &rpc, CONFIG_TCPRPCSERVER_PORT,
                             RPC_STACK_SIZE, RPC_PRIO);
}
