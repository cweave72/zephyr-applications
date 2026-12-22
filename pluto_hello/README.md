# pluto_hello

First Zephyr application for CPU1 of the ADALM-PLUTO. Linux on CPU0 starts the
program through remoteproc. The program writes to the console that Linux also
uses.

## Purpose

The application is the smallest test of the `pluto_cpu1` board. It shows
that the parts of the board operate together:

- The banner shows that CPU1 starts and that the console operates. The MPIDR
  value identifies the core: `0x80000001` is CPU1.
- The banner also shows the timer clock rate that the board uses. The rate
  must agree with the Linux timer prescaler (board manual, section 3.1).
- The log line every 10 seconds shows that the system timer, its interrupt,
  the scheduler, and the log subsystem operate. Compare the uptime values with
  a clock to make sure that the time is correct.

The interval is 10 seconds and not 1 second, because the output mixes with
the Linux console. A short interval would fill the Linux console.

Read the board manual `common/boards/adi/pluto_cpu1/README.md` first. It
tells how Linux starts CPU1 and why the board operates as it does.

## Requirements

- Linux on the Pluto with the AMP device tree and the `zynq_remoteproc`
  module (board manual, section 10.1).
- ssh access to the Pluto. `PLUTO_HOST` is the ssh host name. The default is
  `pluto`.

## Build and run

1. Build: `make BOARD=pluto_cpu1 PRISTINE=y build`.
2. Copy the program to the Pluto and start it: `make deploy`.
3. Look at the serial console (115200 baud).

`make deploy` copies `build/zephyr/zephyr.elf` to `/lib/firmware` on the
Pluto. If CPU1 runs, it stops CPU1 first. Then it starts CPU1 with the new
program. `make reset` restarts CPU1 with the program that is on the Pluto.

To stop the program, write `stop` on the Pluto:

```
echo stop > /sys/class/remoteproc/remoteproc0/state
```

Linux then uses CPU1 again.

## Expected output

```
[cpu1] *** Booting Zephyr OS build v4.0.0 ***
[cpu1] Hello from Zephyr 4.0.0 on pluto_cpu1
[cpu1] MPIDR 0x80000001, timer 166666665 Hz
[cpu1] [00:00:00.000,000] <inf> pluto_hello: count 0, uptime 0 ms
[cpu1] [00:00:10.000,000] <inf> pluto_hello: count 1, uptime 10000 ms
```

The `[cpu1] ` prefix comes from the board console driver. It identifies the
Zephyr lines between the Linux lines.

If there is no output, see the board manual, chapter 12.

## Trace console

Use the trace console when no serial cable is connected. Zephyr then writes
to a memory buffer, and Linux shows the buffer as a file.

1. Build:

   ```
   make BOARD=pluto_cpu1 PRISTINE=y build \
       CMAKE_OPTS="-DCONFIG_PLUTO_CPU1_TRACE_CONSOLE=y -DCONFIG_UART_CONSOLE=n"
   ```

2. Copy and start: `make deploy`.
3. Read the output on the Pluto:
   `cat /sys/kernel/debug/remoteproc/remoteproc0/trace0`.
