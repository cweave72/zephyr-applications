# pluto_ad9361

Zephyr application for the `pluto_cpu1` board. It configures the AD9363 of the
ADALM-PLUTO with the no-OS driver (`common/modules/ad9361_noos`) and checks the
configuration. It does not process samples.

The application requires the `pluto_demo` bitstream with the maskselect
`CONTROL` register (2026-12-26 or later).

## Radio settings

`radio_cfg` in `src/main.c` contains the settings. RX is on and TX is off after
the start.

| Setting        | Value                                                  |
| -------------- | ------------------------------------------------------ |
| RX LO          | 2400 MHz                                               |
| TX LO          | 2450 MHz                                               |
| Bandwidth      | 18 MHz                                                 |
| Sample rate    | 30.72 MSPS. The bitstream operates only with this rate |
| RX gain        | 30 dB, manual                                          |
| TX attenuation | 89.75 dB (maximum)                                     |

The board wiring comes from the devicetree. See
`common/boards/adi/pluto_cpu1/README.md`, sections 3.2 to 3.4.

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
- BBPLL, ADC, DAC, and sample clocks
- LO frequencies, and 11 more frequencies from 325 MHz to 3.8 GHz
- Bandwidth, RF ports, RX gain, and TX attenuation
- State of the RFIC for each level of `RX_ON` and `TX_ON`
- Number of SPI errors

In FDD independent mode, the state register always shows FDD. Thus the check of
`RX_ON` and `TX_ON` uses the TDD mode for a short time. During the start and this
check, TX is on for a short time with the maximum attenuation.

The check does not measure the RF signal. The calculated LO frequency is only as
accurate as the reference clock value.

## Build and run

```
make BOARD=pluto_cpu1 PRISTINE=y build
make deploy
```

Before `make deploy`:

1. Stop CPU1 and remove the ADI PL drivers of Linux.
2. Load the `pluto_demo` bitstream.

`pluto_hello_fpga/README.md` gives the commands. Linux must not use the AD9363
while the application runs.

## Expected output

```
[cpu1] pluto_ad9361: no-OS AD9361 driver on CPU1
[cpu1] PASS  BBPLL lock             requested 1, actual 1
...
[cpu1] Configuration check: PASS, 0 failed
[cpu1] lock: BBPLL 1, RX 1, TX 1, MMCM 1; state 0xa; 27193 mdegC; gain 30 dB; RSSI -86750 mdB
```

The status line repeats every 5 seconds. The first temperature value is too
high.
