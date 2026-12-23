/*!****************************************************************************
 * @file		bmzBalance.cpp
 * @author		d_el
 * @version		V1.0
 * @date		Dec 23, 2026
 * @copyright	License (MIT). Copyright (c) 2026 Storozhenko Roman
 * @brief		External balancing of all batteries
 */

/*!****************************************************************************
 * Include
 */
#include <FreeRTOS.h>
#include <task.h>
#include <prmSystem.h>
#include <CO_app.h>
#include "bmzTSK.h"
#include "bmzBalance.h"

/*!****************************************************************************
 * MEMORY
 */
#define COBID_BALANCE  0x084

/* Command keys. BMS firmware compares them with the constants which are the same in all its profiles and are not
 * available by SDO. 0x4002:05..08 are the voltage thresholds, not the keys. */
#define KEY_START  2
#define KEY_STOP  1

#define CELLS_ALL  0xFFFF
#define START_PERIOD  pdMS_TO_TICKS(2000)
#define STOP_PERIOD  pdMS_TO_TICKS(200)
#define STOP_NUMBER  3 // Repeat, BMS continues to balance up to 2 hours if it misses the command

static struct{
	TickType_t time; // Of the last command
	uint16_t target;
	uint8_t stops;
	bool active;
}channels[16];

/*!****************************************************************************
 * @brief
 */
static bool send(uint8_t node_id, uint8_t key, uint16_t target, uint16_t mask){
	const uint8_t data[8] = { node_id, key, uint8_t(target), uint8_t(target >> 8), uint8_t(mask), uint8_t(mask >> 8), 0, 0 };
	return CO_CANsendRaw(COBID_BALANCE, sizeof(data), data);
}

/*!****************************************************************************
 * @brief	Keep balancing on all online batteries, not more than one frame per call
 */
void bmzBalance_process(void){
	static bool running = false;
	static TickType_t start = 0;
	TickType_t now = xTaskGetTickCount();
	uint16_t target = Prm::balTarget.val;
	bool enable = Prm::balancingOnOff.val == Prm::mask_OnOff::On;

	if(enable && !running){
		start = now;
	}
	if(enable && Prm::balTime.val != 0 && now - start >= pdMS_TO_TICKS(Prm::balTime.val * 60UL * 1000)){
		Prm::balancingOnOff.val = Prm::mask_OnOff::Off;
		enable = false;
	}
	running = enable;

	for(uint8_t i = 0; i < sizeof(channels) / sizeof(channels[0]); i++){
		auto& channel = channels[i];
		uint8_t node_id = Battery::NODE_ID_FIRST + i;
		Battery* battery = Battery::get_by_node(node_id);
		if(battery == nullptr || !battery->is_online()){ // It will be stopped when it returns, if required
			continue;
		}

		if(enable && (!channel.active || channel.target == target)){
			if(channel.active && now - channel.time < START_PERIOD){
				continue;
			}
			if(send(node_id, KEY_START, target, CELLS_ALL)){
				channel = { now, target, 0, true };
			}
			return;
		}

		// Disabled, or the target is changed: BMS accepts a new target only after stop
		if(channel.active){
			if(channel.stops > 0 && now - channel.time < STOP_PERIOD){
				continue;
			}
			if(send(node_id, KEY_STOP, 0, 0)){
				channel.time = now;
				channel.active = ++channel.stops < STOP_NUMBER;
			}
			return;
		}
	}
}

/******************************** END OF FILE ********************************/
