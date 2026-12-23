/*!****************************************************************************
 * @file		footer.c
 * @author		d_el
 * @version		V1.0
 * @date		Dec 20, 2023
 * @copyright	License (MIT). Copyright (c) 2023 Storozhenko Roman
 * @brief
 */

/*!****************************************************************************
 * Include
 */
#include <inttypes.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <FreeRTOS.h>
#include <task.h>
#include <queue.h>
#include <semphr.h>
#include <plog.h>
#include "ui.h"
#include "hal/rtc.h"
#include "hal/beep.h"
#include "systemTSK.h"
#include <prmSystem.h>
#include <lwip/tcpip.h>
#include "bmzTSK.h"

/*!****************************************************************************
 * @brief	Print the alarm of the battery in the bottom line. If there are several ones, switch them every 2 s
 * @return	false if there are no alarms
 */
static bool printAlarm(Disp& disp){
	uint16_t mask = Battery::get_alarm_mask();
	if(mask == 0){
		return false;
	}
	uint8_t skip = xTaskGetTickCount() / pdMS_TO_TICKS(2000) % __builtin_popcount(mask);
	while(skip--){
		mask &= mask - 1;
	}
	uint8_t node_id = Battery::NODE_ID_FIRST + __builtin_ctz(mask);

	char error[20] = "alarm";
	Battery::get_by_node(node_id)->get_first_error(error, sizeof(error));
	char str[160 / 6 + 1];
	snprintf(str, sizeof(str), "Bat %u: %-26s", node_id, error); // Spaces make the red line of the full width
	disp.fillRect(0, 119, 160, 9, red);
	disp.setColor(red, white);
	disp.putStr(0, 120, &font6x8, str);
	disp.setColor(black, white);
	return true;
}

/*!****************************************************************************
 * @brief
 */
void printFooter(Disp& disp){
	static uint8_t modeIlimPrev = 0;
	static bool enablePrev = 0;
	static char str[30];

	//Print line
	disp.line(0, 107, 159, 107, halfLightGray);
	//Not failure
	disp.setColor(black, white);

	//Print output power
	int32_t current = Battery::get_sum_curent();
	bool minus = current < 0;
	current = abs(current);
	uint32_t power = Battery::get_avg_voltage() * current / 10000;
	snprintf(str, sizeof(str), "%s%03" PRIu32 ".%01" PRIu32 " W", minus ? "-" : "", power / 10, power % 10);
	disp.putStr(0, 110, &font6x8, str);

	//Print time
	struct tm tm;
	time_t unixTime = time(NULL);
	localtime_r(&unixTime, &tm);
	strftime(str, sizeof(str), "%H:%M:%S", &tm);
	disp.putStr(110, 110, &font6x8, str);

	if(!printAlarm(disp)){
		//Print battery temperature
		int16_t t = Battery::get_max_temperature();
		snprintf(str, sizeof(str), "%2" PRIi16" \xB0\x43", t);
		disp.putStr(0, 120, &font6x8, str);

		snprintf(str, sizeof(str), "Bat %" PRIi16"", Battery::get_cells_number());
		disp.putStr(60, 120, &font6x8, str);

		strftime(str, sizeof(str), "%d.%m.%y", &tm);
		disp.putStr(110, 120, &font6x8, str);
	}

	//Print LAN status
	static TickType_t xTime;
	static uint8_t ledon = 0;
	if(fp.state.lanLink != 0){
		if(fp.state.httpactiv != 0){
			xTime = xTaskGetTickCount();
			ledon = 1;
			fp.state.httpactiv = 0;
		}
		if((ledon != 0)&&((xTaskGetTickCount() - xTime) >= 200)){
			ledon = 0;
		}

		if(ledon == 0){
			disp.setColor(black, white);
		}else{
			disp.setColor(black, red);
		}
		disp.putStr(60, 110, &font6x8, "LAN");
	}

//	if(reg_getremote()){
//		disp.setColor(black, white);
//		snprintf(str, sizeof(str), "RMT");
//		disp.putStr(85, 110, &font6x8, str);
//	}

	if(Prm::trackingStatus.val){
		disp.setColor(black, white);
		snprintf(str, sizeof(str), "TRK");
		disp.putStr(85, 110, &font6x8, str);
	}
}

/******************************** END OF FILE ********************************/
