# pluto_ad9361

Zephyr application for the `pluto_cpu1` board. It configures the AD9363 of the
ADALM-PLUTO with `ad9361_if` (`common/modules/ad9361_noos`) and checks the
configuration. Then it runs an RPC server for the remote control of the RFIC. It
does not process samples.

The application requires the `pluto_demo` bitstream with the maskselect
`CONTROL` register and `CTRL_OUT` in `STATUS` (2026-12-27 or later).

## Radio settings

`radio_cfg` in `src/main.c` contains the start settings. RX is on and TX is off
after the start. The RPC server can change the settings.

| Setting        | Value                                                                                      |
| -------------- | ------------------------------------------------------------------------------------------ |
| RX LO          | 2400 MHz                                                                                   |
| TX LO          | 2450 MHz                                                                                   |
| Bandwidth mode | `AD9361_IF_BW_20M`: 20 MHz, 30.72 MSPS. The bitstream operates only with this mode in 1R1T |
| Channel mode   | 1R1T, FDD                                                                                  |
| RX gain        | 30 dB, manual                                                                              |
| TX attenuation | 89.75 dB (maximum)                                                                         |
| `CtrlOut` pins | Over-range flags (`AD9361_IF_CTRL_OUT_OVERRANGE`)                                      |

The board wiring comes from the devicetree. See
`common/boards/adi/pluto_cpu1/README.md`, sections 3.2 to 3.4.

## Remote control

| Item              | Value                                                               |
| ----------------- | ------------------------------------------------------------------- |
| Zephyr address    | `192.168.3.2`, on the network link to Linux (`amp0`)                |
| RPC server        | Port 3001, `CONFIG_TCPRPCSERVER_PORT` in `boards/pluto_cpu1.conf`   |
| Port on the Pluto | 13001. `40_iptables.sh` of the personality forwards it to port 3001 |
| Callsets          | `ad9361`, `rtosutils`                                               |

The port 13001 is the default of the Python tools. On the host PC:

```
ad9361-cli --ip 192.168.2.1 status
rtosutils-cli --ip 192.168.2.1 get-tasks
```

`python/ad9361/README.md` describes all commands.

**The RPC server has no access protection.** Each host that reaches port 13001
can turn TX on.

## Kconfig

| Option                  | Default | Function                                                       |
| ----------------------- | ------- | -------------------------------------------------------------- |
| `CONFIG_APP_REF_CLK_HZ` | 0       | Measured reference clock of the unit in Hz. 0 = nominal 40 MHz |
| `CONFIG_APP_RFIC_DUMP`  | `n`     | Print all RFIC registers after the start                       |

`prj.conf` sets `CONFIG_APP_REF_CLK_HZ` for one ADALM-PLUTO. Change the value for
your unit, or set 0. The board manual tells how to read the value.

## Configuration check

The application calculates the clocks and the LO frequencies from the registers
of the RFIC. It prints one `PASS` or `FAIL` line for each item:

- Lock of the BBPLL, the RX PLL, the TX PLL, and the MMCM
- BBPLL frequency and sample rates
- LO frequencies, and 11 more frequencies from 325 MHz to 3.8 GHz
- Bandwidth, RX gain, TX attenuation, and `CtrlOut` pointer
- State of the RFIC: FDD, RX on, TX off
- Number of SPI errors

The check does not turn TX on. The calibration of the driver operates TX for a
short time at each start.

The check does not measure the RF signal. The calculated LO frequency is only as
accurate as the reference clock value.

## Build and run

```
make BOARD=pluto_cpu1 PRISTINE=y build
```

The personality `pluto-demo` loads the bitstream and starts the application. It
needs version 0.1.2 or later for the port forward. Replace its application, then
start it again:

```
ssh root@192.168.2.1 'cat > /lib/firmware/pluto-demo/zephyr.elf' < build/zephyr/zephyr.elf
ssh root@192.168.2.1 'personality stop; personality start pluto-demo'
```

The files are in RAM. A reboot removes them. Do not load the bitstream while the
ADI drivers of Linux are bound. The personality unbinds them first.

## Expected output

```
[cpu1] pluto_ad9361: no-OS AD9361 driver on CPU1
[cpu1] PASS  BBPLL lock             requested 1, actual 1
...
[cpu1] Configuration check: PASS, 0 failed
[cpu1] lock: BBPLL 1, RX 1, TX 1, MMCM 1; state 0xa; 31579 mdegC; RX on, TX off; SPI errors 0
[cpu1] RX1 over-range: LMT 0, ADC 0
```

The two status lines repeat every 5 seconds. The first temperature value is too
high.
