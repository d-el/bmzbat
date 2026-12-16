/*!****************************************************************************
 * @file		regulatorTSK.c
 * @author		d_el
 * @version		V2.1
 * @date		27.11.2021
 * @copyright	The MIT License (MIT). Copyright (c) 2025 Storozhenko Roman
 * @brief		connect interface with regulator
 */

/*!****************************************************************************
 * Include
 */
#include <stdbool.h>
#include <string.h>
#include <assert.h>
#include <FreeRTOS.h>
#include <task.h>
#include <queue.h>
#include <semphr.h>
#include <crc.h>
#include <hal/uart.h>
#include <modbus.h>
#include <modbus-private.h> // For TCP bridge
#include <plog.h>
#include "regulatorConnTSK.h"

/*!****************************************************************************
 * MEMORY
 */
#define LOG_LOCAL_LEVEL P_LOG_WARN
static char *logTag = "regulator";

typedef struct{
	bool *result;
	SemaphoreHandle_t semaphore;
	void *src, *dst;
	uint16_t writeAddr, readAddr;
	uint16_t writeNum, readNum;
	TickType_t expireTime;
}command_t;

static SemaphoreHandle_t regulatorMutex;
static SemaphoreHandle_t tcpSem;
static QueueHandle_t commandQueue;
static regVersion_t regVersion;
static regTarget_t regTarget = { .current_set = 100, .mode = reg_limitation };
static regState_t regMeas;
static regState_t localRegMeas;
static uint16_t enabled;
static uint8_t *mobusRequstData;
static uint16_t *mobusRequstLen;
static bool mobusRequstResult;
static bool modbusTunnelEn;
static bool connected = true;
static const uint16_t defaultslave = 1;

static bool reg_waitCommand(command_t* cmd){
	if(!connected || uxQueueSpacesAvailable(commandQueue) == 0){
		return false;
	}
	bool res;
	cmd->result = &res;
	cmd->semaphore = xSemaphoreCreateBinary();
	if(cmd->semaphore == NULL){
		P_LOGD(logTag, "error create semaphore");
		return false;
	}
	const TickType_t expire = 150;
	cmd->expireTime = xTaskGetTickCount() + pdMS_TO_TICKS(expire);
	P_LOGD(logTag, "expire time %lu", cmd->expireTime);
	xQueueSend(commandQueue, cmd, 0);
	BaseType_t osres = xSemaphoreTake(cmd->semaphore, pdMS_TO_TICKS(expire + 10));
	vSemaphoreDelete(cmd->semaphore);
	return cmd->result;
}

bool reg_versionGet(regVersion_t *v){
	*v = regVersion;
	return true;
}

bool reg_serialGet(uint32_t* sn){
	command_t command = { .readAddr = 0x0004, .dst = sn, .readNum = 2 };
	return reg_waitCommand(&command);
}

bool reg_getTarget(regTarget_t *target){
	uint16_t number = sizeof(regTarget_t)/sizeof(uint16_t);
	command_t command = { .readAddr = 0x0100, .dst = target, .readNum = number };
	return reg_waitCommand(&command);
}

bool reg_voltageSet(int32_t uV){
	xSemaphoreTake(regulatorMutex, portMAX_DELAY);
	regTarget.voltage_set = uV;
	xSemaphoreGive(regulatorMutex);
	return connected;
}

bool reg_enableSet(bool state){
	if(state != enabled){
		uint16_t enable = state ? 1 : 0;
		command_t command = { .writeAddr = 0x010B, .src = &enable, .writeNum = 1 };
		if(!reg_waitCommand(&command)){
			return false;
		}
	}
	return true;
}

bool reg_enableGet(bool *state){
	*state = enabled != 0;
	return connected;
}

bool reg_getState(regState_t *state){
	xSemaphoreTake( regulatorMutex, portMAX_DELAY);
	*state = regMeas;
	xSemaphoreGive(regulatorMutex);
	return connected;
}

bool reg_getStateStr(const char** str){
	uint16_t nstat = regMeas.status;
	if(nstat > 5){
		nstat = 5;
	}
	static const char* stat[] = {
		"Standby",
		"Selfcheck",
		"Normal",
		"Alarm",
		"Fault"
	};
	*str = stat[regMeas.status];
	return connected;
}

bool reg_modbusTunnelRequest(uint8_t *req, uint16_t *req_length){
	mobusRequstData = req;
	mobusRequstLen = req_length;
	BaseType_t osres = xSemaphoreTake(tcpSem, 1000);
	if(osres != pdTRUE){
		return false;
	}
	return mobusRequstResult;
}

void reg_modbusTunnelEnable(bool enable){
	modbusTunnelEn = enable;
}

bool reg_getremote(void){
	return modbusTunnelEn;
}

static bool writeReg(modbus_t *ctx, uint16_t addr, uint16_t value){
	uint8_t try = 3;
	while(try--){
		int mbstatus = modbus_write_register(ctx, addr, value);
		if(mbstatus == 1){
			return true;
		}else{
			P_LOGW(logTag, "error write [%" PRIu16 "], %s", addr, modbus_strerror(libmodbuserrno));
		}
	}
	return false;
}

static bool writeRegs(modbus_t *ctx, uint16_t addr, void *src, uint16_t len){
	uint8_t try = 3;
	while(try--){
		int mbstatus = modbus_write_registers(ctx, addr, len, (uint16_t*)src);
		if(mbstatus == len){
			return true;
		}else{
			P_LOGW(logTag, "error write [%" PRIu16 "], %s", addr, modbus_strerror(libmodbuserrno));
		}
	}
	return false;
}

static bool readRegs(modbus_t *ctx, uint16_t addr, void *dst, uint16_t len, uint8_t try){
	while(try--){
		int mbstatus = modbus_read_registers(ctx, addr, len, (void*)dst);
		if(mbstatus == len){
			return true;
		}else{
			P_LOGW(logTag, "error read [%" PRIu16 "], %s", addr, modbus_strerror(libmodbuserrno));
		}
	}
	return false;
}

static bool rawModbusMessage(modbus_t *ctx, uint8_t *req, uint16_t *req_length){
	uint8_t try = 3;
	while(try--){
		req[0] = defaultslave;
		ssize_t msg_length = ctx->backend->send_msg_pre(req, *req_length);
		ssize_t rc = ctx->backend->send(ctx, req, msg_length);
		rc = modbus_receive_confirmation(ctx, req);
		if(rc < 3){
			P_LOGW(logTag, "rawModbusMessage error read");
			return false;
		}
		*req_length = rc - 2;
		return true;
	}
	return false;
}

typedef struct{
	uint16_t addr;
	void* pread;
	uint8_t number;
}mbparam_t;

mbparam_t mbparams[] = {
	{ 0x0010, &localRegMeas.ratedPower, 1 },
	{ 0x003B, &localRegMeas.status, 1 },
	{ 0x005A, &localRegMeas.temp_dc, 2 },
	{ 0x008E, &localRegMeas.batteryMaxCapacity, 1 },
	{ 0x009A, &localRegMeas.voltage, 1 },
	{ 0x00B2, &localRegMeas.loadPower, 1 },
	{ 0x00D9, &localRegMeas.realTimeTemperature, 1 },
	{ 0x0138, &localRegMeas.batteryChargingVoltage, 1 },
	{ 0x013A, &localRegMeas.batteryChargingCurrentLimit, 1 },
	{ 0x00B7, &localRegMeas.dcBusVoltage, 1 },
	{ 0x00BF, &localRegMeas.dcBusCurrent, 1 }
};

/*!****************************************************************************
 * @brief
 */
void regulatorConnTSK(void *pPrm){
	(void)pPrm;

	regulatorMutex = xSemaphoreCreateMutex();
	commandQueue = xQueueCreate(8, sizeof(command_t));
	TickType_t	xLastWakeTime = xTaskGetTickCount();

	tcpSem = xSemaphoreCreateBinary();
	xSemaphoreTake(tcpSem, 0);

	modbus_t *ctx = modbus_new_rtu("USART3", 9600, 'N', 8, 1);
	modbus_set_slave(ctx, defaultslave);
	modbus_set_debug(ctx, FALSE);
	modbus_connect(ctx);

	uint8_t errorCount = 0;
	const uint8_t errorThreshold = 5;

	bool versionReadResult = false;
	while(!versionReadResult){
		vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(100));
		versionReadResult = readRegs(ctx, 0x0000, &regVersion, 8, 16);
	}

//	uint16_t lock = 2;
//	writeRegs(ctx, 20, &lock, 1);
//	uint16_t sevoltage = 1;
//	writeRegs(ctx, 0x008A, &sevoltage, 1);

	while(1){
		xSemaphoreTake(regulatorMutex, portMAX_DELAY);
		regTarget_t lpcalRegTarget = regTarget;
		xSemaphoreGive(regulatorMutex);

		// Read measure
		for(uint16_t i = 0; i < sizeof(mbparams)/sizeof(mbparams[0]); i++){
			if(readRegs(ctx, mbparams[i].addr, mbparams[i].pread, mbparams[i].number, 3)){
				errorCount = 0;
			}else{
				if(errorCount < errorThreshold)
					errorCount++;
			}
		}
		//localRegMeas.temp_dc -= 1000;
		localRegMeas.temp_ac -= 1000;
		xSemaphoreTake( regulatorMutex, portMAX_DELAY);
		regMeas = localRegMeas;
		xSemaphoreGive(regulatorMutex);

		connected = errorCount < errorThreshold ? true : false;
		vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(100));
	}
}

/******************************** END OF FILE ********************************/
