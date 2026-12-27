/*******************************************************************************
 *  @file: rfic_check.h
 *
 *  @brief: Configuration check of the RFIC.
*******************************************************************************/
#ifndef RFIC_CHECK_H
#define RFIC_CHECK_H

#include <stdint.h>

/******************************************************************************
    [docexport rfic_check]
*//**
    @brief Compares the registers of the RFIC with the settings of ad9361_if.
    Prints one PASS or FAIL line for each item. The function changes the LO
    frequencies, the RX gain, and the TX attenuation, and sets them back. It
    does not turn TX on. Call it after ad9361_if_configure(), in 1R1T with RX1
    and TX1.
    @return The number of FAIL lines.
******************************************************************************/
uint32_t
rfic_check(void);

/******************************************************************************
    [docexport rfic_dump]
*//**
    @brief Prints all RFIC registers, 16 on each line.
******************************************************************************/
void
rfic_dump(void);
#endif
