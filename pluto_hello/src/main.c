/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Hello world for Zephyr on Pluto CPU1. Linux starts the program through
 * remoteproc. The output goes to the shared console UART.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/version.h>

LOG_MODULE_REGISTER(pluto_hello, LOG_LEVEL_INF);

int main(void)
{
	uint32_t count = 0;

	printk("Hello from Zephyr %s on %s\n", KERNEL_VERSION_STRING, CONFIG_BOARD);
	printk("MPIDR 0x%08x, timer %u Hz\n", read_mpidr(),
	       CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC);

	while (1) {
		LOG_INF("count %u, uptime %lld ms", count++, k_uptime_get());
		k_sleep(K_SECONDS(10));
	}

	return 0;
}
