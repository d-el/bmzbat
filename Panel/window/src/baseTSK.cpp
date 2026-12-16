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

void batInfo(Disp& disp){
	TickType_t xLastWakeTime = xTaskGetTickCount();
	uint8_t varParam = 0;
	char str[64];
	bool finishBeep = false;

	disp.fillScreen(black);
	ksSet(30, 3, kUp | kDown);
	enco_settic(1);

	int8_t battery = 0;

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
					varParam = varParam & 1;
				}else if(keyState(kFunc)){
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

		if(up){
			up = false;
			battery++;
			if(battery >= Battery::get_cells_number()){
				battery = 0;
			}
		}

		if(down){
			up = false;
			if(battery > 0){
				battery--;
			}else{
				battery = Battery::get_cells_number() ? Battery::get_cells_number() - 1 : 0;
			}
		}

		auto bat = Battery::get_battery(battery);
		disp.setColor(black, green);
		snprintf(str, sizeof(str), "/Battery #%i, %s", battery, bat->get_ready_string());
		disp.putStr(00, 00, &MENU_ITEM_FONT, str);

		disp.setContentColor(white);
		if(varParam == 0){
			printParameter(disp, 0, 12, "Voltage", bat->voltage, 3, "V");
			printParameter(disp, 0, 24, "Delta", bat->vdelta, 0, "mV");
			printParameter(disp, 0, 36, "Current", bat->current, 2, "A");
			printParameter(disp, 0, 48, "SpecCurrent", bat->spec_current, 1, "A");
			printParameter(disp, 0, 60, "SOC", bat->soc, 0, "%");
			printParameter(disp, 0, 72, "Main Switch", bat->main_switch, 0, "");
			printParameter(disp, 0, 84, "Temperature", bat->temperature_max, 0, "\xb0""C");
		}
		if(varParam == 1){
			snprintf(str, sizeof(str), "%04" PRIu16 "  %04" PRIu16 "  %04" PRIu16, bat->values[0], bat->values[1], bat->values[2]);
			disp.putStr(00, 17, &MENU_ITEM_FONT, str);
			snprintf(str, sizeof(str), "%04" PRIu16 "  %04" PRIu16 "  %04" PRIu16, bat->values[3], bat->values[4], bat->values[5]);
			disp.putStr(00, 34, &MENU_ITEM_FONT, str);
			snprintf(str, sizeof(str), "%04" PRIu16 "  %04" PRIu16 "  %04" PRIu16, bat->values[6], bat->values[7], bat->values[8]);
			disp.putStr(00, 51, &MENU_ITEM_FONT, str);
			snprintf(str, sizeof(str), "%04" PRIu16 "  %04" PRIu16 "  %04" PRIu16, bat->values[9], bat->values[10], bat->values[11]);
			disp.putStr(00, 68, &MENU_ITEM_FONT, str);
			snprintf(str, sizeof(str), "%04" PRIu16 "  %04" PRIu16 "  %04" PRIu16, bat->values[12], bat->values[13], bat->values[14]);
			disp.putStr(00, 85, &MENU_ITEM_FONT, str);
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

	int8_t battery = 0;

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
				}else if(keyState(kFunc)){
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

		regState_t invState = {};
		reg_getState(&invState);
		disp.setContentColor(green);
		disp.putStr(00, 0, &MENU_ITEM_FONT, "/Invertor");
		disp.setContentColor(white);
		if(!varParam){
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
			if(reg_getremote() || Prm::trackingStatus.val){
				BeepTime(Prm::bpErrOnOff ? ui.beep.error.time : 0, ui.beep.error.freq);
				if(keyState(kFunc)){
					if(Prm::trackingStatus.val){
						Prm::trackingMode.val = Prm::mask_trackingMode::disable;
					}
				}
			}else{
				BeepTime(Prm::bpKeyOnOff ? ui.beep.key.time : 0, ui.beep.key.freq);
				if(func == false){
					if(keyState(kNext)){
						//selWindow(chargerWindow);
						varParam++;
						if(varParam >= VAR_NUMBER){
							varParam = VAR_BAT;
						}
					}else if(keyState(kMode)){
					}else if(keyState(kFunc)){
						if(!varParam){
							batInfo(disp);
						}else{
							invertorInfo(disp);
						}
					}else if(keyState(kOnOff)){
						reg_enableSet(!0);
					}else if(keyState(kUp)){
						//params[Prm::basepreset.val].p[varParam]->bigstep(1);
					}else if(keyState(kDown)){
						//params[Prm::basepreset.val].p[varParam]->bigstep(-1);
					}else if(keyState(kZero)){
						//params[Prm::basepreset.val].p[varParam]->setdef();
					}
				}
//				else{ // func == true
//					func = false;
//					if(keyState(kNext)){
//						if(!0){
//							//nextPreset();
//						}else{
//							BeepTime(Prm::bpErrOnOff ? ui.beep.error.time : 0, ui.beep.error.freq);
//						}
//					}
//					else if(keyState(kMode)){
//						//selWindow(settingWindow);
//					}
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
//				}
			}
		}

		if(varParam == VAR_BAT){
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
		}else if(varParam == VAR_INV){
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

		// Print status bar
		printFooter(disp);

		disp.flushfill(&ui.color.background);

		// Cyclic delay
		vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(BASE_TSK_PERIOD));
	}
}

/******************************** END OF FILE ********************************/
