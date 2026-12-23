/*!****************************************************************************
 * @file		base.h
 * @author		d_el - Storozhenko Roman
 * @version		V1.0
 * @date		01.01.2015
 * @copyright	The MIT License (MIT). Copyright (c) 2020 Storozhenko Roman
 * @brief		This task is base GUI
 */

/*!****************************************************************************
 * Include
 */
#include <algorithm>
#include <inttypes.h>
#include <string.h>
#include <stdio.h>
#include <FreeRTOS.h>
#include <task.h>
#include <timers.h>
#include <queue.h>
#include <semphr.h>
#include <plog.h>
#include <hal/beep.h>
#include <hal/key.h>
#include <hal/enco.h>
#include <hal/sysTimeMeas.h>
#include <prmSystem.h>
#include "ui.h"
#include "display.h"
#include "systemTSK.h"
#include "regulatorConnTSK.h"
#include "baseTSK.h"
#include "footer.h"
#include "bmzTSK.h"


#define BASE_TSK_PERIOD		(20) //[ms]
#define INV_READ_PERIOD		(200) //[ms]
#define ALARM_SOUND_PERIOD	(60 * 1000) //[ms]

#define MENU_ITEM_FONT		font8x12
#define MENU_ITEM_H			13
#define MENU_ITEM_CHAR_W	8

using mbparam = struct {
			uint8_t i;
	};

void outItemString(Disp& disp, uint16_t x, uint16_t y, const char* label, const char* value){
	char string[disp.getWith() / 8 + 1];
	size_t len = 0;
	// Label and spaces
	strncpy(string, label, sizeof(string) - 1);
	memset(string + strlen(label), ' ', sizeof(string) - 1 - strlen(label));
	string[sizeof(string) -1 - strlen(value)] = 0;
	disp.putStr(x, y, &MENU_ITEM_FONT, string);
	disp.putStr(MENU_ITEM_CHAR_W * strlen(string), y, &MENU_ITEM_FONT, value);
}

size_t iprintv(char *string, size_t size, uint8_t power, int32_t var){
	static const int32_t pows[] = { 1, 10, 100, 1000, 10000, 100000, 1000000 };
	if(power == 0){
		return snprintf(string, size, "%" PRIi32, var);
	}else{
		bool minus = false;
		if(var < 0) var = -var, minus = true;
		uint32_t a = var / pows[power];
		uint32_t b = var % pows[power];
		return snprintf(string, size, "%s%" PRIi32 ".%0*" PRIu32, minus ? "-" : "", a, power, b);
	}
}

void printParameter(Disp& disp, uint16_t x, uint16_t y, const char *label, int32_t var, uint8_t power, const char* unit){
	char sv[64];
	size_t len = iprintv(sv, sizeof(sv), power, var);
	snprintf(sv + len, sizeof(sv) - len, "%s", unit);
	outItemString(disp, x, y, label, sv);
}

enum {
	VAR_BAT = 0,
	VAR_INV,
	VAR_NUMBER
};

void batInfo(Disp& disp, uint8_t page, bool singlePage){
	TickType_t xLastWakeTime = xTaskGetTickCount();
	uint8_t varParam = page;
	char str[64];
	bool finishBeep = false;

	disp.fillScreen(black);
	ksSet(30, 3, kUp | kDown);
	enco_settic(1);

//	int8_t battery = 0;
	Prm::basepreset2.val = 0;

	while(1){
		bool up = false, down = false;

		/**************************************
		 * Key process
		 */
		if(keyProc() != 0){
			BeepTime(Prm::bpKeyOnOff ? ui.beep.key.time : 0, ui.beep.key.freq);
			if(keyState(kOnOff)){
			}
			//if(!stateenable){
				if(keyState(kNext) && !singlePage){
					varParam++;
					if(varParam > 7){
						varParam = 0;
					}
				}else if(keyState(kMode)){
					return;
				}else if(keyState(kUp)){
					up = true;
				}else if(keyState(kDown)){
					down = true;
				}else if(keyState(kZero)){
					//params.p[varParam]->setdef();
				}
			//}
		}

		auto encoval = enco_update();
		Prm::basepreset2.step(encoval);
		uint8_t cells_number = Battery::get_cells_number();
		if(cells_number && Prm::basepreset2.val >= cells_number){
			Prm::basepreset2.val = cells_number - 1;
		}

		auto bat = Battery::get_battery(Prm::basepreset2.val);
		if(bat == nullptr){ // Battery went offline
			return;
		}
		disp.setColor(black, green);
		snprintf(str, sizeof(str), "/Battery #%i, %s", Prm::basepreset2.val, bat->get_ready_string());
		disp.putStr(00, 00, &MENU_ITEM_FONT, str);

		disp.setContentColor(white);
		if(varParam == 0){
			printParameter(disp, 0, 12, "Voltage", bat->voltage, 3, "V");
			printParameter(disp, 0, 24, "Delta", bat->vdelta, 0, "mV");
			printParameter(disp, 0, 36, "Current", bat->current, 2, "A");
			printParameter(disp, 0, 48, "SOH", bat->soh, 0, "%");
			printParameter(disp, 0, 60, "SOC", bat->soc, 0, "%");
			printParameter(disp, 0, 72, "Main Switch", bat->main_switch, 0, "");
			printParameter(disp, 0, 84, "Temperature", bat->temperature_max, 0, "\xb0""C");
			bool error = bat->get_first_error(str, sizeof(str));
			disp.setContentColor(error ? red : white);
			outItemString(disp, 0, 96, "Error", error ? str : "none");
		}
		if(varParam == 1){
			// 4 x 4 cells, the balancing ones are red
			for(uint8_t i = 0; i < bat->values.size(); i++){
				uint16_t x = (i % 4) * 5 * MENU_ITEM_CHAR_W;
				uint16_t y = 13 + (i / 4) * 23;
				auto cell = bat->values[i].bit;

				snprintf(str, sizeof(str), "C%02u", i + 1);
				disp.setContentColor(green);
				disp.putStr(x, y, &font6x8, str);

				if(cell.invalid){
					snprintf(str, sizeof(str), "----");
				}else{
					snprintf(str, sizeof(str), "%04u", cell.value);
				}
				disp.setContentColor((bat->bal >> i) & 1 ? red : white);
				disp.putStr(x, y + 9, &MENU_ITEM_FONT, str);
			}
		}
		if(varParam == 2){
			const auto& t = bat->temperatures;
			char label[16];

			snprintf(label, sizeof(label), "Vmin C%02u", bat->imin + 1);
			printParameter(disp, 0, 12, label, bat->vmin, 0, "mV");
			snprintf(label, sizeof(label), "Vmax C%02u", bat->imax + 1);
			printParameter(disp, 0, 24, label, bat->vmax, 0, "mV");
			printParameter(disp, 0, 36, "RatedCurrent", bat->rated_current, 1, "A");
			snprintf(str, sizeof(str), "%i %i %i", t[0], t[1], t[2]);
			outItemString(disp, 0, 48, "T1-3", str);
			snprintf(str, sizeof(str), "%i %i %i", t[3], t[4], t[5]);
			outItemString(disp, 0, 60, "T4-6", str);
			printParameter(disp, 0, 72, "Cur sens err", bat->current_err, 0, "");
			printParameter(disp, 0, 84, "Node ID", bat->id, 0, "");
		}
		if(varParam == 3){
			snprintf(str, sizeof(str), "0x%08" PRIX32, bat->prot_word);
			outItemString(disp, 0, 12, "Protect", str);
			snprintf(str, sizeof(str), "0x%04X 0x%02X", bat->afe_word, bat->crit_byte);
			outItemString(disp, 0, 24, "AFE/Crit", str);
			snprintf(str, sizeof(str), "0x%02X 0x%02X", bat->fet_byte, bat->ready);
			outItemString(disp, 0, 36, "FET/Mode", str);
			snprintf(str, sizeof(str), "0x%04X", bat->status_c0x);
			outItemString(disp, 0, 48, "Status c0x", str);
			snprintf(str, sizeof(str), "0x%04X", bat->bal);
			outItemString(disp, 0, 60, "Balance", str);
			snprintf(str, sizeof(str), "0x%04X", bat->status);
			outItemString(disp, 0, 72, "C min/max", str);
			snprintf(str, sizeof(str), "0x%02X", bat->sys_err);
			outItemString(disp, 0, 84, "Sys err", str);
			snprintf(str, sizeof(str), "0x%02X 0x%02X", bat->aux_status[0], bat->aux_status[1]);
			outItemString(disp, 0, 96, "Aux status", str);
		}

		// Identifiers and settings
		const auto& info = bat->info;
		auto printBlock = [&](uint16_t y, const char* label, BatteryInfo::block_t number){
			info.get_block(number, str, disp.getWith() / MENU_ITEM_CHAR_W + 1); // Not longer than the line
			outItemString(disp, 0, y, label, str);
		};
		auto printValue = [&](uint16_t y, const char* label, BatteryInfo::value_t number, uint8_t power, const char* unit){
			info.get_value(number, power, unit, str, sizeof(str));
			outItemString(disp, 0, y, label, str);
		};
		auto printDate = [&](uint16_t y, const char* label, BatteryInfo::value_t number){
			info.get_date(number, str, sizeof(str));
			outItemString(disp, 0, y, label, str);
		};
		if(varParam == 4){
			printBlock(12, "Vendor", BatteryInfo::BLOCK_VENDOR);
			printBlock(24, "Model", BatteryInfo::BLOCK_MODEL);
			printBlock(36, "Batch", BatteryInfo::BLOCK_BATCH);
			// Serial number takes two lines
			info.get_block(BatteryInfo::BLOCK_SERIAL, str, sizeof(str));
			char serial[17];
			snprintf(serial, sizeof(serial), "%.16s", str);
			outItemString(disp, 0, 48, "SN", serial);
			outItemString(disp, 0, 60, "", strlen(str) > 16 ? &str[16] : "");
			printValue(72, "FW version", BatteryInfo::VAL_FW_VERSION, 2, "");
			printDate(84, "Mfg date", BatteryInfo::VAL_MFG_DATE);
			printValue(96, "Lot", BatteryInfo::VAL_LOT, 0, "");
		}
		if(varParam == 5){
			printValue(12, "OVP L1", BatteryInfo::VAL_OVP_L1, 0, "mV");
			printValue(24, "OVP L1 rec", BatteryInfo::VAL_OVP_L1_REC, 0, "mV");
			printValue(36, "OVP L2", BatteryInfo::VAL_OVP_L2, 0, "mV");
			printValue(48, "OVP max", BatteryInfo::VAL_OVP_MAX, 0, "mV");
			printValue(60, "UVP warning", BatteryInfo::VAL_UVP_WARN, 0, "mV");
			printValue(72, "UVP work min", BatteryInfo::VAL_UVP_WORK, 0, "mV");
			printValue(84, "UVP cutoff", BatteryInfo::VAL_UVP_CUTOFF, 0, "mV");
			printValue(96, "UVP deep", BatteryInfo::VAL_UVP_DEEP, 0, "mV");
		}
		if(varParam == 6){
			printValue(12, "OTP L1", BatteryInfo::VAL_OTP_L1, 0, "\xb0""C");
			printValue(24, "OTP L2", BatteryInfo::VAL_OTP_L2, 0, "\xb0""C");
			printValue(36, "UTP L1", BatteryInfo::VAL_UTP_L1, 0, "\xb0""C");
			printValue(48, "UTP L2", BatteryInfo::VAL_UTP_L2, 0, "\xb0""C");
			printValue(60, "Bal start", BatteryInfo::VAL_BAL_START, 0, "mV");
			printValue(72, "Bal delta", BatteryInfo::VAL_BAL_DELTA, 0, "mV");
			printValue(84, "Bal cell min", BatteryInfo::VAL_BAL_CELL_MIN, 0, "mV");
		}
		if(varParam == 7){
			printValue(12, "Curr limit 1", BatteryInfo::VAL_CURRENT_LIMIT1, 0, "");
			printValue(24, "Curr limit 2", BatteryInfo::VAL_CURRENT_LIMIT2, 0, "");
			printValue(36, "Node ID", BatteryInfo::VAL_NODE_ID, 0, "");
			printValue(48, "Config ver", BatteryInfo::VAL_CONFIG_VERSION, 0, "");
			printDate(60, "Flash", BatteryInfo::VAL_FLASH_DATE);
		}

		disp.flushfill(&ui.color.background);
		//Cyclic delay
		vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(BASE_TSK_PERIOD));
	}
}

// Data of the inverter screens
static struct {
	regId_t id;
	regDay_t day;
	uint16_t pvDay;
	regFaults_t faults;
	uint16_t gridVoltage;
	regGridPower_t gridPower;
	regSources_t sources;
	regBms_t bms;
} inv;

/*!****************************************************************************
 * @brief	Print list of the active bits, returns number of the next line
 */
static uint8_t printInvBits(Disp& disp, uint8_t line, char prefix, const uint16_t* regs, uint8_t number){
	static const struct {
		char prefix;
		uint8_t code;
		const char* name;
	} names[] = {
		{ 'W', 2, "Fan" },
		{ 'W', 3, "Grid phase" },
		{ 'W', 4, "Meter comm" },
		{ 'W', 31, "Battery loss" },
		{ 'W', 32, "Parallel comm" },
		{ 'F', 7, "DC/DC soft start" },
		{ 'F', 10, "Aux power" },
		{ 'F', 13, "Mode changed" },
		{ 'F', 18, "AC overcurrent" },
		{ 'F', 20, "DC overcurrent" },
		{ 'F', 23, "AC leakage" },
		{ 'F', 24, "DC insulation" },
		{ 'F', 26, "DC bus unbalance" },
		{ 'F', 29, "Parallel cable" },
		{ 'F', 35, "No AC grid" },
		{ 'F', 42, "AC low voltage" },
		{ 'F', 47, "AC frequency" },
		{ 'F', 56, "DC bus low" },
		{ 'F', 63, "ARC fault" },
		{ 'F', 64, "Overheat" },
	};
	const uint8_t lines = 9;
	for(uint8_t bit = 0; bit < number * 16 && line < lines; bit++){
		if(regs[bit / 16] & (1 << (bit % 16))){
			const char* name = "";
			for(const auto& n : names){
				if(n.prefix == prefix && n.code == bit + 1){
					name = n.name;
				}
			}
			char str[21];
			snprintf(str, sizeof(str), "%c%02u %s", prefix, bit + 1u, name);
			disp.putStr(0, 12 + 12 * line, &MENU_ITEM_FONT, str);
			line++;
		}
	}
	return line;
}

/*!****************************************************************************
 * @brief	Print identifiers of the inverter
 */
static void printInvId(Disp& disp){
	static const struct {
		uint16_t type;
		const char* name;
	} types[] = {
		{ 0x0002, "String" },
		{ 0x0003, "1ph hybrid" },
		{ 0x0004, "Micro" },
		{ 0x0005, "3ph LV hybrid" },
		{ 0x0006, "3ph HV hybrid" },
		{ 0x0500, "3ph LV hybrid" },
	};
	const regId_t& id = inv.id;
	char str[21];

	snprintf(str, sizeof(str), "0x%04X", id.deviceType);
	for(const auto& t : types){
		if(t.type == id.deviceType){
			snprintf(str, sizeof(str), "%s", t.name);
		}
	}
	outItemString(disp, 0, 12, "type", str);

	const uint8_t snLen = sizeof(id.sn);
	for(uint8_t i = 0; i < snLen; i++){
		char c = i % 2 ? id.sn[i / 2] & 0xFF : id.sn[i / 2] >> 8;
		str[i] = c >= ' ' && c <= '~' ? c : '?';
	}
	str[snLen] = 0;
	outItemString(disp, 0, 24, "sn", str);

	snprintf(str, sizeof(str), "%04X-%04X-%04X", id.mainVersion[2], id.mainVersion[1], id.mainVersion[0]);
	outItemString(disp, 0, 36, "main", str);
	snprintf(str, sizeof(str), "%04X-%04X", id.commVersionHi, id.commVersionLo);
	outItemString(disp, 0, 48, "hmi", str);
	snprintf(str, sizeof(str), "%u.%u", id.protocolVersion >> 8, id.protocolVersion & 0xFF);
	outItemString(disp, 0, 60, "protocol", str);
	printParameter(disp, 0, 72, "address", id.modbusAddress, 0, "");
	printParameter(disp, 0, 84, "phases", id.mpptPhases & 0x0F, 0, "");
	printParameter(disp, 0, 96, "mppt", (id.mpptPhases >> 8) & 0x0F, 0, "");
}

/*!****************************************************************************
 * @brief	Inverter pages, which are read on request
 */
static void printInvPage(Disp& disp, uint8_t page){
	char str[21];
	if(page == INV_POWER){
		outItemString(disp, 0, 12, "grid", inv.sources.gridConnected ? "on" : "off");
		printParameter(disp, 0, 24, "grid v", inv.gridVoltage, 1, "V");
		printParameter(disp, 0, 36, "grid f", inv.day.gridFrequency, 2, "Hz");
		printParameter(disp, 0, 48, "grid p", inv.gridPower.grid, 0, "W");
		printParameter(disp, 0, 60, "invertor p", inv.gridPower.invertor, 0, "W");
		printParameter(disp, 0, 72, "load p", inv.gridPower.load, 0, "W");
		printParameter(disp, 0, 84, "bat p", inv.sources.battery, 0, "W");
		printParameter(disp, 0, 96, "pv1 p", inv.sources.pv1, 0, "W");
		printParameter(disp, 0, 108, "pv2 p", inv.sources.pv2, 0, "W");
	}else if(page == INV_BMS){
		printParameter(disp, 0, 12, "voltage", inv.bms.voltage, 2, "V");
		printParameter(disp, 0, 24, "current", inv.bms.current, 0, "A");
		printParameter(disp, 0, 36, "soc", inv.bms.soc, 0, "%");
		printParameter(disp, 0, 48, "dischLim v", inv.bms.dischargeVoltage, 2, "V");
		printParameter(disp, 0, 60, "dischLim i", inv.bms.dischargeCurrent, 0, "A");
		snprintf(str, sizeof(str), "%u/%uA", inv.bms.maxChargeCurrent, inv.bms.maxDischargeCurrent);
		outItemString(disp, 0, 72, "max i", str);
		printParameter(disp, 0, 84, "protocol", inv.bms.protocol, 0, "");
		disp.setContentColor(inv.bms.alarm ? red : white);
		snprintf(str, sizeof(str), "0x%04X", inv.bms.alarm);
		outItemString(disp, 0, 96, "alarm", str);
		disp.setContentColor(inv.bms.fault ? red : white);
		snprintf(str, sizeof(str), "0x%04X", inv.bms.fault);
		outItemString(disp, 0, 108, "fault", str);
	}else if(page == INV_FAULTS){
		uint16_t warning[2], fault[4]; // The structure is packed
		memcpy(warning, inv.faults.warning, sizeof(warning));
		memcpy(fault, inv.faults.fault, sizeof(fault));
		disp.setContentColor(red);
		uint8_t line = printInvBits(disp, 0, 'F', fault, 4);
		line = printInvBits(disp, line, 'W', warning, 2);
		if(line == 0){
			disp.setContentColor(white);
			disp.putStr(0, 12, &MENU_ITEM_FONT, "No faults");
		}
	}else if(page == INV_ENERGY){
		printParameter(disp, 0, 12, "pv", inv.pvDay, 1, "kWh");
		printParameter(disp, 0, 24, "load", inv.day.load, 1, "kWh");
		printParameter(disp, 0, 36, "grid import", inv.day.gridImport, 1, "kWh");
		printParameter(disp, 0, 48, "grid export", inv.day.gridExport, 1, "kWh");
		printParameter(disp, 0, 60, "bat charge", inv.day.batCharge, 1, "kWh");
		printParameter(disp, 0, 72, "bat disch", inv.day.batDischarge, 1, "kWh");
	}else if(page == INV_ID){
		printInvId(disp);
	}
	disp.setContentColor(white);
}

/*!****************************************************************************
 * @brief	Read data of the page, one command in a call, so that the keys are not delayed
 * @return	true if there is data to show
 */
static bool readInvPage(uint8_t page, bool reset){
	using read_t = bool (*)();
	static const uint8_t stepMax = 4;
	static const uint8_t failMax = 3;
	static const read_t reads[INV_NUMBER][stepMax] = {
		/* INV_STATE */		{},
		/* INV_BATTERY */	{},
		/* INV_POWER */		{ []{ return reg_getGridPower(&inv.gridPower); }, []{ return reg_getSources(&inv.sources); },
							  []{ return reg_getGridVoltage(&inv.gridVoltage); }, []{ return reg_getDay(&inv.day); } },
		/* INV_BMS */		{ []{ return reg_getBms(&inv.bms); } },
		/* INV_FAULTS */	{ []{ return reg_getFaults(&inv.faults); } },
		/* INV_ENERGY */	{ []{ return reg_getDay(&inv.day); }, []{ return reg_getPvDay(&inv.pvDay); } },
		/* INV_ID */		{ []{ return reg_getId(&inv.id); } },
	};
	static uint8_t step;
	static uint8_t fails[stepMax]; // Consecutive errors, failMax - no data
	static TickType_t time;

	if(reset){
		step = 0;
		memset(fails, failMax, sizeof(fails));
		time = xTaskGetTickCount() - pdMS_TO_TICKS(INV_READ_PERIOD);
	}
	if(xTaskGetTickCount() - time >= pdMS_TO_TICKS(INV_READ_PERIOD)){
		if(reads[page][step]()){
			fails[step] = 0;
		}else if(fails[step] < failMax){
			fails[step]++;
		}
		step++;
		if(step >= stepMax || reads[page][step] == nullptr){
			step = 0;
		}
		time = xTaskGetTickCount();
	}
	for(uint8_t i = 0; i < stepMax && reads[page][i]; i++){
		if(fails[i] >= failMax){
			return false;
		}
	}
	return true;
}

void invertorInfo(Disp& disp, uint8_t page){
	if(page >= INV_NUMBER){
		return;
	}
	bool reset = true;
	TickType_t xLastWakeTime = xTaskGetTickCount();
	char str[64];
	bool finishBeep = false;

	disp.fillScreen(black);
	ksSet(30, 3, kUp | kDown);
	enco_settic(1);

//	Prm::basepreset.val = 0;

	while(1){
		/**************************************
		 * Key process
		 */
		if(keyProc() != 0){
			BeepTime(Prm::bpKeyOnOff ? ui.beep.key.time : 0, ui.beep.key.freq);
			if(keyState(kOnOff)){

			}
			//if(!stateenable){
				if(keyState(kMode)){
					return;
				}else if(keyState(kUp)){
					//up = true;
				}else if(keyState(kDown)){
					//down = true;
				}else if(keyState(kZero)){
					//params.p[varParam]->setdef();
				}
			//}
		}

//		auto encoval = enco_update();
//		Prm::basepreset.step(encoval);

		regState_t invState = {};
		reg_getState(&invState);
		disp.setContentColor(green);
		disp.putStr(00, 0, &MENU_ITEM_FONT, "/Invertor");
		disp.setContentColor(white);
		if(page == INV_STATE){
			const char* stat;
			reg_getStateStr(&stat);
			snprintf(str, sizeof(str), ": %s", stat);
			printParameter(disp, 0, 12, "run state", invState.status, 0, str);
			printParameter(disp, 0, 24, "temp_dc", invState.temp_dc, 1, "\xb0""C");
			printParameter(disp, 0, 36, "temp_ac", invState.temp_ac, 1, "\xb0""C");
			printParameter(disp, 0, 48, "voltage", invState.voltage, 1, "V");
			printParameter(disp, 0, 60, "power", invState.loadPower, 0, "W");
			printParameter(disp, 0, 72, "rated_power", invState.ratedPower, 1, "W");
		}
		else if(page == INV_BATTERY){
			printParameter(disp, 0, 12, "bat i", invState.batteryCurrent, 2, "A");
			printParameter(disp, 0, 24, "bat v", invState.batteryVoltage, 2, "V");
			printParameter(disp, 0, 36, "chargeLim v", invState.batteryChargingVoltage, 2, "V");
			printParameter(disp, 0, 48, "chargeLim i", invState.batteryChargingCurrentLimit, 0, "A");
			printParameter(disp, 0, 60, "batMaxCap", invState.batteryMaxCapacity, 0, "Ah");
		}
		else{
			if(readInvPage(page, reset)){
				printInvPage(disp, page);
			}else{
				disp.putStr(0, 12, &MENU_ITEM_FONT, "reading...");
			}
			reset = false;
		}

		disp.flushfill(&ui.color.background);
		//Cyclic delay
		vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(BASE_TSK_PERIOD));
	}
}

/******************************************************************************
 * Base task
 */
/*!****************************************************************************
 * @brief	Alarm sound, called by the timer
 */
static void alarmSound(TimerHandle_t timer){
	(void)timer;
	if(Battery::get_alarm_mask()){
		BeepTime(Prm::bpErrOnOff ? ui.beep.alarm.time : 0, ui.beep.alarm.freq);
	}
}

/*!****************************************************************************
 * @brief	Sound at once on a new alarm, then the timer repeats it while there is any alarm.
 *			The task is deleted when the window is changed, the timer continues to work
 */
static void alarmProcess(uint16_t mask){
	static StaticTimer_t timerBuffer;
	static TimerHandle_t timer = NULL;
	static uint16_t prevMask = 0;

	if(timer == NULL){
		timer = xTimerCreateStatic("alarm", pdMS_TO_TICKS(ALARM_SOUND_PERIOD), pdTRUE, NULL, alarmSound, &timerBuffer);
	}
	if(mask & ~prevMask){
		alarmSound(timer);
		xTimerReset(timer, 0); // Starts the timer or begins the period again
	}else if(mask == 0 && prevMask){
		xTimerStop(timer, 0);
	}
	prevMask = mask;
}

void baseTSK(void *pPrm){
	Disp& disp = *(Disp*)pPrm;
	TickType_t xLastWakeTime = xTaskGetTickCount();
	TickType_t batTime = xTaskGetTickCount();
	uint8_t varParam = VAR_BAT;
	char str[30];

	disp.setColor(black, red);
	disp.fillScreen(black);
	ksSet(30, 3, kUp | kDown);
	enco_settic(1);
	bool func = false;

	while(1){
		/**************************************
		 * Key process
		 */
		if(keyProc() != 0){
			if(0){
				BeepTime(Prm::bpErrOnOff ? ui.beep.error.time : 0, ui.beep.error.freq);
			}else{
				BeepTime(Prm::bpKeyOnOff ? ui.beep.key.time : 0, ui.beep.key.freq);
				if(func == false){
					if(keyState(kNext)){
//						varParam++;
//						if(varParam >= VAR_NUMBER){
//							varParam = VAR_VOLT;
//						}
					}else if(keyState(kMode)){
//						if(Prm::basepreset.val == VAR_BAT && Battery::get_cells_number() > 0){
//							batInfo(disp, 0, false);
//						}else if(Prm::basepreset.val == VAR_INV){
//							invertorInfo(disp);
//						}
					}else if(keyState(kFunc)){
						func = true;
//					}else if(keyState(kOnOff)){
//						reg_enableSet(!regenable);
//					}else if(keyState(kUp)){
//						params[Prm::basepreset.val].p[varParam]->bigstep(1);
//					}else if(keyState(kDown)){
//						params[Prm::basepreset.val].p[varParam]->bigstep(-1);
//					}else if(keyState(kZero)){
//						params[Prm::basepreset.val].p[varParam]->setdef();
					}
				}
				else{ // func == true
					func = false;
					if(keyState(kNext)){
//						if(!regenable){
//							nextPreset();
//						}else{
//							BeepTime(Prm::bpErrOnOff ? ui.beep.error.time : 0, ui.beep.error.freq);
//						}
					}
					else if(keyState(kMode)){
						selWindow(settingWindow);
					}
//					else if(keyState(kFunc)){
//						func = false;
//					}
//					else if(keyState(kUp)){
//						Prm::crange_set.val = Prm::mask_crange::crange_hi;
//						reg_crangeSet(reg_crange_hi);
//					}
//					else if(keyState(kDown)){
//						Prm::crange_set.val = Prm::mask_crange::crange_auto;
//						reg_crangeSet(reg_crange_auto);
//					}
				}
			}
		}

		auto encoval = enco_update();
		Prm::basepreset.step(encoval);

		if(Prm::basepreset.val == VAR_BAT){
			/**************************************
			* Output data to display
			*/
			// Print voltage
			int32_t v = Battery::get_avg_voltage();
			snprintf(str, sizeof(str), "%02" PRIi32 ".%03" PRIi32, v / 1000, v % 1000);
			disp.setColor(black, ui.color.cursor);
			disp.putStr(10, 0, &dSegBold, str, 6);
			disp.putChar(146, 14, &arial, 'V');

			//Print current
			int32_t measI =  Battery::get_sum_curent() / 10;
			disp.setColor(black, ui.color.cursor);
			bool minus = false;
			if(measI < 0) measI = -measI, minus = true;
			snprintf(str, sizeof(str), "%s%03" PRIi32 ".%01" PRIi32, minus ? "-" : " ", measI / 10, measI % 10);
			disp.putChar(146, 52, &arial, 'A');
			disp.putStr(17, 36, &dSegBold, str, 6);

			disp.setColor(black, white);
			uint8_t bar = (Battery::get_rem_pc() + 5) / 10;
			bar = std::clamp(bar, uint8_t(0) , uint8_t(10));
			str[0] = '\x3A';
			for(uint8_t i = 0; i < bar; i++) str[1 + i] = '\x3B';
			for(uint8_t i = bar; i < 10; i++) str[1 + i] = '\x3C';
			str[11] = '\x3D';
			str[12] = 0;
			disp.putStr(10, 73, &dSegBold, str, 0);
			if(Battery::get_rem_pc() < 100){
				snprintf(str, sizeof(str), "%" PRIu16, Battery::get_rem_pc());
				disp.putStr(140, 76, &MENU_ITEM_FONT, str);
				disp.putStr(144, 86, &MENU_ITEM_FONT, "%");
			}

			if(func){
				disp.fillRoundRect(0, 8, 6, 12, 2, red);
			}
		}else if(Prm::basepreset.val == VAR_INV){
			regState_t invState = {};
			reg_getState(&invState);

			// Print voltage
			int32_t v = invState.voltage;
			snprintf(str, sizeof(str), "%03" PRIi32 ".%01" PRIi32, v / 10, v % 10);
			disp.setColor(black, ui.color.cursor);
			disp.putStr(10, 0, &dSegBold, str, 6);
			disp.putStr(136, 14, &arial, "~V");

			//Print power
			int32_t power =  invState.loadPower;
			disp.setColor(black, white);
			bool minus = false;
			snprintf(str, sizeof(str), "%04" PRIi32, power);
			disp.putChar(146, 52, &arial, 'W');
			disp.putStr(10, 36, &dSegBold, str, 6);

			disp.setColor(black, white);
			uint16_t rated_w = invState.ratedPower / 10;
			uint8_t pc = (invState.loadPower * 100 + rated_w / 2) / rated_w;
			uint8_t bar = pc / 10;
			bar = std::clamp(bar, uint8_t(0) , uint8_t(10));
			str[0] = '\x3A';
			for(uint8_t i = 0; i < bar; i++) str[1 + i] = '\x3B';
			for(uint8_t i = bar; i < 10; i++) str[1 + i] = '\x3C';
			str[11] = '\x3E';
			str[12] = 0;
			disp.putStr(10, 73, &dSegBold, str, 0);
			if(pc < 100){
				snprintf(str, sizeof(str), "%" PRIu16, pc);
				disp.putStr(140, 76, &MENU_ITEM_FONT, str);
				disp.putStr(144, 86, &MENU_ITEM_FONT, "%");
			}
		}

		if(func){
			disp.fillRoundRect(0, 8, 6, 12, 2, red);
		}

		alarmProcess(Battery::get_alarm_mask());

		if(Battery::get_rem_pc() < 10 && batTime < xTaskGetTickCount()){
			BeepTime(Prm::bpErrOnOff ? ui.beep.error.time : 0, ui.beep.error.freq);
			batTime = xTaskGetTickCount() + pdMS_TO_TICKS(10 * 1000);
		}

		// Print status bar
		printFooter(disp);

		disp.flushfill(&ui.color.background);

		// Cyclic delay
		vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(BASE_TSK_PERIOD));
	}
}

/******************************** END OF FILE ********************************/
