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
#include <FreeRTOS.h>
#include <task.h>
#include <queue.h>
#include <semphr.h>
#include <plog.h>
#include <hal/can.h>
#include <plog.h>
#include <map>
#include <array>
#include <algorithm>
#include "bmzTSK.h"

/*!****************************************************************************
 * MEMORY
 */
#define LOG_LOCAL_LEVEL P_LOG_ERROR /*P_LOG_ERROR P_LOG_DEBUG P_LOG_VERBOSE*/
static const char *logTag = "bmz";

// First node id in battery chain
#define NODE_ID  0x41

// Node ID CAN objects
#define ID_NMT  0x080
#define TPDO_main_switch  0xC0
#define TPDO_cells_minmax_status  0x100
#define TPDO_current  0x180
#define TPDO_cells_voltage_03  0x1C0
#define TPDO_cells_voltage_47  0x200
#define TPDO_cells_voltage_811  0x240
#define TPDO_cells_voltage_1215  0x280
#define TPDO_temperature  0x2C0
#define TPDO_specs  0x340
#define TPDO_ready  0x680

#define qLen 8

typedef enum{
	busNotUse,
	busTx,
	busRx,
	busError
}eventType_t ;

typedef struct{
	eventType_t event;
	uint32_t can_id;
	uint8_t rxdata[8];
	canError_type error;
}event_t;

static StaticQueue_t xStaticQueue; /* The variable used to hold the queue's data structure. */
static uint8_t ucQueueStorageArea[qLen * sizeof(event_t)];
static QueueHandle_t queuebus;

static const uint16_t canwait = 100;

std::array<Battery, 16> batteries;

static void canTxcb(can_type *canx);
static void canRxcb(can_type *canx, uint32_t id, uint8_t fifoNumber, uint8_t data[8]);
static void canErorcb(can_type *canx, canError_type error);
static bool can_bus_init(void);

using dispatcher_handler = void (*)(uint32_t can_id, uint8_t data[8]);
std::map<uint32_t, dispatcher_handler> dispatcher;

/*!****************************************************************************
 * @brief
 */
void bmzTSK(void* pPrm){
	(void)pPrm;
	can_bus_init();

	while(1){
		event_t event;
		if(xQueueReceive(queuebus, &event, canwait)){
			// Register new battery
			if(event.event == busRx && event.can_id >= ID_NMT + NODE_ID && event.can_id <= ID_NMT + NODE_ID + 16){
				uint32_t node_id = event.can_id - ID_NMT;
				uint32_t bat_number = node_id - NODE_ID;
				batteries[bat_number].id = node_id;
				if(dispatcher.count(TPDO_cells_voltage_03 + node_id) == 0){
					dispatcher[TPDO_main_switch + node_id] =  [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_main_switch - NODE_ID].handle_status_mainswitch(0, can_id, 8, data); };
					dispatcher[TPDO_cells_minmax_status + node_id] =  [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_cells_minmax_status - NODE_ID].handle_cellminmax_status(0, can_id, 8, data); };
					dispatcher[TPDO_current + node_id] =  [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_current - NODE_ID].handle_current(0, can_id, 8, data); };
					dispatcher[TPDO_cells_voltage_03 + node_id] = [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_cells_voltage_03 - NODE_ID].handle_voltage(0, can_id, 8, data); };
					dispatcher[TPDO_cells_voltage_47 + node_id] = [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_cells_voltage_47 - NODE_ID].handle_voltage(1, can_id, 8, data); };
					dispatcher[TPDO_cells_voltage_811 + node_id] = [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_cells_voltage_811 - NODE_ID].handle_voltage(2, can_id, 8, data); };
					dispatcher[TPDO_cells_voltage_1215 + node_id] = [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_cells_voltage_1215 - NODE_ID].handle_voltage(3, can_id, 8, data); };
					dispatcher[TPDO_temperature + node_id] = [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_temperature - NODE_ID].handle_temperature(0, can_id, 8, data); };
					dispatcher[TPDO_specs + node_id] = [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_specs - NODE_ID].handle_specs(0, can_id, 8, data); };
					dispatcher[TPDO_ready + node_id] = [](uint32_t can_id, uint8_t data[8]){ batteries[can_id - TPDO_ready - NODE_ID].handle_ready(0, can_id, 8, data); };
				}
			}

			// Dispatch message
			else{
				for(const auto& d: dispatcher){
					if(d.first == event.can_id){
						d.second(event.can_id, &event.rxdata[0]);
					}
				}
			}
		}
	}
}

static void canTxcb(can_type *canx){
	(void)canx;

	P_LOGD(logTag, "tx ok");
	event_t event = { .event = busTx, .can_id = 0, .rxdata = {}, .error = canNo };
	xQueueSendToBackFromISR(queuebus, (void*)&event, 0);
}

static void canRxcb(can_type *canx, uint32_t id, uint8_t fifoNumber, uint8_t data[8]){
	(void)canx;

	P_LOGD(logTag, "FIFO %u message pending, %X, %X", fifoNumber, data[0], data[1]);
	event_t event = { .event = busRx, .can_id = id, .rxdata = { data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7] }, .error = canNo };
	xQueueSendToBackFromISR(queuebus, (void*)&event, 0);
}

static void canErorcb(can_type *canx, canError_type error){
	(void)canx;

	P_LOGD(logTag, "error %u", error);
	event_t event = { .event = busError, .can_id = 0, .rxdata = {}, .error = error };
	xQueueSendToBackFromISR(queuebus, (void*)&event, 0);
}

static bool can_bus_init(void){
	if(!can_init(can1, CAN_BUS_BR500K, false, false)){
		return false;
	}

	const canFilterDescriptor_type canFilte_pass_all = {
		.idHigh = 0,
		.idLow = 0,
		.maskIdHigh = 0,
		.maskIdLow = 0
	};
	if(!can_filterinit(can1, &canFilte_pass_all, 0/*filterNumber*/, 0/*fifoNumber*/)){
		return false;
	}

	queuebus = xQueueCreateStatic(qLen, sizeof(event_t), ucQueueStorageArea, &xStaticQueue);
	if(queuebus == NULL){
		return false;
	}
	can_setCallback(can1, canTxcb, canRxcb, canErorcb);

	return true;
}

const char* Battery::get_ready_string(){
	const char* stat[3] = { "busy", "nc", "redy"};
	if(ready > 2){
		static char s[8];
		snprintf(s, sizeof(s), "0x%02X", ready);
		return s;
	}
	return stat[ready];
}

void Battery::handle_status_mainswitch(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	uint32_t status = data[0] | data[1] << 8 | data[2] << 16 | data[3] << 24;
	main_switch = data[5];
}

void Battery::handle_cellminmax_status(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	uint16_t min = data[0] | data[1] << 8;
	uint16_t max = data[2] | data[3] << 8;
	status = data[4] | data[5] << 8;
}

void Battery::handle_current(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	current = data[0] | data[1] << 8;
	soc = data[5];
}

void Battery::handle_voltage(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)len;
	memcpy(&vtpdo[number][0], data, 8);
	if(number == 3){
		for(int i = 0; i < 16; i++){
			values[i] = (uint16_t)vtpdo[i / 4][(i % 4) * 2] | ((uint16_t)vtpdo[i / 4][(i % 4) * 2 + 1] << 8);
		}
		auto max_it = std::ranges::max_element(values);
		vmax = *max_it;
		imax = std::ranges::distance(values.begin(), max_it);
		auto min_it = std::ranges::min_element(values);
		vmin = *min_it;
		imin = std::ranges::distance(values.begin(), min_it);
		vdelta = vmax - vmin;
		voltage = std::ranges::fold_left(values, 0, std::plus{});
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
	//spec_current = data[0] | data[1] << 8;
	//P_LOGE(logTag, "spec_current %u, 0: %u, 1: %u", spec_current, data[0], data[1]);
}

void Battery::handle_ready(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data){
	(void)can_id;
	(void)number;
	(void)len;
	ready = data[4];
}

Battery* Battery::get_battery(uint8_t index){
	if(index >= get_cells_number()){
		return nullptr;
	}
	return &batteries[index];
}

uint8_t Battery::get_cells_number(){
	int32_t num = 0;
	for(const auto& item : batteries){
		if(item.id >= 0){
			num++;
		}
	}
	return num;
}

uint32_t Battery::get_avg_voltage(){
	int32_t sum = 0;
	int32_t num = 0;
	for(const auto& item : batteries){
		if(item.id >= 0){
			sum += item.voltage;
			num++;
		}
	}
	return sum / num;
}

int32_t Battery::get_sum_curent(){
	int32_t sum = 0;
	for(const auto& item : batteries){
		if(item.id >= 0){
			sum += item.current;
		}
	}
	return sum;
}

uint32_t Battery::get_rem_cap(){
	int32_t sum = 0;
	for(const auto& item : batteries){
		if(item.id >= 0){
			sum += (2500/*W*h*/ * item.soc) / 100;
		}
	}
	return sum;
}


uint8_t Battery::get_rem_pc(){
	int32_t sum = 0;
	int32_t num = 0;
	for(const auto& item : batteries){
		if(item.id >= 0){
			sum += item.soc;
			num++;
		}
	}
	return std::clamp(sum / num, int32_t(0), int32_t(100));
}

int8_t Battery::get_max_temperature(){
	auto b = std::max_element(
		std::begin(batteries),
		std::end(batteries),
		[](const Battery& a, const Battery& b) { return a.temperature_max < b.temperature_max; }
	);
	return b->temperature_max;
}

/******************************** END OF FILE ********************************/
