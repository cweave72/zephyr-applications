# pluto_hello_fpga

Zephyr application for the `pluto_cpu1` board with the custom PL design. It
maps the PL peripherals with the `fpga_reg` library, connects the PL
interrupt controller (`WbIrqCtrl`) to the GIC, and tests the interrupt path
with a WbReg32 interrupt. It also reads the product ID of the AD9363.

The application requires the `pluto_demo` bitstream. The stock ADI bitstream
does not have these peripherals.

## PL peripherals

`FPGA_PERIPH_TABLE` in `src/fpga.h` has one `X(name, base_addr, size)` entry
for each PL peripheral. Each entry gives one `fpga_reg_t` object
`fpga_<name>`. To add a peripheral, add one entry to the table.

| Object         | HDL module | Base         | Size      |
| -------------- | ---------- | ------------ | --------- |
| `fpga_irqctrl` | WbIrqCtrl  | `0x40000000` | `0x10000` |
| `fpga_regfile` | WbRegFile  | `0x40010000` | `0x10000` |
| `fpga_ad9361`  | AD9361     | `0x40020000` | `0x10000` |

## Interrupts

WbIrqCtrl drives `IRQ_F2P[0]`. The PS7 setting `PCW_IRQ_F2P_MODE` is
`REVERSE`, with 1 `IRQ_F2P` input. Thus the GIC ID is 91 (see the header of
`src/fpga.c`). If the number of `IRQ_F2P` inputs changes, the GIC ID changes.

The Linux device tree must not use GIC ID 91.

## Start sequence

1. `fpga_init()` maps all table entries.
2. `fpga_irq_init()` disables all PL IRQs, connects `WbIrqCtrl_ISR()` to
   GIC ID 91 (level trigger), and enables GIC ID 91.
3. `init_rfic()` initializes the `ad9361_periph` module and resets the AD9363.
4. `main()` clears the WbReg32 `ICREG` and `CCREG` registers and enables
   WbReg32 IRQ 1 (`ICREG` bit 1).
5. `main()` registers `test_handler()` for WbIrqCtrl IRQ 1 and enables
   WbIrqCtrl IRQ 1.

## AD9363 product ID

Every 5 seconds, `main()` calls `read_rfic_id()`. This function uses the
`ad9361_periph` module. The PL SPI master reads AD9363 register `0x037`:

| Bits  | Field      | Value                      |
| ----- | ---------- | -------------------------- |
| `7:3` | Product ID | `00001` (AD9361 or AD9363) |
| `2:0` | Revision   | Silicon revision           |

`init_rfic()` sets the AD9363 to its reset state one time, at the start. If
`init_rfic()` fails, `main()` does not read the ID. If a read fails or the ID is
incorrect, the application writes an error message and continues. A value of `0x00` or `0xff` shows that the AD9363 does not answer.

The Linux `ad9361` driver must not use the AD9363 at the same time. Remove the
driver before the bitstream load (see below).

## IRQ test

The WbReg32 `Irq_o` output is WbIrqCtrl IRQ 1. Every 5 seconds, `main()`
writes 1 to `CCREG` bit 1 (maskselect write `0x00000003`). A software write
of 1 sets an enabled `CCREG` bit. `Irq_o` then goes high, and WbIrqCtrl
sets IRQ 1 pending.

`WbIrqCtrl_ISR()` calls `test_handler()`. The handler reads `CCREG`, writes
a log message, and clears `CCREG`. The handler must clear `CCREG` before it
returns: WbIrqCtrl clears pending at the acknowledge only if its input is
low.

| Register          | Address      | Value during the test |
| ----------------- | ------------ | --------------------- |
| WbIrqCtrl IRQMASK | `0x40000000` | `0x00000002`          |
| WbReg32 ICREG     | `0x40010004` | `0x00000002`          |
| WbReg32 CCREG     | `0x40010008` | `0x00000000`          |

To force an IRQ from Linux, write `fpga_reg 0x40010008 0x3`. Zephyr writes
one more `CCREG` log line. A read of `CCREG` after the write gives
`0x00000000`.

## Build and run

```
make BOARD=pluto_cpu1 PRISTINE=y build
make deploy
```

Load the custom PL bitstream before `make deploy`. An access to a PL address
without the bitstream causes an external abort on CPU1.

See `common/boards/adi/pluto_cpu1/README.md` for the Linux prerequisites.

## Load the bitstream with the stock device tree

The stock Linux device tree has drivers for the ADI PL cores. After a load
of the custom bitstream, these addresses have no AXI slave, and the
`axi-iic` driver uses GIC ID 91. Do these steps on the Pluto before
`make deploy`:

1. Convert the bitstream on the host:
   `bit2bin.py pluto_demo_top.bit pluto_demo.bit.bin`
   (`meta-pluto-platform/recipes-bsp/pluto-bitstream/files`).
2. Copy `pluto_demo.bit.bin` to `/lib/firmware` on the Pluto.
3. Stop CPU1 and remove the ADI PL drivers:

   ```
   echo stop > /sys/class/remoteproc/remoteproc0/state
   cd /sys/bus/platform/drivers
   echo 79024000.cf-ad9361-dds-core-lpc > cf_axi_dds/unbind
   echo 79020000.cf-ad9361-lpc          > cf_axi_adc/unbind
   echo spi0.0                          > /sys/bus/spi/drivers/ad9361/unbind
   echo 7c400000.dma-controller         > dma-axi-dmac/unbind
   echo 7c420000.dma-controller         > dma-axi-dmac/unbind
   echo 41600000.i2c                    > xiic-i2c/unbind
   ```

4. Load the bitstream:

   ```
   echo pluto_demo.bit.bin > /sys/class/fpga_manager/fpga0/firmware
   cat /sys/class/fpga_manager/fpga0/state
   ```

   The state is `operating`.

To use the stock bitstream again, reboot the Pluto.

## Expected output

```
[cpu1] pluto_hello_fpga: custom PL design on CPU1
[cpu1] [00:00:00.000,000] <inf> fpga: WbIrqCtrl connected to GIC IRQ 91.
[cpu1] [00:00:00.000,000] <inf> pluto_hello_fpga: PL init done.
[cpu1] [00:00:05.000,000] <inf> pluto_hello_fpga: CCREG = 0x00000002
[cpu1] [00:00:05.000,000] <inf> pluto_hello_fpga: AD9363 product ID = 0x0a (revision 2)
[cpu1] [00:00:05.000,000] <inf> pluto_hello_fpga: Hello.
[cpu1] [00:00:10.000,000] <inf> pluto_hello_fpga: CCREG = 0x00000002
[cpu1] [00:00:10.000,000] <inf> pluto_hello_fpga: AD9363 product ID = 0x0a (revision 2)
[cpu1] [00:00:10.000,000] <inf> pluto_hello_fpga: Hello.
```

The `CCREG` line comes from the handler in interrupt context.
