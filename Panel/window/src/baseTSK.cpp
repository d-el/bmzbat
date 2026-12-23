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

void batInfo(Disp& disp, uint8_t page){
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
				if(keyState(kNext)){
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
			auto printVals = [&str, &disp](Battery::value_t v0, Battery::value_t v1, Battery::value_t v2){
				disp.setContentColor(v0.bit.balance ? red : white);
				size_t len = snprintf(str, sizeof(str), "%04" PRIu16, v0.bit.value);
				disp.setContentColor(v0.bit.balance ? red : white);
				len += snprintf(str + len, sizeof(str), "  %04" PRIu16, v1.bit.value);
				disp.setContentColor(v0.bit.balance ? red : white);
				snprintf(str + len, sizeof(str), "  %04" PRIu16, v2.bit.value);
			};

			printVals(bat->values[0], bat->values[1], bat->values[2]);
			disp.putStr(00, 17, &MENU_ITEM_FONT, str);
			printVals(bat->values[3], bat->values[4], bat->values[5]);
			disp.putStr(00, 34, &MENU_ITEM_FONT, str);
			printVals(bat->values[6], bat->values[7], bat->values[8]);
			disp.putStr(00, 51, &MENU_ITEM_FONT, str);
			printVals(bat->values[9], bat->values[10], bat->values[11]);
			disp.putStr(00, 68, &MENU_ITEM_FONT, str);
			printVals(bat->values[12], bat->values[13], bat->values[14]);
			disp.putStr(00, 85, &MENU_ITEM_FONT, str);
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
			outItemString(disp, 0, 72, "T min/max", str);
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
			printValue(96, "Bal ext min", BatteryInfo::VAL_BAL_EXT_MIN, 0, "mV");
		}
		if(varParam == 7){
			printValue(12, "Curr limit 1", BatteryInfo::VAL_CURRENT_LIMIT1, 0, "");
			printValue(24, "Curr limit 2", BatteryInfo::VAL_CURRENT_LIMIT2, 0, "");
			printValue(36, "Node ID", BatteryInfo::VAL_NODE_ID, 0, "");
			printValue(48, "Config ver", BatteryInfo::VAL_CONFIG_VERSION, 0, "");
			printDate(60, "Flash", BatteryInfo::VAL_FLASH_DATE);
		}

		//Print status bar
		printFooter(disp);

		disp.flushfill(&ui.color.background);
		//Cyclic delay
		vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(BASE_TSK_PERIOD));
	}
}

void invertorInfo(Disp& disp){
	TickType_t xLastWakeTime = xTaskGetTickCount();
	uint8_t varParam = 0;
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
				if(keyState(kNext)){
					varParam++;
					varParam = varParam & 1;
				}else if(keyState(kMode)){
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
		if(varParam == 0){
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
		else{
			printParameter(disp, 0, 12, "dcBus i", invState.dcBusCurrent, 2, "A");
			printParameter(disp, 0, 24, "dcBus v", invState.dcBusVoltage, 2, "V");
			printParameter(disp, 0, 36, "chargeLim v", invState.batteryChargingVoltage, 2, "V");
			printParameter(disp, 0, 48, "chargeLim i", invState.batteryChargingCurrentLimit, 0, "A");
			printParameter(disp, 0, 60, "batMaxCap", invState.batteryMaxCapacity, 0, "Wh");
		}

		//Print status bar
		printFooter(disp);

		disp.flushfill(&ui.color.background);
		//Cyclic delay
		vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(BASE_TSK_PERIOD));
	}
}

/******************************************************************************
 * Base task
 */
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
						if(Prm::basepreset.val == VAR_BAT && Battery::get_cells_number() > 0){
							batInfo(disp, 0);
						}else if(Prm::basepreset.val == VAR_INV){
							invertorInfo(disp);
						}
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

		if(Battery::get_rem_pc() < 10 && batTime < xTaskGetTickCount()){
			BeepTime(ui.beep.error.time, ui.beep.error.freq);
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
