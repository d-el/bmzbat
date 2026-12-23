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
#include "regulatorConnTSK.h"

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

/*!****************************************************************************
 * @brief	Convert BMS flags to Pylontech system alarm info (CID2 0x62)
 *			Level 1 is a warning, level 2 and critical are protections.
 *			Deye reads it, but does not show in the column Fault of the page Li-BMS
 * @param	status alarm status 1, 2, protection status 1, 2
 */
static void get_alarm_info(const Battery& bat, uint8_t status[4]){
	auto flag = [&bat](uint32_t mask, uint8_t bit) -> uint8_t{
		return (bat.prot_word & mask) ? 1 << bit : 0;
	};

	// Alarm status 1
	status[0] = flag(Battery::PROT_OVP_L1, 5) // Cell high voltage
		| flag(Battery::PROT_UVP_L1, 4) // Cell low voltage
		| flag(Battery::PROT_CHG_OTP_L1 | Battery::PROT_DSG_OTP_L1, 3) // Cell high temperature
		| flag(Battery::PROT_CHG_UTP_L1 | Battery::PROT_DSG_UTP_L1, 2) // Cell low temperature
		| flag(Battery::PROT_CELL_IMBAL, 0); // Cell voltage consistency
	// Alarm status 2
	status[1] = flag(Battery::PROT_TEMP_DELTA_L1 | Battery::PROT_TEMP_DELTA_L2, 7) // Cell temperature consistency
		| flag(Battery::PROT_COC_L1, 6) // Charge over current
		| flag(Battery::PROT_DOC_L1, 5); // Discharge over current
	// Protection status 1
	status[2] = flag(Battery::PROT_PACK_OVP, 7) // Module over voltage
		| flag(Battery::PROT_PACK_UVP, 6) // Module under voltage
		| flag(Battery::PROT_OVP_L2 | Battery::PROT_OVP_CRIT, 5) // Cell over voltage
		| flag(Battery::PROT_UVP_L2 | Battery::PROT_UVP_DEEP, 4) // Cell under voltage
		| flag(Battery::PROT_CHG_OTP_L2 | Battery::PROT_DSG_OTP_L2 | Battery::PROT_CHG_OTP_CRIT | Battery::PROT_DSG_OTP_CRIT, 3) // Cell over temperature
		| flag(Battery::PROT_CHG_UTP_L2 | Battery::PROT_DSG_UTP_L2, 2); // Cell under temperature
	// Protection status 2
	status[3] = flag(Battery::PROT_COC_L2 | Battery::PROT_CHG_SHORT, 6) // Charge over current
		| flag(Battery::PROT_DOC_L2 | Battery::PROT_DSC_SHORT, 5) // Discharge over current
		| flag(Battery::PROT_HVIL, 3) // System fault
		| (bat.crit_byte ? 1 << 3 : 0);

	// BMS reports alarm, but there is no suitable flag (only afe_word is set, the meaning of its bits is unknown)
	if(bat.alarm && !(status[0] | status[1] | status[2] | status[3])){
		status[3] = 1 << 3; // System fault
	}
}

/*!****************************************************************************
 * @brief	Check if the battery is able to be charged and discharged. Level 1 warnings do not disable anything
 */
static void get_enable(const Battery& bat, bool& charge, bool& discharge){
	const uint32_t chargeStop = Battery::PROT_OVP_L2 | Battery::PROT_OVP_CRIT | Battery::PROT_PACK_OVP
		| Battery::PROT_CHG_OTP_L2 | Battery::PROT_CHG_OTP_CRIT | Battery::PROT_CHG_UTP_L2
		| Battery::PROT_COC_L2 | Battery::PROT_CHG_SHORT;
	const uint32_t dischargeStop = Battery::PROT_UVP_L2 | Battery::PROT_UVP_DEEP | Battery::PROT_PACK_UVP
		| Battery::PROT_DSG_OTP_L2 | Battery::PROT_DSG_OTP_CRIT | Battery::PROT_DSG_UTP_L2
		| Battery::PROT_DOC_L2 | Battery::PROT_DSC_SHORT;

	// The last one is an alarm caused only by afe_word, the meaning of its bits is unknown
	bool fault = (bat.prot_word & Battery::PROT_HVIL) || bat.crit_byte || (bat.alarm && bat.prot_word == 0);
	charge = !fault && !(bat.prot_word & chargeStop);
	discharge = !fault && !(bat.prot_word & dischargeStop);
}

void pylontechTSK(void* pPrm){
	(void)pPrm;
	serial_connect(9600);
	uint8_t bff[256] = {};
	PylonParser::Frame request;

	while(1){
		ssize_t length = serial_recv(bff, sizeof(bff), 1000/*timeout*/);

		// There is no capacity in the requests 0x61..0x63, it is written to the inverter by Modbus
		reg_setBatteryCapacity(Battery::get_capacity());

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
						get_alarm_info(*bat, status);
						if(PylonParser::build62Response(databff, request.version, request.address, status)){
							serial_send(databff.data, databff.len);
						}
						break;
					}

					case 0x63:{
						P_LOGD(logTag, "case 0x63, addr %u", request.address);
						bool charge, discharge;
						get_enable(*bat, charge, discharge);
						if(PylonParser::build63Response(databff, request.version, request.address, 54400, 48000, bat->rated_current, bat->rated_current, charge, discharge)){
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
