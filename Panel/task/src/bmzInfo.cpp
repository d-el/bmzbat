/*!****************************************************************************
 * @file		bmzInfo.cpp
 * @author		d_el
 * @version		V1.0
 * @date		Dec 23, 2026
 * @copyright	License (MIT). Copyright (c) 2026 Storozhenko Roman
 * @brief		Battery identifiers and settings, read once by SDO when the battery is found
 */

/*!****************************************************************************
 * Include
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <FreeRTOS.h>
#include <task.h>
#include <plog.h>
#include <CO_app.h>
#include "bmzTSK.h"
#include "bmzInfo.h"

/*!****************************************************************************
 * MEMORY
 */
#define LOG_LOCAL_LEVEL P_LOG_ERROR /*P_LOG_ERROR P_LOG_DEBUG P_LOG_VERBOSE*/
static const char *logTag = "bmzinfo";

// Battery SDO server COB-ID = base + node id
#define SDO_RX  0x480
#define SDO_TX  0x4C0

#define SDO_TIMEOUT  1000 // [ms]
#define SDO_FLASH_TIMEOUT  4000 // [ms] The identifiers are read from SPI flash
#define SDO_PAUSE  pdMS_TO_TICKS(50) // Between the requests
#define SDO_ATTEMPTS  2
#define SDO_MAX_FAILS  3 // Stop reading if so many objects in a row are not answered

enum type_t{
	BLOCK,
	U8,
	S8,
	U16,
	U32
};

typedef struct{
	uint16_t index;
	uint8_t subindex;
	type_t type;
	uint8_t number; // BatteryInfo::block_t or BatteryInfo::value_t
}item_t;

/* Read only. Do not add objects here without checking README.md: BMS executes commands on reading of some of them,
 * 0x3025:03 reboots BMS, 0x3055:01 clears the error log. */
static const item_t items[] = {
	{ 0x1001, 0x01, BLOCK, BatteryInfo::BLOCK_VENDOR },
	{ 0x1001, 0x02, BLOCK, BatteryInfo::BLOCK_VENDOR },
	{ 0x1001, 0x03, BLOCK, BatteryInfo::BLOCK_VENDOR },
	{ 0x1001, 0x04, BLOCK, BatteryInfo::BLOCK_VENDOR },
	{ 0x1002, 0x02, BLOCK, BatteryInfo::BLOCK_MODEL },
	{ 0x1002, 0x03, BLOCK, BatteryInfo::BLOCK_MODEL },
	{ 0x1002, 0x04, BLOCK, BatteryInfo::BLOCK_MODEL },
	{ 0x1002, 0x05, BLOCK, BatteryInfo::BLOCK_MODEL },
	{ 0x1011, 0x02, BLOCK, BatteryInfo::BLOCK_BATCH },
	{ 0x1011, 0x03, BLOCK, BatteryInfo::BLOCK_BATCH },
	{ 0x1011, 0x04, BLOCK, BatteryInfo::BLOCK_BATCH },
	{ 0x1011, 0x05, BLOCK, BatteryInfo::BLOCK_BATCH },
	{ 0x1005, 0x01, BLOCK, BatteryInfo::BLOCK_SERIAL },
	{ 0x1005, 0x02, BLOCK, BatteryInfo::BLOCK_SERIAL },
	{ 0x1005, 0x03, BLOCK, BatteryInfo::BLOCK_SERIAL },
	{ 0x1005, 0x04, BLOCK, BatteryInfo::BLOCK_SERIAL },
	{ 0x1003, 0x01, U16, BatteryInfo::VAL_FW_VERSION },
	{ 0x1003, 0x05, U32, BatteryInfo::VAL_MFG_DATE },
	{ 0x1003, 0x07, U32, BatteryInfo::VAL_LOT },
	{ 0x1010, 0x01, U32, BatteryInfo::VAL_FLASH_DATE },
	{ 0x4001, 0x01, U16, BatteryInfo::VAL_OVP_L1 },
	{ 0x4001, 0x03, U16, BatteryInfo::VAL_OVP_L1_REC },
	{ 0x4001, 0x05, U16, BatteryInfo::VAL_OVP_L2 },
	{ 0x4001, 0x0F, U16, BatteryInfo::VAL_OVP_MAX },
	{ 0x4002, 0x01, U16, BatteryInfo::VAL_UVP_WARN },
	{ 0x4002, 0x07, U16, BatteryInfo::VAL_UVP_WORK },
	{ 0x4002, 0x05, U16, BatteryInfo::VAL_UVP_CUTOFF },
	{ 0x4002, 0x0D, U16, BatteryInfo::VAL_UVP_DEEP },
	{ 0x400A, 0x01, U16, BatteryInfo::VAL_BAL_START },
	{ 0x400A, 0x02, U16, BatteryInfo::VAL_BAL_DELTA },
	{ 0x400C, 0x04, U16, BatteryInfo::VAL_BAL_CELL_MIN },
	{ 0x4002, 0x03, U16, BatteryInfo::VAL_BAL_EXT_MIN },
	{ 0x4004, 0x01, S8, BatteryInfo::VAL_OTP_L1 },
	{ 0x4004, 0x05, S8, BatteryInfo::VAL_OTP_L2 },
	{ 0x4005, 0x01, S8, BatteryInfo::VAL_UTP_L1 },
	{ 0x4005, 0x05, S8, BatteryInfo::VAL_UTP_L2 },
	{ 0x4008, 0x01, U16, BatteryInfo::VAL_CURRENT_LIMIT1 },
	{ 0x4009, 0x09, U16, BatteryInfo::VAL_CURRENT_LIMIT2 },
	{ 0x400E, 0x01, U8, BatteryInfo::VAL_NODE_ID },
	{ 0x4010, 0x01, U8, BatteryInfo::VAL_CONFIG_VERSION },
};
static const size_t items_number = sizeof(items) / sizeof(items[0]);

static struct{
	uint8_t node_id; // Battery which is being read, 0 - no one
	size_t item;
	uint8_t attempt;
	uint8_t fails; // Not answered objects in a row
	bool requested;
	TickType_t time; // Of the last action
}reader;

/*!****************************************************************************
 * @brief	Save received object
 */
static void save(BatteryInfo& info, const item_t& item, const uint8_t* data, size_t len){
	if(item.type == BLOCK){
		auto& block = info.blocks[item.number];
		if(len > sizeof(block.data) - block.len){
			len = sizeof(block.data) - block.len;
		}
		memcpy(&block.data[block.len], data, len);
		block.len += len;
		return;
	}

	size_t size = item.type == U32 ? 4 : item.type == U16 ? 2 : 1;
	if(len < size){
		return;
	}
	uint32_t value = 0;
	for(size_t i = 0; i < size; i++){
		value |= (uint32_t)data[i] << (8 * i);
	}
	info.values[item.number] = item.type == S8 ? (int8_t)value : (int32_t)value;
	info.valid |= 1UL << item.number;
}

/*!****************************************************************************
 * @brief	Go to the next object or finish
 */
static void next_item(BatteryInfo& info, bool success){
	const item_t& prev = items[reader.item];
	do{
		reader.item++;
		// The rest of the block is useless without the missed part
	}while(!success && prev.type == BLOCK && reader.item < items_number &&
			items[reader.item].type == BLOCK && items[reader.item].number == prev.number);
	reader.attempt = 0;
	if(reader.item >= items_number || reader.fails >= SDO_MAX_FAILS){
		if(reader.fails >= SDO_MAX_FAILS){
			P_LOGE(logTag, "Battery %u does not answer to SDO", reader.node_id);
		}
		info.state = BatteryInfo::STATE_DONE;
		reader.node_id = 0;
	}
}

/*!****************************************************************************
 * @brief	Find the next battery to read
 */
static void find_battery(void){
	Battery* battery;
	for(uint8_t node_id = Battery::NODE_ID_FIRST; (battery = Battery::get_by_node(node_id)) != nullptr; node_id++){
		if(battery->is_online() && battery->info.state == BatteryInfo::STATE_NONE){
			battery->info.state = BatteryInfo::STATE_READING;
			reader = {};
			reader.node_id = node_id;
			reader.time = xTaskGetTickCount();
			return;
		}
	}
}

/*!****************************************************************************
 * @brief	Read the found batteries one by one, one SDO transfer at a time. Does not block
 */
void bmzInfo_process(void){
	if(CO == NULL){ // CANopen is not started
		reader.requested = false;
		return;
	}
	if(reader.node_id == 0){
		find_battery();
		return;
	}

	CO_SDOclient_t* client = CO->SDOclient;
	Battery* battery = Battery::get_by_node(reader.node_id);
	// Offline battery has its info cleared, it will be read from the beginning when it returns
	if(!battery->is_online() || battery->info.state != BatteryInfo::STATE_READING){
		CO_SDOclientClose(client);
		reader.node_id = 0;
		return;
	}

	const item_t& item = items[reader.item];
	TickType_t now = xTaskGetTickCount();
	if(!reader.requested){
		if(now - reader.time < SDO_PAUSE){
			return;
		}
		reader.time = now;
		if(CO_SDOclient_setup(client, SDO_RX + reader.node_id, SDO_TX + reader.node_id, reader.node_id) == CO_SDO_RT_ok_communicationEnd &&
			CO_SDOclientUploadInitiate(client, item.index, item.subindex, item.type == BLOCK ? SDO_FLASH_TIMEOUT : SDO_TIMEOUT, false) == CO_SDO_RT_ok_communicationEnd)
		{
			reader.requested = true;
		}
	}

	CO_SDO_abortCode_t abort_code = CO_SDO_AB_NONE;
	uint32_t time_us = (now - reader.time) * portTICK_PERIOD_MS * 1000;
	reader.time = now;
	CO_SDO_return_t res = reader.requested ? CO_SDOclientUpload(client, time_us, false, &abort_code, NULL, NULL, NULL) : CO_SDO_RT_wrongArguments;
	if(res > 0){ // In progress
		return;
	}
	reader.requested = false;

	uint8_t data[CO_CONFIG_SDO_CLI_BUFFER_SIZE];
	size_t len = res == CO_SDO_RT_ok_communicationEnd ? CO_SDOclientUploadBufRead(client, data, sizeof(data)) : 0;
	if(len > 0){
		reader.fails = 0;
		save(battery->info, item, data, len);
		next_item(battery->info, true);
	}else if(res == CO_SDO_RT_endedWithServerAbort){ // There is no such object
		P_LOGD(logTag, "0x%04X:%02X abort 0x%08" PRIX32, item.index, item.subindex, (uint32_t)abort_code);
		reader.fails = 0;
		next_item(battery->info, false);
	}else if(++reader.attempt >= SDO_ATTEMPTS){
		P_LOGE(logTag, "Battery %u, fail read 0x%04X:%02X", reader.node_id, item.index, item.subindex);
		reader.fails++;
		next_item(battery->info, false);
	}
}

/*!****************************************************************************
 * @brief
 */
void BatteryInfo::get_block(block_t number, char* str, size_t size) const{
	const auto& block = blocks[number];
	size_t len = block.len;
	while(len > 0 && (block.data[len - 1] == 0x00 || block.data[len - 1] == 0xFF)){
		len--;
	}
	if(len == 0){
		snprintf(str, size, "--");
		return;
	}

	bool printable = true;
	for(size_t i = 0; i < len; i++){
		printable = printable && block.data[i] >= 0x20 && block.data[i] < 0x7F;
	}
	if(printable){
		snprintf(str, size, "%.*s", (int)len, (const char*)block.data);
	}else{
		str[0] = 0;
		for(size_t i = 0; i < block.len && i * 2 + 2 < size; i++){
			snprintf(&str[i * 2], size - i * 2, "%02X", block.data[i]);
		}
	}
}

void BatteryInfo::get_value(value_t number, uint8_t power, const char* unit, char* str, size_t size) const{
	if(!is_valid(number)){
		snprintf(str, size, "--");
		return;
	}
	int32_t value = values[number];
	if(power == 0){
		snprintf(str, size, "%" PRIi32 "%s", value, unit);
	}else{
		int32_t div = 1;
		for(uint8_t i = 0; i < power; i++){
			div *= 10;
		}
		snprintf(str, size, "%s%" PRIi32 ".%0*" PRIi32 "%s", value < 0 ? "-" : "", labs(value / div), power, labs(value % div), unit);
	}
}

void BatteryInfo::get_date(value_t number, char* str, size_t size) const{
	time_t time = (uint32_t)values[number];
	struct tm tm;
	if(!is_valid(number) || time == 0 || gmtime_r(&time, &tm) == NULL || strftime(str, size, "%d.%m.%Y", &tm) == 0){
		snprintf(str, size, "--");
	}
}

/******************************** END OF FILE ********************************/
