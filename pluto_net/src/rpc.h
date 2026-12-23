#ifndef RPC_H
#define RPC_H

/** @brief Starts the TCP RPC server on port CONFIG_TCPRPCSERVER_PORT.
    @return Returns 0 on success, negative on error. */
int
rpc_init(void);

#endif
