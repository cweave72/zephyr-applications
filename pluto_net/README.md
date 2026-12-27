# pluto_net

TCP RPC server on Pluto CPU1. The network link goes through the shared memory
pipe to the Linux interface `amp0`.

| Item           | Value                                                           |
| -------------- | --------------------------------------------------------------- |
| Board          | `pluto_cpu1`                                                    |
| Zephyr address | `192.168.3.2/24`, gateway `192.168.3.1`                         |
| RPC server     | Port 3001, ProtoRpc with COBS framing, one client at a time     |
| RPC callsets   | `system`, `rtosutils` (`src/rpc.c`)                             |
| Data channel   | Sends back all bytes of `/dev/amp_pipe0`                        |
| Personality    | `pluto-net` in `pluto-personalities`                            |

## Build

```
make BOARD=pluto_cpu1 build
```

## Use

The personality `pluto-net` starts the application. It forwards port 13001 of
the Pluto to port 3001 of Zephyr. On the host PC:

```
rtosutils-cli --ip 192.168.2.1 get-tasks
```

## Limits

- The RPC server has no authentication. `DumpMem` in the `system` callset reads any address that the client gives.
- The board has no entropy driver. The application uses `CONFIG_TEST_RANDOM_GENERATOR`, so TCP sequence numbers are predictable.
