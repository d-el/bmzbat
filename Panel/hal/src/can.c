/*!****************************************************************************
 * @file		can.c
 * @author		d_el
 * @version		V1.0
 * @date		Feb 11, 2020
 * @brief
 * @copyright	Copyright (C) 2017 Storozhenko Roman
 *				All rights reserved
 *				This software may be modified and distributed under the terms
 *				of the BSD license.	 See the LICENSE file for details
 */

/*!****************************************************************************
 * Include
 */
#include <stddef.h>
#include "can.h"
#include "board.h"
#include "gpio.h"

#define CAN_INIT_MODE_TMO 10000

/*!****************************************************************************
 * can1 memory
 */
#if (CAN1_USE > 0)
can_type can1Sct;
can_type *can1 = &can1Sct;
#endif //CAN1_USE

/*!****************************************************************************
 * can2 memory
 */
#if (CAN2_USE > 0)
can_type can2Sct;
can_type *can2 = &can2Sct;
#endif //CAN2_USE

/*!*****************************************************************************
 * APB1 = 36 MHz
 */
static const cantiming_type baud_rate_settings[] = {
	[CAN_BUS_BR500K] = {.BRP = 5, .TS1 = 10, .TS2 = 1, .SJW = 0},
};

/*!****************************************************************************
 * @brief
 */
bool can_init(can_type *canx, canbaud_type baudRate, bool loopback, bool silent){
	#if (CAN1_USE > 0)
	if(canx == can1){
		canx->pCan = CAN1;
		canx->frequency = APB1_FREQ;

		/************************************************
		 * IO
		 */
		//RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;
		//AFIO->MAPR &= ~AFIO_MAPR_CAN_REMAP;
		//AFIO->MAPR |= AFIO_MAPR_CAN_REMAP_1; // CAN_RX mapped to PB8, CAN_TX mapped to PB9

		gppin_init(GPIOD, 1, alternateFunctionPushPull, pullDisable, 0, CAN1_PINAFTX, speed2MHz); // CAN1_TX
		gppin_init(GPIOD, 0, alternateFunctionPushPull, pullUp, 0, CAN1_PINAFRX, speed2MHz); // CAN1_RX

		/************************************************
		 * CAN clock
		 */
		RCC->APB1ENR |= RCC_APB1ENR_CAN1EN;
		RCC->APB1RSTR |= RCC_APB1RSTR_CAN1RST;
		RCC->APB1RSTR &= ~RCC_APB1RSTR_CAN1RST;

		/************************************************
		 * NVIC
		 */
		NVIC_EnableIRQ(CAN1_TX_IRQn);
		NVIC_SetPriority(CAN1_TX_IRQn, CAN1_InterruptPrior);

		NVIC_EnableIRQ(CAN1_RX0_IRQn);
		NVIC_SetPriority(CAN1_RX0_IRQn, CAN1_InterruptPrior);

		NVIC_EnableIRQ(CAN1_RX1_IRQn);
		NVIC_SetPriority(CAN1_RX1_IRQn, CAN1_InterruptPrior);

		NVIC_EnableIRQ(CAN1_SCE_IRQn);
		NVIC_SetPriority(CAN1_SCE_IRQn, CAN1_InterruptPrior);
	}
	#endif

	/************************************************
	 * CAN
	 */
	uint32_t tmo;

	CAN1->MCR &= ~CAN_MCR_SLEEP;	// Exit from sleep mode
	CAN1->MCR |= CAN_MCR_INRQ;		// Initialization request

	// Wait init state
	tmo = CAN_INIT_MODE_TMO;
	while(tmo-- && (canx->pCan->MSR & CAN_MSR_INAK) != CAN_MSR_INAK);
	if((canx->pCan->MSR & CAN_MSR_INAK) != CAN_MSR_INAK){
		return false;
	}

	/* CAN working during debug */
	canx->pCan->MCR |= CAN_MCR_DBF;
	/* Disable the time triggered communication mode */
	canx->pCan->MCR &= ~CAN_MCR_TTCM;
	/* Disable the automatic bus-off management */
	canx->pCan->MCR &= ~CAN_MCR_ABOM;
	/* Disable the automatic wake-up mode */
	canx->pCan->MCR &= ~CAN_MCR_AWUM;
	/* Disable the no automatic retransmission */
	canx->pCan->MCR |=  CAN_MCR_NART;
	/* Disable the receive FIFO locked mode */
	canx->pCan->MCR &= ~CAN_MCR_RFLM;
	/* Set the transmit FIFO priority */
	canx->pCan->MCR &= ~CAN_MCR_TXFP;

	canx->pCan->BTR = *(uint32_t*)&baud_rate_settings[baudRate];
	canx->pCan->BTR &= ~(CAN_BTR_SILM | CAN_BTR_LBKM);
	canx->pCan->BTR |= silent << CAN_BTR_SILM_Pos;
	canx->pCan->BTR |= loopback << CAN_BTR_LBKM_Pos;

	canx->pCan->MCR &= ~CAN_MCR_INRQ;
	tmo = CAN_INIT_MODE_TMO;
	while(tmo-- && (canx->pCan->MSR & CAN_MSR_INAK) == CAN_MSR_INAK);
	if((canx->pCan->MSR & CAN_MSR_INAK) == CAN_MSR_INAK){
		return false;
	}

	canx->pCan->IER = CAN_IER_TMEIE		// Transmit Mailbox Empty Interrupt Enable
						| CAN_IER_ERRIE // Error Interrupt Enable
	//					| CAN_IER_FOVIE1	// FIFO overrun interrupt enable
	//					| CAN_IER_FFIE1		// FIFO full interrupt enable
	//					| CAN_IER_FMPIE1	// FIFO message pending interrupt enable
	//					| CAN_IER_FOVIE0	// FIFO overrun interrupt enable
	//					| CAN_IER_FFIE0		// FIFO full interrupt enable
						| CAN_IER_LECIE
						| CAN_IER_FMPIE0;	// FIFO message pending interrupt enable

	return true;
}

bool can_filterinit(can_type *canx, const canFilterDescriptor_type *desc, uint8_t filterNuber, uint8_t numberFifo){
	if(filterNuber > 27){
		return false;
	}

	// Initialization mode for the filter
	canx->pCan->FMR |= CAN_FMR_FINIT;
	canx->pCan->FMR &= ~CAN_FMR_CAN2SB; //Select the start filter number of CAN2 slave instance...

	// Filter Deactivation
	canx->pCan->FA1R &= ~(1 << filterNuber);

	canx->pCan->FS1R |= 1 << filterNuber;

	// 32-bit identifier or First 32-bit identifier
	canx->pCan->sFilterRegister[filterNuber].FR1 = desc->idHigh << 16 | desc->idLow;

	// 32-bit mask or Second 32-bit identifier
	canx->pCan->sFilterRegister[filterNuber].FR2 = desc->maskIdHigh << 16 | desc->maskIdLow;

	canx->pCan->FM1R &= ~(1 << filterNuber); //Id/Mask mode for the filter

	if(numberFifo == 0){
		CLEAR_BIT(canx->pCan->FFA1R, 1 << filterNuber); //FIFO 0 assignation for the filter
	}else{
		SET_BIT(canx->pCan->FFA1R, 1 << filterNuber); //FIFO 1 assignation for the filter
	}

	SET_BIT(canx->pCan->FA1R, 1 << filterNuber); //Filter activation

	CLEAR_BIT(canx->pCan->FMR, CAN_FMR_FINIT); //Leave the initialisation mode for the filter

	return true;
}

bool can_tx(can_type *canx, const canTxHeader_type *header, const void *data, uint8_t *txMailbox){
	uint32_t tsr = canx->pCan->TSR;
	// Check that all the Tx mailboxes are not full
	if(((tsr & CAN_TSR_TME0) != 0x0) || ((tsr & CAN_TSR_TME1) != 0x0) || ((tsr & CAN_TSR_TME2) != 0x0)){
		uint32_t transmitmailbox = (tsr & CAN_TSR_CODE) >> CAN_TSR_CODE_Pos;
		// Store the Tx mailbox
		if(txMailbox != NULL){
			*txMailbox = 0x1 << transmitmailbox;
		}
		// Set up the Id
		if(header->extendetIdentifier){
			canx->pCan->sTxMailBox[transmitmailbox].TIR = header->ExtId << CAN_TI0R_EXID_Pos
															| header->rtr << CAN_TI0R_RTR_Pos;
		}else{
			canx->pCan->sTxMailBox[transmitmailbox].TIR = header->StdId << CAN_TI0R_STID_Pos
															| header->rtr << CAN_TI0R_RTR_Pos;
		}

		// Set up the DLC
		canx->pCan->sTxMailBox[transmitmailbox].TDTR = header->dataLength;

		// Set up the Transmit Global Time mode
		if(header->TransmitGlobalTime){
			canx->pCan->sTxMailBox[transmitmailbox].TDTR |= CAN_TDT0R_TGT;
		}else{
			canx->pCan->sTxMailBox[transmitmailbox].TDTR &= ~CAN_TDT0R_TGT;
		}

		// Set up the data field
		canx->pCan->sTxMailBox[transmitmailbox].TDHR = *(uint32_t*)((uint8_t*)data + 4);
		canx->pCan->sTxMailBox[transmitmailbox].TDLR = *(uint32_t*)((uint8_t*)data + 0);

		// Request transmission
		canx->pCan->sTxMailBox[transmitmailbox].TIR |= CAN_TI0R_TXRQ;
		return true;
	}
	else{
		return false;
	}
}

void can_setCallback(can_type *canx, canCallback_type txHoock, canRxCallback_type rxHoock, canErrorCallback_type errorHoock){
	canx->txHoock = txHoock;
	canx->rxHoock = rxHoock;
	canx->errorHoock = errorHoock;
}

void CAN1_TX_IRQHandler(void){
	uint32_t tsr = can1->pCan->TSR;

	if(tsr & (CAN_TSR_RQCP0 | CAN_TSR_RQCP1 | CAN_TSR_RQCP2)){
		can1->pCan->TSR = CAN_TSR_RQCP0 | CAN_TSR_RQCP1|CAN_TSR_RQCP2;
		//if(tsr & CAN_TSR_TXOK0){
		can1->txCnt++;
		if(can1->txHoock){
			can1->txHoock(can1);
		}
		//}
	}
}

void can_rxIrqHandler(can_type *canx, uint8_t fifoNumber){
	uint32_t msr = canx->pCan->MSR;
	volatile uint32_t *rfr;

	if(fifoNumber == 0){
		rfr = &canx->pCan->RF0R;
	}else{
		rfr = &canx->pCan->RF1R;
	}

	if(*rfr & CAN_RF0R_FULL0){
		*rfr |= CAN_RF0R_FULL0;
	}

	if(*rfr & CAN_RF0R_FMP0){	//Check if message is still pending
		uint32_t filterMatchIndex = (can1->pCan->sFIFOMailBox[0].RDTR & CAN_RDT0R_FMI) >> CAN_RDT0R_FMI_Pos; //read Filter Match Index
		union{
			uint32_t u32[2];
			uint8_t u8[8];
		}data;
		data.u32[0] = can1->pCan->sFIFOMailBox[0].RDLR;
		data.u32[1] = can1->pCan->sFIFOMailBox[0].RDHR;
		uint32_t rir = CAN1->sFIFOMailBox[0].RIR;
		uint32_t can_id;
		if (rir & CAN_RI0R_IDE){ // Extended ID (29 bit)
			can_id = (rir >> 3) & 0x1FFFFFFF;
		}
		else{ // Standard ID (11 bit)
			can_id = (rir >> 21) & 0x7FF;
		}

		canx->rxDataLength = can1->pCan->sFIFOMailBox[0].RDTR & CAN_RDT0R_DLC;
		canx->rxRtr = (rir & CAN_RI0R_RTR) != 0;
		canx->rxExtendetIdentifier = (rir & CAN_RI0R_IDE) != 0;

		*rfr |= CAN_RF0R_RFOM0; // Release FIFO output mailbox
		canx->rxCnt++;
		if(canx->rxHoock){
			canx->rxHoock(canx, can_id, fifoNumber, &data.u8[0]);
		}
	}
}

void CAN1_RX0_IRQHandler(void){
	can_rxIrqHandler(can1, 0);
}

void CAN1_RX1_IRQHandler(void){
	can_rxIrqHandler(can1, 1);
}


void CAN1_SCE_IRQHandler(void){
	canError_type error = (can1->pCan->ESR & CAN_ESR_LEC) >> CAN_ESR_LEC_Pos;
	can1->pCan->ESR &= ~CAN_ESR_LEC;
	if(can1->errorHoock){
		can1->errorHoock(can1, error);
	}
	can1->pCan->MSR &= CAN_MSR_ERRI;
}

/***************** Copyright (C) Storozhenko Roman ******* END OF FILE *******/
