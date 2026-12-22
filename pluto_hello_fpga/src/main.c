/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * pluto_hello_fpga: read the PL registers of the Pluto stock bitstream from
 * Zephyr on CPU1. Linux reads the same registers with fpga_reg.
 *
 * The program only reads. Linux owns these ADI cores.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "fpga_reg.h"

LOG_MODULE_REGISTER(pluto_hello_fpga, LOG_LEVEL_INF);

#define CORE_SIZE       0x1000
#define REG_VERSION     0x0
#define REG_SCRATCH     0x8
#define POLL_INTERVAL   K_SECONDS(2)

struct pl_core {
	const char *name;
	uint32_t base;
	uint32_t version;   /* Expected value of the version register. */
	bool has_scratch;
	fpga_reg_t reg;
	uint32_t scratch;   /* Last scratch value. */
};

/* ADI cores of the stock bitstream (Linux device tree). */
static struct pl_core cores[] = {
	{ "RX (cf-ad9361-lpc)", 0x79020000, 0x000a0300, true },
	{ "TX (cf-ad9361-dds-core-lpc)", 0x79024000, 0x00090262, true },
	{ "RX DMA (axi-dmac)", 0x7c400000, 0x00040563, false },
};

int main(void)
{
	uint32_t val;
	int errors = 0;

	printk("pluto_hello_fpga: PL registers from CPU1\n");

	ARRAY_FOR_EACH_PTR(cores, c) {
		if (fpga_reg_init(&c->reg, c->base, CORE_SIZE) != 0 ||
		    fpga_reg_read32(&c->reg, REG_VERSION, &val) != 0) {
			LOG_ERR("%s: init or read failed", c->name);
			errors++;
			continue;
		}

		printk("%-28s base 0x%08x version 0x%08x %s\n", c->name, c->base,
		       val, (val == c->version) ? "OK" : "MISMATCH");
		if (val != c->version) {
			errors++;
		}

		if (c->has_scratch &&
		    fpga_reg_read32(&c->reg, REG_SCRATCH, &c->scratch) == 0) {
			printk("%-28s scratch 0x%08x\n", c->name, c->scratch);
		}
	}

	printk("Version check: %s\n", errors ? "FAILED" : "PASSED");
	printk("Watching the scratch registers (+0x%x) every 2 s.\n", REG_SCRATCH);

	while (1) {
		k_sleep(POLL_INTERVAL);

		ARRAY_FOR_EACH_PTR(cores, c) {
			if (!c->has_scratch || !c->reg.mapped ||
			    fpga_reg_read32(&c->reg, REG_SCRATCH, &val) != 0) {
				continue;
			}
			if (val != c->scratch) {
				LOG_INF("%s scratch 0x%08x -> 0x%08x", c->name,
					c->scratch, val);
				c->scratch = val;
			}
		}
	}

	return 0;
}
