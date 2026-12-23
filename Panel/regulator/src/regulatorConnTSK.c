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
#define BATTERY_CAPACITY_ADDR	0x00CC	// Setting of the inverter, [X Ah]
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
static volatile uint16_t batteryCapacity;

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
	const TickType_t expire = 250;
	cmd->expireTime = xTaskGetTickCount() + pdMS_TO_TICKS(expire);
	P_LOGD(logTag, "expire time %lu", cmd->expireTime);
	xQueueSend(commandQueue, cmd, 0);
	BaseType_t osres = xSemaphoreTake(cmd->semaphore, pdMS_TO_TICKS(expire + 10));
	// Wait for the end of the answer, if it is being given right now. After expireTime there will be no answer
	xSemaphoreTake(regulatorMutex, portMAX_DELAY);
	xSemaphoreGive(regulatorMutex);
	vSemaphoreDelete(cmd->semaphore);
	return osres == pdTRUE && res;
}

bool reg_versionGet(regVersion_t *v){
	*v = regVersion;
	return true;
}

bool reg_serialGet(uint32_t* sn){
	command_t command = { .readAddr = 0x0004, .dst = sn, .readNum = 2 };
	return reg_waitCommand(&command);
}

bool reg_getId(regId_t *data){
	command_t command = { .readAddr = 0x0000, .dst = data, .readNum = sizeof(*data) / sizeof(uint16_t) };
	return reg_waitCommand(&command);
}

bool reg_getDay(regDay_t *data){
	command_t command = { .readAddr = 0x0046, .dst = data, .readNum = sizeof(*data) / sizeof(uint16_t) };
	return reg_waitCommand(&command);
}

bool reg_getPvDay(uint16_t *data){
	command_t command = { .readAddr = 0x006C, .dst = data, .readNum = sizeof(*data) / sizeof(uint16_t) };
	return reg_waitCommand(&command);
}

bool reg_getFaults(regFaults_t *data){
	command_t command = { .readAddr = 0x0065, .dst = data, .readNum = sizeof(*data) / sizeof(uint16_t) };
	return reg_waitCommand(&command);
}

bool reg_getGridVoltage(uint16_t *data){
	command_t command = { .readAddr = 0x0096, .dst = data, .readNum = sizeof(*data) / sizeof(uint16_t) };
	return reg_waitCommand(&command);
}

bool reg_getGridPower(regGridPower_t *data){
	command_t command = { .readAddr = 0x00A9, .dst = data, .readNum = sizeof(*data) / sizeof(uint16_t) };
	return reg_waitCommand(&command);
}

bool reg_getSources(regSources_t *data){
	command_t command = { .readAddr = 0x00B8, .dst = data, .readNum = sizeof(*data) / sizeof(uint16_t) };
	return reg_waitCommand(&command);
}

bool reg_getBms(regBms_t *data){
	command_t command = { .readAddr = 0x0139, .dst = data, .readNum = sizeof(*data) / sizeof(uint16_t) };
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
	static const char* stat[] = {
		"Standby",
		"Selfcheck",
		"Normal",
		"Alarm",
		"Fault",
		"Activating",
		"Unknown"
	};
	const uint16_t unknown = sizeof(stat) / sizeof(stat[0]) - 1;
	uint16_t nstat = regMeas.status;
	if(nstat > unknown){
		nstat = unknown;
	}
	*str = stat[nstat];
	return connected;
}

void reg_setBatteryCapacity(uint16_t capacity){
	batteryCapacity = capacity;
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

static bool isExpired(const command_t *cmd){
	return (int32_t)(cmd->expireTime - xTaskGetTickCount()) <= 0;
}

/*!****************************************************************************
 * @brief	Execute commands from the queue.
 *			Pointers of the command are valid only before expireTime, so they are used
 *			under the mutex after check of the time, and the exchange goes via own buffer
 */
static void processCommands(modbus_t *ctx){
	static uint16_t buf[32];
	const uint16_t bufNum = sizeof(buf) / sizeof(buf[0]);
	command_t command;

	while(xQueueReceive(commandQueue, &command, 0) == pdPASS){
		bool result = command.writeNum <= bufNum && command.readNum <= bufNum;

		xSemaphoreTake(regulatorMutex, portMAX_DELAY);
		bool expired = isExpired(&command);
		if(!expired && result && command.writeNum){
			memcpy(buf, command.src, command.writeNum * sizeof(uint16_t));
		}
		xSemaphoreGive(regulatorMutex);
		if(expired){
			P_LOGD(logTag, "cmd expire %lu", command.expireTime);
			continue;
		}

		if(result && command.writeNum){
			if(command.writeNum == 1){
				result = writeReg(ctx, command.writeAddr, buf[0]);
			}else{
				result = writeRegs(ctx, command.writeAddr, buf, command.writeNum);
			}
		}
		if(result && command.readNum){
			do{
				result = readRegs(ctx, command.readAddr, buf, command.readNum, 1);
			}while(!result && !isExpired(&command));
		}

		xSemaphoreTake(regulatorMutex, portMAX_DELAY);
		if(!isExpired(&command)){
			if(result && command.readNum){
				memcpy(command.dst, buf, command.readNum * sizeof(uint16_t));
			}
			*command.result = result;
			xSemaphoreGive(command.semaphore);
		}
		xSemaphoreGive(regulatorMutex);
	}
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
	{ BATTERY_CAPACITY_ADDR, &localRegMeas.batteryMaxCapacity, 1 },
	{ 0x009A, &localRegMeas.voltage, 1 },
	{ 0x00B2, &localRegMeas.loadPower, 1 },
	{ 0x00D9, &localRegMeas.realTimeTemperature, 1 },
	{ 0x0138, &localRegMeas.batteryChargingVoltage, 1 },
	{ 0x013A, &localRegMeas.batteryChargingCurrentLimit, 1 },
	{ 0x00B7, &localRegMeas.batteryVoltage, 1 },
	{ 0x00BF, &localRegMeas.batteryCurrent, 1 }
};

/*!****************************************************************************
 * @brief	Write the battery capacity to the inverter if its setting is different.
 *			The setting is stored in the inverter, so it is written only after the value was stable for a while
 * @param	current - the setting read from the inverter
 */
static void processBatteryCapacity(modbus_t *ctx, uint16_t current){
	const TickType_t stableTime = pdMS_TO_TICKS(60 * 1000);
	const uint8_t attemptsMax = 3;
	static uint16_t wanted = 0;
	static TickType_t time = 0;
	static uint8_t attempts = 0;

	// Three phase inverters have other registers
	if(regVersion.deviceType != 0x0003 && regVersion.deviceType != 0x0103){
		return;
	}
	uint16_t value = batteryCapacity;
	if(value != wanted){
		wanted = value;
		time = xTaskGetTickCount();
		attempts = 0;
	}
	if(value == 0 || value == current){
		attempts = 0;
		return;
	}
	if(attempts >= attemptsMax || xTaskGetTickCount() - time < stableTime){
		return;
	}
	attempts++;
	time = xTaskGetTickCount();
	P_LOGW(logTag, "battery capacity %" PRIu16 " -> %" PRIu16 " Ah", current, value);
	writeRegs(ctx, BATTERY_CAPACITY_ADDR, &value, 1);
}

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
		bool readResult = true;
		for(uint16_t i = 0; i < sizeof(mbparams)/sizeof(mbparams[0]); i++){
			processCommands(ctx);
			if(readRegs(ctx, mbparams[i].addr, mbparams[i].pread, mbparams[i].number, 3)){
				errorCount = 0;
			}else{
				readResult = false;
				if(errorCount < errorThreshold)
					errorCount++;
			}
		}
		if(readResult){
			processBatteryCapacity(ctx, localRegMeas.batteryMaxCapacity);
		}
		xSemaphoreTake( regulatorMutex, portMAX_DELAY);
		regMeas = localRegMeas;
		// Offset is applied to the copy, localRegMeas keeps the raw value if the read fails
		//regMeas.temp_dc -= 1000;
		regMeas.temp_ac -= 1000;
		xSemaphoreGive(regulatorMutex);

		connected = errorCount < errorThreshold ? true : false;
		vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(100));
	}
}

/******************************** END OF FILE ********************************/
