/*!****************************************************************************
 * @file		canopenTSK.cpp
 * @author		d_el
 * @version		V1.0
 * @date		Dec 23, 2026
 * @copyright	License (MIT). Copyright (c) 2026 Storozhenko Roman
 * @brief		CANopen stack and reception of the battery TPDOs
 */

/*!****************************************************************************
 * Include
 */
#include <string.h>
#include <FreeRTOS.h>
#include <task.h>
#include <queue.h>
#include <plog.h>
#include <hal/can.h>
#include <CO_app.h>
#include "bmzTSK.h"
#include "bmzInfo.h"
#include "bmzBalance.h"
#include "canopenTSK.h"

/*!****************************************************************************
 * MEMORY
 */
#define LOG_LOCAL_LEVEL P_LOG_ERROR /*P_LOG_ERROR P_LOG_DEBUG P_LOG_VERBOSE*/
static const char *logTag = "canopen";

// CANopen node id of the panel, must be in the range 32..63, see CO_config.h
#define PANEL_NODE_ID  32

// Battery COB-ID = TPDO base + node id
#define TPDO_MASK  0x7C0
#define TPDO_status  0x0C0
#define TPDO_main_switch  0x100
#define TPDO_cells_minmax_status  0x140
#define TPDO_current  0x1C0
#define TPDO_cells_voltage_03  0x200
#define TPDO_cells_voltage_47  0x240
#define TPDO_cells_voltage_811  0x280
#define TPDO_cells_voltage_1215  0x2C0
#define TPDO_temperature  0x300
#define TPDO_specs  0x380
#define TPDO_overall_voltage  0x3C0
#define TPDO_ready  0x6C0

#define qLen 32

// The battery is offline if there are no frames from it during this time. The status is sent every 500 ms
#define BATTERY_TIMEOUT  pdMS_TO_TICKS(3000)

typedef struct{
	uint16_t base;
	uint8_t len; // Minimal length of the frame
	uint8_t number;
	void (Battery::*handler)(uint8_t number, uint32_t can_id, uint8_t len, uint8_t* data);
}tpdo_t;

typedef struct{
	const tpdo_t* tpdo;
	uint16_t can_id;
	uint8_t len;
	uint8_t rxdata[8];
}event_t;

static const tpdo_t tpdos[] = {
	{ TPDO_status,				8, 0, &Battery::handle_nmt },
	{ TPDO_main_switch,			6, 0, &Battery::handle_status_mainswitch },
	{ TPDO_cells_minmax_status,	6, 0, &Battery::handle_cellminmax_status },
	{ TPDO_current,				6, 0, &Battery::handle_current },
	{ TPDO_cells_voltage_03,	8, 0, &Battery::handle_voltage },
	{ TPDO_cells_voltage_47,	8, 1, &Battery::handle_voltage },
	{ TPDO_cells_voltage_811,	8, 2, &Battery::handle_voltage },
	{ TPDO_cells_voltage_1215,	8, 3, &Battery::handle_voltage },
	{ TPDO_temperature,			6, 0, &Battery::handle_temperature },
	{ TPDO_specs,				2, 0, &Battery::handle_specs },
	{ TPDO_overall_voltage,		6, 0, &Battery::handle_overall_voltage },
	{ TPDO_ready,				8, 0, &Battery::handle_ready },
};

static StaticQueue_t xStaticQueue; /* The variable used to hold the queue's data structure. */
static uint8_t ucQueueStorageArea[qLen * sizeof(event_t)];
static QueueHandle_t queuebus;

static CANopenNodeSTM32 canopenNode;

static void tpdoRxcb(void* object, void* message);
static void tpdo_process(event_t& event);
static void check_online();

/*!****************************************************************************
 * @brief	CANopen process and receive battery TPDOs
 */
void canopenTSK(void* pPrm){
	(void)pPrm;

	queuebus = xQueueCreateStatic(qLen, sizeof(event_t), ucQueueStorageArea, &xStaticQueue);
	for(const auto& tpdo : tpdos){
		if(!CO_CANrxSubscribe(tpdo.base, TPDO_MASK, const_cast<tpdo_t*>(&tpdo), tpdoRxcb)){
			P_LOGE(logTag, "Fail subscribe to 0x%X", tpdo.base);
		}
	}

	canopenNode.desiredNodeID = PANEL_NODE_ID;
	canopenNode.baudrate = 500;
	canopenNode.CANHandle = can1;
	if(canopen_app_init(&canopenNode) != 0){
		P_LOGE(logTag, "Fail init CANopen"); // canopen_app_process() will try again
	}

	while(1){
		event_t event;
		if(xQueueReceive(queuebus, &event, pdMS_TO_TICKS(1))){
			tpdo_process(event);
		}
		check_online();
		canopen_app_process();
		bmzInfo_process();
		bmzBalance_process();
	}
}

/*!****************************************************************************
 * @brief	TPDO receive callback, called from the CAN interrupt
 */
static void tpdoRxcb(void* object, void* message){
	event_t event = {};
	event.tpdo = static_cast<const tpdo_t*>(object);
	event.can_id = CO_CANrxMsg_readIdent(message);
	event.len = CO_CANrxMsg_readDLC(message);
	memcpy(event.rxdata, CO_CANrxMsg_readData(message), sizeof(event.rxdata));
	xQueueSendToBackFromISR(queuebus, &event, nullptr);
}

/*!****************************************************************************
 * @brief	Pass TPDO to the battery
 */
static void tpdo_process(event_t& event){
	const tpdo_t& tpdo = *event.tpdo;
	uint8_t node_id = event.can_id - tpdo.base;
	Battery* battery = Battery::get_by_node(node_id);
	if(battery == nullptr || event.len < tpdo.len){
		return;
	}

	battery->last_rx = xTaskGetTickCount();
	// Register new battery
	if(tpdo.base == TPDO_status){
		battery->id = node_id;
	}
	(battery->*tpdo.handler)(tpdo.number, event.can_id, event.len, event.rxdata);
}

/*!****************************************************************************
 * @brief	Set batteries offline by timeout
 */
static void check_online(){
	TickType_t now = xTaskGetTickCount();
	Battery* battery;
	for(uint8_t node_id = Battery::NODE_ID_FIRST; (battery = Battery::get_by_node(node_id)) != nullptr; node_id++){
		if(battery->is_online() && now - battery->last_rx >= BATTERY_TIMEOUT){
			battery->set_offline();
			P_LOGE(logTag, "Battery %u is offline", node_id);
		}
	}
}

/******************************** END OF FILE ********************************/
