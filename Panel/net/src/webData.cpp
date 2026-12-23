/*!****************************************************************************
 * @file		webData.cpp
 * @author		d_el
 * @version		V1.0
 * @date		Dec 23, 2026
 * @copyright	License (MIT). Copyright (c) 2026 Storozhenko Roman
 * @brief		Data of the batteries and the inverter for the web page.
 *				The structures are parsed in resource/overall.js, change them together
 */

/*!****************************************************************************
 * Include
 */
#include <string.h>
#include <FreeRTOS.h>
#include <task.h>
#include <version.h>
#include <regulatorConnTSK.h>
#include <bmzTSK.h>
#include "webData.h"

/*!****************************************************************************
 * Define
 */
#ifndef PAGE_DATA_ATTRIBUTE
#define PAGE_DATA_ATTRIBUTE
#endif

static const uint8_t batteriesMax = 16;

/*!****************************************************************************
 * Typedef
 */
typedef struct __attribute__ ((packed)){
	uint8_t id;
	uint8_t alarm;
	uint8_t mode;			///< Battery::MODE_xxx
	uint8_t soc;			///< [X %]
	uint8_t soh;			///< [X %]
	uint8_t mainSwitch;
	uint8_t cellMin;		///< Number from 0
	uint8_t cellMax;
	uint16_t voltage;		///< [X_XXX V]
	int16_t current;		///< [X_XX A]
	uint16_t ratedCurrent;	///< [X_X A]
	uint16_t vdelta;		///< [X mV]
	uint16_t vmin;			///< [X mV]
	uint16_t vmax;			///< [X mV]
	int8_t temperatureMax;	///< [X °С]
	int8_t temperatures[6];
	uint8_t shuntError;
	uint16_t cells[16];		///< Battery::value_t
	uint16_t balance;
	uint32_t protections;	///< Battery::PROT_xxx
	uint16_t afe;
	uint8_t crit;
	uint8_t fet;
	uint16_t statusC0x;
	uint16_t statusMinMax;
	uint8_t sysError;
	uint8_t aux[2];
} webBattery_t;

typedef struct __attribute__ ((packed)){
	uint8_t recordSize;		///< To check that the page is of the same version
	uint8_t number;
	uint8_t version[3];
	uint32_t uptime;		///< [s]
	uint32_t heapFree;		///< [byte]
	uint32_t heapMin;		///< [byte]
	uint8_t soc;			///< [X %]
	int8_t temperatureMax;	///< [X °С]
	uint32_t voltage;		///< [X_XXX V]
	int32_t current;		///< [X_XX A]
	uint32_t capacity;		///< [X Wh]
	webBattery_t bat[batteriesMax];
} webBatteries_t;

typedef struct __attribute__ ((packed)){
	uint8_t id;
	uint8_t done;			///< Reading is finished
	char blocks[BatteryInfo::BLOCK_NUMBER][33];
	uint32_t valid;			///< Bitmask of the values
	int32_t values[BatteryInfo::VAL_NUMBER];
} webBatteryInfo_t;

typedef struct __attribute__ ((packed)){
	uint8_t recordSize;
	uint8_t number;
	webBatteryInfo_t bat[batteriesMax];
} webBatteriesInfo_t;

typedef struct __attribute__ ((packed)){
	uint8_t recordSize;
	uint8_t connected;
	uint8_t valid;			///< Bitmask, bit is number of invBlock_t
	int16_t status;
	int16_t tempDc;			///< [X_X °С]
	int16_t tempAc;			///< [X_X °С]
	uint16_t voltage;		///< [X_X V]
	uint16_t loadPower;		///< [X W]
	uint16_t ratedPower;	///< [X_X W]
	uint16_t batteryVoltage;	///< [X_XX V]
	int16_t batteryCurrent;	///< [X_XX A]
	uint16_t chargingVoltage;	///< [X_XX V]
	int16_t chargingCurrent;	///< [X A]
	uint16_t batteryCapacity;	///< [X Ah]
	// Registers of the inverter as is
	regGridPower_t gridPower;
	regSources_t sources;
	regBms_t bms;
	regFaults_t faults;
	regDay_t day;
	uint16_t pvDay;			///< [X_X kWh]
	uint16_t gridVoltage;	///< [X_X V]
	regId_t id;
} webInverter_t;

enum invBlock_t{
	INV_GRID_POWER,
	INV_SOURCES,
	INV_SLOW, // The next ones are read by turns
	INV_BMS = INV_SLOW,
	INV_FAULTS,
	INV_DAY,
	INV_PV_DAY,
	INV_GRID_VOLTAGE,
	INV_ID,
	INV_NUMBER
};

/*!****************************************************************************
 * MEMORY
 */
static union{
	webBatteries_t batteries;
	webBatteriesInfo_t info;
} webBat PAGE_DATA_ATTRIBUTE;

static webInverter_t webInv PAGE_DATA_ATTRIBUTE;

/*!****************************************************************************
 */
static urlData_type getUrlData(const void* payload, size_t size){
	urlData_type data;
	data.payload = payload;
	data.size = size;
	data.type = urlDataType_bin;
	return data;
}

/*!****************************************************************************
 */
urlData_type webData_battery(void){
	auto& data = webBat.batteries;
	memset(&data, 0, sizeof(data));

	uint8_t number = 0;
	const Battery* bat;
	while(number < batteriesMax && (bat = Battery::get_battery(number)) != nullptr){
		auto& rec = data.bat[number++];
		rec.id = bat->id;
		rec.alarm = bat->alarm;
		rec.mode = bat->ready;
		rec.soc = bat->soc;
		rec.soh = bat->soh;
		rec.mainSwitch = bat->main_switch;
		rec.cellMin = bat->imin;
		rec.cellMax = bat->imax;
		rec.voltage = bat->voltage;
		rec.current = bat->current;
		rec.ratedCurrent = bat->rated_current;
		rec.vdelta = bat->vdelta;
		rec.vmin = bat->vmin;
		rec.vmax = bat->vmax;
		rec.temperatureMax = bat->temperature_max;
		static_assert(sizeof(rec.temperatures) == sizeof(bat->temperatures));
		memcpy(rec.temperatures, bat->temperatures.data(), sizeof(rec.temperatures));
		rec.shuntError = bat->current_err;
		static_assert(sizeof(rec.cells) == sizeof(bat->values));
		memcpy(rec.cells, bat->values.data(), sizeof(rec.cells));
		rec.balance = bat->bal;
		rec.protections = bat->prot_word;
		rec.afe = bat->afe_word;
		rec.crit = bat->crit_byte;
		rec.fet = bat->fet_byte;
		rec.statusC0x = bat->status_c0x;
		rec.statusMinMax = bat->status;
		rec.sysError = bat->sys_err;
		memcpy(rec.aux, bat->aux_status, sizeof(rec.aux));
	}

	data.recordSize = sizeof(data.bat[0]);
	data.number = number;
	data.version[0] = getVersionMajor();
	data.version[1] = getVersionMinor();
	data.version[2] = getVersionPatch();
	data.uptime = xTaskGetTickCount() / configTICK_RATE_HZ;
	data.heapFree = xPortGetFreeHeapSize();
	data.heapMin = xPortGetMinimumEverFreeHeapSize();
	data.soc = Battery::get_rem_pc();
	data.temperatureMax = Battery::get_max_temperature();
	data.voltage = Battery::get_avg_voltage();
	data.current = Battery::get_sum_curent();
	data.capacity = Battery::get_rem_cap();
	return getUrlData(&data, offsetof(webBatteries_t, bat) + number * sizeof(data.bat[0]));
}

/*!****************************************************************************
 */
urlData_type webData_batteryInfo(void){
	auto& data = webBat.info;
	memset(&data, 0, sizeof(data));

	uint8_t number = 0;
	const Battery* bat;
	while(number < batteriesMax && (bat = Battery::get_battery(number)) != nullptr){
		auto& rec = data.bat[number++];
		const BatteryInfo& info = bat->info;
		rec.id = bat->id;
		rec.done = info.state == BatteryInfo::STATE_DONE;
		for(uint8_t i = 0; i < BatteryInfo::BLOCK_NUMBER; i++){
			info.get_block(BatteryInfo::block_t(i), rec.blocks[i], sizeof(rec.blocks[i]));
		}
		rec.valid = info.valid;
		static_assert(sizeof(rec.values) == sizeof(info.values));
		memcpy(rec.values, info.values, sizeof(rec.values));
	}
	data.recordSize = sizeof(data.bat[0]);
	data.number = number;
	return getUrlData(&data, offsetof(webBatteriesInfo_t, bat) + number * sizeof(data.bat[0]));
}

/*!****************************************************************************
 * @brief	Read block of the registers from the inverter
 */
static void readInverter(uint8_t block){
	using read_t = bool (*)();
	static const read_t reads[INV_NUMBER] = {
		/* INV_GRID_POWER */	[]{ return reg_getGridPower(&webInv.gridPower); },
		/* INV_SOURCES */		[]{ return reg_getSources(&webInv.sources); },
		/* INV_BMS */			[]{ return reg_getBms(&webInv.bms); },
		/* INV_FAULTS */		[]{ return reg_getFaults(&webInv.faults); },
		/* INV_DAY */			[]{ return reg_getDay(&webInv.day); },
		/* INV_PV_DAY */		[]{ uint16_t v; bool res = reg_getPvDay(&v); if(res) webInv.pvDay = v; return res; },
		/* INV_GRID_VOLTAGE */	[]{ uint16_t v; bool res = reg_getGridVoltage(&v); if(res) webInv.gridVoltage = v; return res; },
		/* INV_ID */			[]{ return reg_getId(&webInv.id); },
	};
	static uint8_t fails[INV_NUMBER]; // Consecutive errors
	const uint8_t failMax = 3;

	if(reads[block]()){
		fails[block] = 0;
		webInv.valid |= 1 << block;
	}else if(++fails[block] >= failMax){
		fails[block] = 0;
		webInv.valid &= ~(1 << block);
	}
}

/*!****************************************************************************
 */
urlData_type webData_inverter(void){
	static_assert(INV_NUMBER <= 8 * sizeof(webInv.valid));

	// Each command takes about 0.1 s, so a part of the data is updated in a request
	static uint8_t slow = INV_SLOW;
	readInverter(INV_GRID_POWER);
	readInverter(INV_SOURCES);
	readInverter(slow);
	do{
		slow = slow + 1 < INV_NUMBER ? slow + 1 : INV_SLOW;
	}while(slow == INV_ID && (webInv.valid & (1 << INV_ID))); // It is enough to read it once

	regState_t state;
	webInv.recordSize = sizeof(webInv);
	webInv.connected = reg_getState(&state) && state.ratedPower != 0; // 0 - was not read yet
	if(!webInv.connected){
		webInv.valid = 0; // It may be another inverter after the connection
	}
	webInv.status = state.status;
	webInv.tempDc = state.temp_dc;
	webInv.tempAc = state.temp_ac;
	webInv.voltage = state.voltage;
	webInv.loadPower = state.loadPower;
	webInv.ratedPower = state.ratedPower;
	webInv.batteryVoltage = state.batteryVoltage;
	webInv.batteryCurrent = state.batteryCurrent;
	webInv.chargingVoltage = state.batteryChargingVoltage;
	webInv.chargingCurrent = state.batteryChargingCurrentLimit;
	webInv.batteryCapacity = state.batteryMaxCapacity;
	return getUrlData(&webInv, sizeof(webInv));
}

/******************************** END OF FILE ********************************/
