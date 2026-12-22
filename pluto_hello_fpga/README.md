# pluto_hello_fpga

Zephyr application for the `pluto_cpu1` board. It reads the PL registers of
the Pluto stock bitstream with the `fpga_reg` library. Linux reads the same
registers with the Linux `fpga_reg` tool.

The application only reads. Linux owns these ADI cores.

| Core                          | Base         | Version register |
| ----------------------------- | ------------ | ---------------- |
| `cf-ad9361-lpc` (RX)          | `0x79020000` | `0x000a0300`     |
| `cf-ad9361-dds-core-lpc` (TX) | `0x79024000` | `0x00090262`     |
| `axi-dmac` (RX DMA)           | `0x7C400000` | `0x00040563`     |

The application does these steps:

1. It reads the version register of each core and compares it with the
   expected value.
2. Every 2 seconds, it reads the scratch registers (`+0x8`) of the RX and TX
   cores. It writes a log line when a value changes.

## Build and run

```
make BOARD=pluto_cpu1 PRISTINE=y build
make deploy
```

See `common/boards/adi/pluto_cpu1/README.md` for the Linux prerequisites.

## Expected output

```
[cpu1] pluto_hello_fpga: PL registers from CPU1
[cpu1] RX (cf-ad9361-lpc)           base 0x79020000 version 0x000a0300 OK
[cpu1] RX (cf-ad9361-lpc)           scratch 0x00000000
[cpu1] TX (cf-ad9361-dds-core-lpc)  base 0x79024000 version 0x00090262 OK
[cpu1] TX (cf-ad9361-dds-core-lpc)  scratch 0x00000000
[cpu1] RX DMA (axi-dmac)            base 0x7c400000 version 0x00040563 OK
[cpu1] Version check: PASSED
[cpu1] Watching the scratch registers (+0x8) every 2 s.
```

## Linux to Zephyr test

Write a scratch register on Linux:

```
fpga_reg 0x79020008 0x5a5a1234
```

Zephyr writes this line in 2 seconds or less:

```
[cpu1] [00:00:12.001,000] <inf> pluto_hello_fpga: RX (cf-ad9361-lpc) scratch 0x00000000 -> 0x5a5a1234
```

Set the register back to 0 after the test: `fpga_reg 0x79020008 0`.
