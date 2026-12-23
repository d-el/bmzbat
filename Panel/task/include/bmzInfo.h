/*!****************************************************************************
 * @file		bmzInfo.h
 * @author		d_el
 * @version		V1.0
 * @date		Dec 23, 2026
 * @copyright	License (MIT). Copyright (c) 2026 Storozhenko Roman
 * @brief		Battery identifiers and settings, read once by SDO when the battery is found
 */

#ifndef bmzInfo_H
#define bmzInfo_H

/*!****************************************************************************
 * Include
 */
#include <stddef.h>
#include <stdint.h>

/*!****************************************************************************
 * Typedef
 */
struct BatteryInfo{
	enum block_t{
		BLOCK_VENDOR,
		BLOCK_MODEL,
		BLOCK_BATCH,
		BLOCK_SERIAL,
		BLOCK_NUMBER
	};

	enum value_t{
		VAL_FW_VERSION, // X_XX
		VAL_MFG_DATE, // Unix time
		VAL_LOT,
		VAL_FLASH_DATE, // Unix time
		VAL_OVP_L1, // mV
		VAL_OVP_L1_REC,
		VAL_OVP_L2,
		VAL_OVP_MAX,
		VAL_UVP_WARN,
		VAL_UVP_WORK,
		VAL_UVP_CUTOFF,
		VAL_UVP_DEEP,
		VAL_BAL_START,
		VAL_BAL_DELTA,
		VAL_BAL_CELL_MIN,
		VAL_BAL_EXT_MIN,
		VAL_OTP_L1, // °C
		VAL_OTP_L2,
		VAL_UTP_L1,
		VAL_UTP_L2,
		VAL_CURRENT_LIMIT1, // As is
		VAL_CURRENT_LIMIT2,
		VAL_NODE_ID,
		VAL_CONFIG_VERSION,
		VAL_NUMBER
	};

	enum state_t{
		STATE_NONE,
		STATE_READING,
		STATE_DONE
	};

	struct{
		uint8_t data[16];
		uint8_t len;
	}blocks[BLOCK_NUMBER] = {};
	int32_t values[VAL_NUMBER] = {};
	uint32_t valid = 0; // Bitmask of the received values
	state_t state = STATE_NONE;

	bool is_valid(value_t number) const { return valid & (1UL << number); }
	void get_block(block_t number, char* str, size_t size) const; // ASCII, or HEX if there are not printable characters
	void get_value(value_t number, uint8_t power, const char* unit, char* str, size_t size) const;
	void get_date(value_t number, char* str, size_t size) const;
};

/*!****************************************************************************
 * Function declaration
 */
void bmzInfo_process(void); // Call periodically from the CANopen task

#endif //bmzInfo_H
/******************************** END OF FILE ********************************/
