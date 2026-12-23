/*!****************************************************************************
 * @file		can.h
 * @author		d_el
 * @version		V1.0
 * @date		Feb 11, 2020
 * @brief
 * @copyright	Copyright (C) 2017 Storozhenko Roman
 *				All rights reserved
 *				This software may be modified and distributed under the terms
 *				of the BSD license.	 See the LICENSE file for details
 */

#ifndef can_H
#define can_H

#ifdef __cplusplus
extern "C" {
#endif

/*!****************************************************************************
 * Include
 */
#include <stdbool.h>
#include <stdint.h>
#include <stm32f4xx.h>

/*!****************************************************************************
 * Define
 */
#define		CAN1_USE					(1)
#define		CAN1_InterruptPrior			(15)
#define		CAN1_PINAFTX				(9)
#define		CAN1_PINAFRX				(9)

/*!****************************************************************************
 * Enumeration
 */
typedef enum{
	canXFree,
	canXRun,
	canXSuccess,
	canXErr
}canXState_type;

typedef enum{
	canNo,
	canStuff,
	canForm,
	canAcknowledgment,
	canBitrecessive,
	canBitdominant,
	canCRCerror,
	canSetbysoftware
}canError_type;

typedef enum{
	CAN_BUS_BR500K
}canbaud_type;

/*!****************************************************************************
 * Typedef
 */
typedef struct {
	uint32_t StdId;
	uint32_t ExtId;
	bool extendetIdentifier;
	bool rtr;				// Data frame - false, Remote frame - true
	uint32_t dataLength;	// Length of the frame
	bool TransmitGlobalTime;
}canTxHeader_type;

typedef struct {
	uint16_t idHigh;
	uint16_t idLow;
	uint16_t maskIdHigh;
	uint16_t maskIdLow;
}canFilterDescriptor_type;

typedef struct {
	uint32_t BRP		:10;
	uint32_t			:6;
	uint32_t TS1		:4;
	uint32_t TS2		:3;
	uint32_t			:1;
	uint32_t SJW		:2;
	uint32_t			:6;
}cantiming_type;

typedef struct canStruct{
	CAN_TypeDef				*pCan;
	void (*txHoock)(struct canStruct *canx);
	void (*rxHoock)(struct canStruct *canx, uint32_t id, uint8_t fifoNumber, uint8_t data[8]);
	void (*errorHoock)(struct canStruct *canx, canError_type error);
	uint32_t				frequency;
	canXState_type			xState		:8;
	uint16_t				txCnt;
	uint16_t				rxCnt;
	// Header of the received frame, valid only inside rxHoock
	uint8_t					rxDataLength;
	bool					rxRtr;
	bool					rxExtendetIdentifier;
}can_type;

typedef void (*canCallback_type)(can_type *canx);
typedef void (*canRxCallback_type)(can_type *canx, uint32_t id, uint8_t fifoNumber, uint8_t data[8]);
typedef void (*canErrorCallback_type)(can_type *canx, canError_type error);

/*!****************************************************************************
 * Exported variables
 */
extern can_type *can1;

/*!****************************************************************************
 * Macro functions
 */

/*!****************************************************************************
 * Function declaration
 */
bool can_init(can_type *canx, canbaud_type baudRate, bool loopback, bool silent);
bool can_filterinit(can_type *canx, const canFilterDescriptor_type *desc, uint8_t filterNuber, uint8_t numberFifo);
bool can_tx(can_type *canx, const canTxHeader_type *header, const void *data, uint8_t *txMailbox);
void can_setCallback(can_type *canx, canCallback_type txHoock, canRxCallback_type rxHoock, canErrorCallback_type errorHoock);

#ifdef __cplusplus
}
#endif

#endif //can_H
/***************** Copyright (C) Storozhenko Roman ******* END OF FILE *******/
