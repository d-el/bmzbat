/*!****************************************************************************
 * @file		bmzTSK.h
 * @author		d_el
 * @version		V1.0
 * @date		Nov 25, 2026
 * @copyright	License (MIT). Copyright (c) 2024 Storozhenko Roman
 * @brief
 */

#ifndef bmzTSK_H
#define bmzTSK_H

/*!****************************************************************************
 * Include
 */
#include <array>
#include <stdint.h>

/*!****************************************************************************
 * Define
 */

/*!****************************************************************************
 * Enumeration
 */

/*!****************************************************************************
 * Typedef
 */
class Battery{
public:
	int8_t id = -128;
	uint8_t main_switch = 0;
	uint16_t status = 0;
	std::array<uint16_t, 16> values;
	uint16_t vmax = 0;
	uint8_t imax = 0;
	uint16_t vmin = 0;
	uint8_t imin = 0;
	uint16_t vdelta = 0;
	uint16_t voltage = 0; // X_XXX
	int16_t current = 0; // X_XX
	uint8_t soc = 0;
	std::array<int8_t, 6> temperatures;
	//int8_t temperature_avg = 0;
	int8_t temperature_max = 0; // X °С
	uint16_t spec_current = 288; // X_X A
	uint8_t ready = 0;
	uint8_t vtpdo[4][8];

	const char* get_ready_string();

	void handle_status_mainswitch(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_cellminmax_status(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_current(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_voltage(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_temperature(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_specs(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_ready(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);

	static Battery* get_battery(uint8_t number);
	static uint8_t get_cells_number();
	static uint32_t get_avg_voltage(); // X_XXX V
	static int32_t get_sum_curent(); // X_XX A
	static uint32_t get_rem_cap();
	static uint8_t get_rem_pc();
	static int8_t get_max_temperature();
};


/*!****************************************************************************
 * Exported variables
 */

/*!****************************************************************************
 * Function declaration
 */
void bmzTSK(void* pPrm);

#endif //bmzTSK_H
/******************************** END OF FILE ********************************/
