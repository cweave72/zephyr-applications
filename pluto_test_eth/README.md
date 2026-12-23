# pluto_test_eth

Test application for the `eth_amppipe` driver on Pluto CPU1. The driver is in
`drivers/net/eth_amppipe` in `zephyr-common`. The other end of the link is the
Linux interface `amp0`.

| Item            | Value                                     |
| --------------- | ----------------------------------------- |
| Board           | `pluto_cpu1`                              |
| Zephyr address  | `192.168.3.2/24`, gateway `192.168.3.1`   |
| Linux address   | `192.168.3.1/24` on `amp0`                |
| ICMP echo       | Network stack                             |
| TCP echo        | Port 12001                                |
| Speed test      | TCP and UDP port 5001 (iperf version 2)   |
| Data channel    | Sends back all bytes of `/dev/amp_pipe0`  |

## Build and run

1. Build the application:

   ```
   make BOARD=pluto_cpu1 build
   ```

2. Copy the program to the Pluto:

   ```
   scp -O build/zephyr/zephyr.elf root@192.168.2.1:/lib/firmware/pluto_test_eth.elf
   ```

3. On the Pluto, start CPU1:

   ```
   echo pluto_test_eth.elf > /sys/class/remoteproc/remoteproc0/firmware
   echo start > /sys/class/remoteproc/remoteproc0/state
   ```

4. On the Pluto, do a test of the link:

   ```
   ping 192.168.3.2
   ```

## Limits

The board has no entropy driver. The application uses
`CONFIG_TEST_RANDOM_GENERATOR`, so TCP sequence numbers are predictable.
