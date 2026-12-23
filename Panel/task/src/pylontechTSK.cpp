/*!****************************************************************************
 * @file		rtuport.c
 * @author		d_el
 * @version		V1.0
 * @date		Dec 27, 2020
 * @brief
 * @copyright	The MIT License (MIT). Copyright (c) 2020 Storozhenko Roman
 * @brief		connect interface with regulator
 */

/*!****************************************************************************
 * Include
 */
#include <string.h>
#include <unistd.h>
#include <assert.h>
#include <FreeRTOS.h>
#include <task.h>
#include <semphr.h>
#include <hal/uart.h>
#include <plog.h>
#include "bmzTSK.h"
#include "pylontech.h"

/*!****************************************************************************
 * MEMORY
 */
#define SERIAL uart1
static SemaphoreHandle_t uartRxSem;
#define LOG_LOCAL_LEVEL P_LOG_DEBUG
static const char *logTag = "port";

/*!****************************************************************************
 * @brief
 */
ssize_t serial_send(const uint8_t *req, uint16_t req_length){
	P_LOGD(logTag, "TX (%" PRIu16 ")", req_length);
	if(LOG_LOCAL_LEVEL >= P_LOG_DEBUG){
		plog_hexdumpcolumn(req, req_length, 64);
	}
	uart_write(SERIAL, req, req_length);
	return req_length;
}

/*!****************************************************************************
 * @brief
 */
ssize_t serial_recv(uint8_t *rsp, int rsp_length, uint16_t response_timeout){
	if(SERIAL->rxState != uartRxRun){
		uart_read(SERIAL, rsp, rsp_length);
	}
	BaseType_t res = xSemaphoreTake(uartRxSem, pdMS_TO_TICKS(response_timeout/*ms*/));
	if(res == pdTRUE){
		size_t received = rsp_length - uartGetRemainRx(SERIAL);
		P_LOGD(logTag, "RX (%" PRIu16 ")", received);
		if(received == 0){
			return -1; // I/O error
		}
		if(LOG_LOCAL_LEVEL >= P_LOG_DEBUG){
			plog_hexdumpcolumn(rsp, received, 64);
		}
		return received;
	}
	else{
		P_LOGD(logTag, "RX timeout");
		return -2; // Timeout
	}
}

/*!****************************************************************************
 * @brief
 */
static void uartRxHandler(uart_type *puart){
	(void)puart;
	if(SERIAL->rxState == uartRxSuccess){
		BaseType_t xHigherPriorityTaskWoken = pdFALSE;
		xSemaphoreGiveFromISR(uartRxSem, &xHigherPriorityTaskWoken);
		portEND_SWITCHING_ISR(xHigherPriorityTaskWoken);
	}
}

/*!****************************************************************************
 * @brief
 */
int serial_connect(uint32_t baud){
	// Create Semaphore for UART
	uartRxSem = xSemaphoreCreateBinary();
	assert(uartRxSem != NULL);

	uart_init(SERIAL, baud);
	uart_setCallback(SERIAL, NULL, uartRxHandler);
	return 0;
}

void pylontechTSK(void* pPrm){
	(void)pPrm;
	serial_connect(9600);
	uint8_t bff[256] = {};
	PylonParser::Frame request;

	while(1){
		ssize_t length = serial_recv(bff, sizeof(bff), 1000/*timeout*/);

		if(length > 0 && PylonParser::parse(bff, length, request) == PylonParser::Result::OK){
			uint8_t batnum = (request.address & 0xF0) >> 4;
			P_LOGD(logTag, "version %02X, bat number %u", request.version, batnum);
			// Address is bound to the node id, so the other batteries keep their addresses if one is offline
			auto bat = Battery::get_by_node(Battery::NODE_ID_FIRST + batnum);
			if(bat && bat->is_online()){
				PylonParser::DataBff databff = { bff, 0 };
				switch(request.cid2){
					case 0x61:{
						P_LOGD(logTag, "case 0x61, addr %u", request.address);
						if(PylonParser::build61Response(databff, request.version, request.address, bat->voltage, bat->current, bat->soc, bat->temperature_max * 10)){
							serial_send(databff.data, databff.len);
						}
						break;
					}

					case 0x62:{
						P_LOGD(logTag, "case 0x62, addr %u", request.address);
						uint8_t status[4];
						if(PylonParser::build62Response(databff, request.version, request.address, status)){
							serial_send(databff.data, databff.len);
						}
						break;
					}

					case 0x63:{
						P_LOGD(logTag, "case 0x63, addr %u", request.address);
						if(PylonParser::build63Response(databff, request.version, request.address, 54400, 48000, bat->rated_current, bat->rated_current)){
							serial_send(databff.data, databff.len);
						}
						break;
					}

					default:
						P_LOGW(logTag, "request %02X not implemented", request.cid2);
				}
			}
		}
	}
}

/******************************** END OF FILE ********************************/
