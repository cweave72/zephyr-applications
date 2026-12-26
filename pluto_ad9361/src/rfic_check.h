/*******************************************************************************
 *  @file: rfic_check.h
 *
 *  @brief: Configuration check of the RFIC.
*******************************************************************************/
#ifndef RFIC_CHECK_H
#define RFIC_CHECK_H

#include <stdint.h>
#include "ad9361_noos.h"

/******************************************************************************
    [docexport rfic_check]
*//**
    @brief Compares the configuration of the RFIC with the requested values.
    Prints one PASS or FAIL line for each item. The function changes the LO
    frequencies, the RX gain, and the state. At the end, the RFIC has the
    requested settings and is in FDD independent mode, with RX on and TX off.
    @param[in] phy  Driver object from ad9361_noos_start().
    @param[in] cfg  Radio settings that ad9361_noos_start() used.
    @return The number of FAIL lines.
******************************************************************************/
uint32_t
rfic_check(struct ad9361_rf_phy *phy, const ad9361_noos_cfg_t *cfg);

/******************************************************************************
    [docexport rfic_print_status]
*//**
    @brief Prints the lock bits, state, temperature, gain, and RSSI.
    @param[in] phy  Driver object from ad9361_noos_start().
******************************************************************************/
void
rfic_print_status(struct ad9361_rf_phy *phy);

/******************************************************************************
    [docexport rfic_dump]
*//**
    @brief Prints all RFIC registers, 16 on each line.
    @param[in] phy  Driver object from ad9361_noos_start().
******************************************************************************/
void
rfic_dump(struct ad9361_rf_phy *phy);
#endif
