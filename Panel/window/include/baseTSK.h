/*!****************************************************************************
 * @file		base.h
 * @author		d_el - Storozhenko Roman
 * @version		V1.0
 * @date		01.01.2015
 * @copyright	The MIT License (MIT). Copyright (c) 2020 Storozhenko Roman
 * @brief		This task is base GUI
 */
#ifndef BASE_H
#define BASE_H

/*!****************************************************************************
 * Include
 */
#include <stdint.h>
#include "display.h"

/*!****************************************************************************
 * Function declaration
 */
void baseTSK(void *pPrm);

// Battery screens. Returns on key Mode, or if there are no batteries.
// singlePage - show only this page, otherwise key Next switches the pages
void batInfo(Disp& disp, uint8_t page, bool singlePage);

enum {
	INV_STATE = 0,
	INV_BATTERY,	// Battery and its limits
	INV_POWER,
	INV_BMS,		// What the inverter received from the BMS
	INV_FAULTS,
	INV_ENERGY,		// Energy today
	INV_ID,			// Identifiers
	INV_NUMBER
};

// Inverter screens INV_xxx. Returns on key Mode
void invertorInfo(Disp& disp, uint8_t page);

#endif //BASE_H
/******************************** END OF FILE ********************************/
