# Builds pipe_check for Linux on the Pluto (CPU0).
# Set CROSS_COMPILE, and SYSROOT if the compiler has no default sysroot.
CC      := $(CROSS_COMPILE)gcc
CFLAGS  ?= -O2 -Wall -Wextra
ifneq ($(SYSROOT),)
CFLAGS  += --sysroot=$(SYSROOT)
endif

pipe_check: pipe_check.c
	$(CC) $(CFLAGS) $(ARCHFLAGS) -o $@ $<

.PHONY: clean
clean:
	rm -f pipe_check
