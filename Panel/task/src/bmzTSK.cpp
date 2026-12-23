/*!****************************************************************************
 * @file		bmzTSK.c
 * @author		d_el
 * @version		V1.0
 * @date		Nov 25, 2026
 * @copyright	License (MIT). Copyright (c) 2024 Storozhenko Roman
 * @brief
 */

/*!****************************************************************************
 * Include
 */
#include <string.h>
#include <algorithm>
#include <stdio.h>
#include <array>
#include "bmzTSK.h"

/*!****************************************************************************
 * MEMORY
 */
#ifndef BATTERIES_ATTRIBUTE
#define BATTERIES_ATTRIBUTE
#endif

std::array<Battery, 16> batteries BATTERIES_ATTRIBUTE;

void Battery::set_offline(){
	id = ID_OFFLINE;
	rated_current = 0; // Do not allow the current until a fresh limit is received
	vtpdo_received = 0;
	info = BatteryInfo(); // Read again when it returns, it may be another battery
}

const char* Battery::get_ready_string(){
	if(alarm){
		return "alarm";
	}
	if(ready & MODE_SHUTDOWN){
		return "off  ";
	}
	if(ready & MODE_STANDBY){
		return "redy ";
	}
	if(ready & MODE_BAL_ON){
		return "nc   ";
	}
	return "busy ";
}

bool Battery::get_first_error(char* str, size_t size){
	static const struct{
		uint32_t flag;
		const char* name;
	}protections[] = {
		{ PROT_OVP_L1, "OVP_L1" }, { PROT_OVP_L2, "OVP_L2" }, { PROT_OVP_CRIT, "OVP_CRIT" },
		{ PROT_UVP_L1, "UVP_L1" }, { PROT_UVP_L2, "UVP_L2" }, { PROT_UVP_DEEP, "UVP_DEEP" },
		{ PROT_PACK_OVP, "PACK_OVP" }, { PROT_PACK_UVP, "PACK_UVP" },
		{ PROT_CHG_OTP_CRIT, "CHG_OTP_CRIT" }, { PROT_DSG_OTP_CRIT, "DSG_OTP_CRIT" },
		{ PROT_CHG_OTP_L1, "CHG_OTP_L1" }, { PROT_DSG_OTP_L1, "DSG_OTP_L1" }, { PROT_CHG_OTP_L2, "CHG_OTP_L2" }, { PROT_DSG_OTP_L2, "DSG_OTP_L2" },
		{ PROT_CHG_UTP_L1, "CHG_UTP_L1" }, { PROT_DSG_UTP_L1, "DSG_UTP_L1" }, { PROT_CHG_UTP_L2, "CHG_UTP_L2" }, { PROT_DSG_UTP_L2, "DSG_UTP_L2" },
		{ PROT_DOC_L1, "DOC_L1" }, { PROT_COC_L1, "COC_L1" }, { PROT_DOC_L2, "DOC_L2" }, { PROT_COC_L2, "COC_L2" },
		{ PROT_DSC_SHORT, "DSC_SHORT" }, { PROT_CHG_SHORT, "CHG_SHORT" },
		{ PROT_CELL_IMBAL, "CELL_IMBAL" }, { PROT_TEMP_DELTA_L1, "TEMP_DELTA_L1" }, { PROT_TEMP_DELTA_L2, "TEMP_DELTA_L2" },
		{ PROT_HVIL, "HVIL/EXT_DIS" },
	};

	for(const auto& protection : protections){
		if(prot_word & protection.flag){
			snprintf(str, size, "%s", protection.name);
			return true;
		}
	}
	if(afe_word){
		snprintf(str, size, "AFE 0x%04X", afe_word);
	}else if(crit_byte){
		snprintf(str, size, "AFE_CRIT 0x%02X", crit_byte);
	}else if(current_err){
		snprintf(str, size, "CUR_SENS_ERR");
	}else if(sys_err){
		snprintf(str, size, "SYS_ERR 0x%02X", sys_err);
	}else{
		return false;
	}
	return true;
}

void Battery::handle_nmt(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	prot_word = data[0] | data[1] << 8 | data[2] << 16 | (uint32_t)data[3] << 24;
	afe_word = data[4] | data[5] << 8;
	crit_byte = data[6];
	fet_byte = data[7];
	alarm = (prot_word & 0x01) == 0; // 0 - alarm, 1 - normal
}

void Battery::handle_status_mainswitch(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	status_c0x = data[0] | data[1] << 8;
	bal = data[3] | data[4] << 8;
	main_switch = data[5];
}

void Battery::handle_cellminmax_status(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	status = data[4] | data[5] << 8;
}

void Battery::handle_current(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	current = data[0] | data[1] << 8;
	current_err = data[2] & 0x01;
	soc = data[5];
}

void Battery::handle_voltage(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)len;
	memcpy(&vtpdo[number][0], data, 8);
	vtpdo_received |= 1 << number;
	if(vtpdo_received == 0x0F){ // All cells are received
		vtpdo_received = 0;
		for(int i = 0; i < 16; i++){
			values[i].all = (uint16_t)vtpdo[i / 4][(i % 4) * 2] | ((uint16_t)vtpdo[i / 4][(i % 4) * 2 + 1] << 8);
		}
		if(std::ranges::all_of(values, [](const value_t& v) { return v.bit.invalid; })){
			return;
		}
		// Invalid cells must not be selected
		auto max_it = std::ranges::max_element(values, {}, [](const value_t& v) { return v.bit.invalid ? 0 : v.bit.value; });
		vmax = max_it->bit.value;
		imax = std::ranges::distance(values.begin(), max_it);
		auto min_it = std::ranges::min_element(values, {}, [](const value_t& v) { return v.bit.invalid ? UINT16_MAX : v.bit.value; });
		vmin = min_it->bit.value;
		imin = std::ranges::distance(values.begin(), min_it);
		vdelta = vmax - vmin;
		//voltage = std::ranges::fold_left(values, 0, std::plus{});
	}
}

void Battery::handle_temperature(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	memcpy(temperatures.data(), data, temperatures.size());
	temperature_max = *std::ranges::max_element(temperatures);
}

void Battery::handle_specs(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	rated_current = (data[0] | data[1] << 8) & 0x0FFF; // 12 bits, the upper ones may belong to the next field
}

void Battery::handle_overall_voltage(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;

	voltage = uint16_t(data[0] | data[1] << 8);
	soh = data[5];
}

void Battery::handle_ready(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	ready = data[4];
	aux_status[0] = data[5];
	aux_status[1] = data[6];
	sys_err = data[7];
}

Battery* Battery::get_by_node(uint8_t node_id){
	if(node_id < NODE_ID_FIRST || node_id >= NODE_ID_FIRST + batteries.size()){
		return nullptr;
	}
	return &batteries[node_id - NODE_ID_FIRST];
}

Battery* Battery::get_battery(uint8_t index){
	for(auto& item : batteries){
		if(item.is_online() && index-- == 0){
			return &item;
		}
	}
	return nullptr;
}

uint8_t Battery::get_cells_number(){
	int32_t num = 0;
	for(const auto& item : batteries){
		if(item.is_online()){
			num++;
		}
	}
	return num;
}

uint16_t Battery::get_alarm_mask(){
	uint16_t mask = 0;
	for(size_t i = 0; i < batteries.size(); i++){
		if(batteries[i].is_online() && batteries[i].alarm){
			mask |= 1 << i;
		}
	}
	return mask;
}

uint32_t Battery::get_avg_voltage(){
	int32_t sum = 0;
	int32_t num = 0;
	for(const auto& item : batteries){
		if(item.is_online()){
			sum += item.voltage;
			num++;
		}
	}
	return num ? sum / num : 0;
}

int32_t Battery::get_sum_curent(){
	int32_t sum = 0;
	for(const auto& item : batteries){
		if(item.is_online()){
			sum += item.current;
		}
	}
	return sum;
}

uint32_t Battery::get_rem_cap(){
	int32_t sum = 0;
	for(const auto& item : batteries){
		if(item.is_online()){
			sum += (RATED_ENERGY * item.soc) / 100;
		}
	}
	return sum;
}


uint16_t Battery::get_capacity(){
	uint32_t energy = RATED_ENERGY * get_cells_number(); // Wh
	return (energy * 1000 + RATED_VOLTAGE / 2) / RATED_VOLTAGE;
}

uint8_t Battery::get_rem_pc(){
	int32_t sum = 0;
	int32_t num = 0;
	for(const auto& item : batteries){
		if(item.is_online()){
			sum += item.soc;
			num++;
		}
	}
	return num ? std::clamp(sum / num, int32_t(0), int32_t(100)) : 0;
}

int8_t Battery::get_max_temperature(){
	int8_t max = INT8_MIN;
	bool found = false;
	for(const auto& item : batteries){
		if(item.is_online()){
			max = std::max(max, item.temperature_max);
			found = true;
		}
	}
	return found ? max : 0;
}

/******************************** END OF FILE ********************************/
