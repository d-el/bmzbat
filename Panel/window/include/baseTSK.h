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

// Battery screens. Returns on key Mode, or if there are no batteries
void batInfo(Disp& disp, uint8_t page);

#endif //BASE_H
/******************************** END OF FILE ********************************/
