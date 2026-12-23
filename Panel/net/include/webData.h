/*!****************************************************************************
 * @file		webData.h
 * @author		d_el
 * @version		V1.0
 * @date		Dec 23, 2026
 * @copyright	License (MIT). Copyright (c) 2026 Storozhenko Roman
 * @brief		Data of the batteries and the inverter for the web page
 */

#ifndef webData_H
#define webData_H

#ifdef __cplusplus
extern "C" {
#endif

/*!****************************************************************************
 * Include
 */
#include "htmlPage.h"

/*!****************************************************************************
 * Function declaration
 * Payload is valid until the next call of any of these functions
 */
urlData_type webData_battery(void); // Measurements and state of all online batteries
urlData_type webData_batteryInfo(void); // Identifiers and settings of all online batteries
urlData_type webData_inverter(void);

#ifdef __cplusplus
}
#endif

#endif //webData_H
/******************************** END OF FILE ********************************/
