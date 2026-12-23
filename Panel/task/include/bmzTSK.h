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
#include <stddef.h>
#include <stdint.h>
#include "bmzInfo.h"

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
	static constexpr uint8_t NODE_ID_FIRST = 1; // First node id in battery chain
	static constexpr int8_t ID_OFFLINE = 0;
	static constexpr uint32_t RATED_ENERGY = 2500; // Wh, BMS does not report it
	static constexpr uint32_t RATED_VOLTAGE = 51200; // mV, 16S LFP

	enum{
		MODE_BAL_ON = 1 << 0,
		MODE_STANDBY = 1 << 1,
		MODE_SHUTDOWN = 1 << 2,
		MODE_PRECHG_FET = 1 << 3,
		MODE_CHG_SENS_ERR = 1 << 4
	};

	// Flags of prot_word
	enum : uint32_t{
		PROT_OVP_L1 = 1UL << 1,
		PROT_OVP_L2 = 1UL << 2,
		PROT_OVP_CRIT = 1UL << 3,
		PROT_UVP_L1 = 1UL << 4,
		PROT_UVP_L2 = 1UL << 5,
		PROT_UVP_DEEP = 1UL << 6,
		PROT_PACK_OVP = 1UL << 7,
		PROT_PACK_UVP = 1UL << 8,
		PROT_CHG_OTP_CRIT = 1UL << 9,
		PROT_DSG_OTP_CRIT = 1UL << 10,
		PROT_CHG_OTP_L1 = 1UL << 11,
		PROT_DSG_OTP_L1 = 1UL << 12,
		PROT_CHG_OTP_L2 = 1UL << 13,
		PROT_DSG_OTP_L2 = 1UL << 14,
		PROT_CHG_UTP_L1 = 1UL << 15,
		PROT_DSG_UTP_L1 = 1UL << 16,
		PROT_CHG_UTP_L2 = 1UL << 17,
		PROT_DSG_UTP_L2 = 1UL << 18,
		PROT_DOC_L1 = 1UL << 19,
		PROT_COC_L1 = 1UL << 20,
		PROT_DOC_L2 = 1UL << 21,
		PROT_COC_L2 = 1UL << 22,
		PROT_DSC_SHORT = 1UL << 23,
		PROT_CHG_SHORT = 1UL << 24,
		PROT_CELL_IMBAL = 1UL << 26,
		PROT_TEMP_DELTA_L1 = 1UL << 27,
		PROT_TEMP_DELTA_L2 = 1UL << 28,
		PROT_HVIL = 1UL << 31,
	};

	using value_t = union{
		struct{
			uint16_t value: 14; // mV
			uint16_t invalid: 1; // Measurement is not valid
			uint16_t balance: 1;
		}bit;
		uint16_t all;
	};

public:
	int8_t id = ID_OFFLINE; // Node id, ID_OFFLINE if there are no frames from the battery
	uint32_t last_rx = 0; // Time of the last received frame, OS ticks
	uint8_t main_switch = 0;
	uint16_t status = 0; // Bitmask of the cells with the lowest and the highest voltage
	std::array<value_t, 16> values;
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
	uint8_t ready = 0; // Mode flags, see MODE_xxx
	uint8_t vtpdo[4][8];
	uint8_t vtpdo_received = 0; // Bitmask of the received vtpdo frames
	bool alarm = false;

	// See README.md, "Telemetry Frame Layouts (TPDO)"
	uint32_t prot_word = 0; // Active protections
	uint16_t afe_word = 0; // AFE diagnostic status
	uint8_t crit_byte = 0; // AFE critical fault
	uint8_t fet_byte = 0; // Power FET and contactor state
	uint16_t status_c0x = 0;
	uint16_t bal = 0; // Cell balancing mask, bit 0 - C01
	bool current_err = false; // Current shunt fault
	uint16_t rated_current = 0; // X_X A, current limit received from BMS, 0 until it is received
	uint8_t soh = 0;
	uint8_t aux_status[2] = {};
	uint8_t sys_err = 0; // System error flags

	BatteryInfo info;

	bool is_online() const { return id != ID_OFFLINE; }
	void set_offline();
	const char* get_ready_string();
	bool get_first_error(char* str, size_t size); // Name of the first active error, false if there are no errors

	void handle_nmt(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_status_mainswitch(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_cellminmax_status(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_current(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_voltage(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_temperature(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_specs(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_overall_voltage(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
	void handle_ready(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);

	static Battery* get_by_node(uint8_t node_id); // nullptr if node_id is out of range
	static Battery* get_battery(uint8_t number); // Online battery by its order, nullptr if there is no such
	static uint8_t get_cells_number(); // Number of online batteries
	static uint16_t get_alarm_mask(); // Online batteries with alarm, bit 0 - NODE_ID_FIRST
	static uint32_t get_avg_voltage(); // X_XXX V
	static int32_t get_sum_curent(); // X_XX A
	static uint32_t get_rem_cap();
	static uint16_t get_capacity(); // X Ah, sum of all online batteries
	static uint8_t get_rem_pc();
	static int8_t get_max_temperature();
};


/*!****************************************************************************
 * Exported variables
 */

#endif //bmzTSK_H
/******************************** END OF FILE ********************************/
