# pluto_dma

Zephyr application for the `pluto_cpu1` board. It tests the receive path (S2MM)
of the AXI DMA with the `AxiDmaSg` module. The PL sends count packets. The
application sets the packet length and checks each word.

The application does not use the AD9363.

## PL design

The application requires the `pluto_demo` bitstream with the packet generator.

| Object         | HDL module | Base         | Function                    |
| -------------- | ---------- | ------------ | --------------------------- |
| `fpga_irqctrl` | WbIrqCtrl  | `0x40000000` | `s2mm_introut` is IRQ 3     |
| `fpga_regfile` | WbReg32    | `0x40010000` | PKTLEN register             |
| `fpga_dma`     | AXI DMA    | `0x40400000` | Registers of the DMA        |

The generator must obey these rules:

- A packet has PKTLEN words. Word `i` has the value `i`.
- `TLAST` is high on the last word.
- A new PKTLEN value applies from the start of a packet.
- Each packet has one status packet: a flag word, then the five words below.

| App word | Value                                         |
| -------- | --------------------------------------------- |
| 0        | Packet counter. Increments with each packet.  |
| 1        | `0xaaaaaaaa`                                  |
| 2        | `0xbbbbbbbb`                                  |
| 3        | `0xcccccccc`                                  |
| 4        | `0xdddddddd`                                  |

## Packet length

The PKTLEN register is WbReg32 RW1, address `0x40010010`. The unit is one 32-bit
word. The application writes it and reads it back.

| Option                      | Default | Function                                  |
| --------------------------- | ------- | ----------------------------------------- |
| `CONFIG_APP_PKT_WORDS`      | 0       | Packet length in words. 0 is the sweep.   |
| `CONFIG_APP_REPORT_SECONDS` | 5       | Time for each report and each sweep step. |

The sweep uses 64, 256, 1024, 2048, and 4080 words, then starts again. To
change the lengths, edit `sweep[]` in `src/main.c`.

The maximum is 4080 words (16320 bytes), the size of one DMA buffer with
`CONFIG_AXIDMASG_NUM_DATABLKS=255`.

Do not write PKTLEN from Linux during the test. The application then reports
length errors.

## Checks

| Error    | Cause                                                             |
| -------- | ----------------------------------------------------------------- |
| length   | The number of bytes is not PKTLEN * 4.                            |
| data     | A word is not equal to its index.                                 |
| status   | App word 1, 2, 3, or 4 is incorrect.                              |
| sequence | The packet counter did not increment by 1.                        |

The application ignores the first packet. The PL sends data before the DMA
starts, so this packet can be incomplete. After a new PKTLEN value, the
application accepts the old length until the first packet with the new length.

The PL stops the stream while no buffer is free. Thus the data rate shows the
speed of the check on CPU1, not the maximum speed of the DMA.

## Copy measurement

`CONFIG_APP_COPY=y` measures the time to move a packet out of the non-cached DMA
buffer. The application copies each packet to a cached buffer with `memcpy()`,
then checks the copy. On this board, `memcpy()` is the function of the
`FastMemcpy` module. It reads 32 bytes at a time.

```
west build -p always -b pluto_cpu1 pluto_dma -- -DCONFIG_APP_COPY=y
```

Each report then has a second line:

```
[cpu1]       Copy: <n> KB/s, <n> ns for each packet
```

| Value                   | Contents                                     |
| ----------------------- | -------------------------------------------- |
| `KB/s` in the PASS line | All work: interrupt, driver, copy, and check |
| `KB/s` in the Copy line | Only the `memcpy()` calls                    |

1 KB is 1000 bytes. Interrupts are off during each copy, so the copy time contains
no ISR. The DMA and CPU0 use the same memory, so their accesses are part of the
result.

## ILA trigger

The application sends a pulse on WbReg32 `BitOut(1)` (CTRL bit 1) when it finds a
failure. The PL connects this bit to the ILA probe `TestTrigger` (`probe10`).

| Failure                          | Time of the pulse              |
| -------------------------------- | ------------------------------ |
| Error in a packet                | After the check of the packet  |
| No packets, or no new length     | At each report                 |

The pulse comes later than the failure on the stream. Up to 16 packets can wait
for the check in the DMA buffers. The ILA holds 4096 clocks, so the capture can
start after the failure. To capture the failure itself, trigger on the stream
signals.

To send a pulse from Linux, write `0x3`, then `0x2`, to `0x40010000`.

## Build and run

```
make BOARD=pluto_cpu1 PRISTINE=y build
```

The personality `pluto-demo` loads the bitstream and starts the application.
Stop it, replace the two files, then start it again:

```
ssh root@192.168.2.1 'personality stop'
ssh root@192.168.2.1 'cat > /lib/firmware/pluto-demo/fpga.bin' < pluto_demo_top.bit.bin
ssh root@192.168.2.1 'cat > /lib/firmware/pluto-demo/zephyr.elf' < build/zephyr/zephyr.elf
ssh root@192.168.2.1 'personality start pluto-demo'
```

The files are in RAM. A reboot removes them. Do not load the bitstream while the
ADI drivers of Linux are bound. The personality unbinds them first.

## Expected output

The packet counts and the data rates are different on each run.

```
[cpu1] pluto_dma: AXI DMA receive test on CPU1
[cpu1] PASS    64 words: <n> packets, <n> KB/s, errors: length 0, data 0, status 0, sequence 0
[cpu1] PASS   256 words: <n> packets, <n> KB/s, errors: length 0, data 0, status 0, sequence 0
```
