/*
 * CAN module object for STM32F4 bxCAN on top of hal/can.h.
 *
 * @file        CO_driver.c
 * @ingroup     CO_driver
 * @author      Hamed Jafarzadeh 	2022
 * 				Tilen Marjerle		2021
 * 				Janez Paternoster	2020
 * @copyright   2004 - 2020 Janez Paternoster
 *
 * This file is part of CANopenNode, an opensource CANopen Stack.
 * Project home page is <https://github.com/CANopenNode/CANopenNode>.
 * For more information on CANopen see <http://www.can-cia.org/>.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * Implementation Author:               Tilen Majerle <tilen@majerle.eu>
 * Modified for the BMZ panel: STM32 HAL replaced by hal/can.h, FDCAN support removed.
 */
#include <string.h>
#include <hal/can.h>
#include "301/CO_driver.h"
#include "CO_app.h"

/* CAN masks for identifiers */
#define CANID_MASK 0x07FF /*!< CAN standard ID mask */
#define FLAG_RTR   0x8000 /*!< RTR flag, part of identifier */

/* The only bitrate supported by hal/can.c, kbit/s */
#define CAN_BITRATE 500

/* Polling limit for entering/leaving the initialization mode. Entering waits for the end of the current frame,
 * leaving waits for 11 recessive bits, both take less than 0.3 ms at 500 kbit/s */
#define CAN_MODE_TMO 100000

/* Error counter limits, CiA 301 / ISO 11898-1 */
#define CAN_ERR_CNT_WARNING 96U
#define CAN_ERR_CNT_PASSIVE 128U

/* Only one CANopen instance is used. NULL when the driver is not attached to the CAN peripheral */
static CO_CANmodule_t* volatile CANModule_local = NULL;

/* Application subscriptions, see CO_CANrxSubscribe() */
static CO_CANrx_t subscriptions[CO_CANRX_SUBSCRIBE_MAX];
static uint16_t subscriptions_count;

static can_type*
prv_get_can(void* CANptr) {
    return (CANptr != NULL) ? ((CANopenNodeSTM32*)CANptr)->CANHandle : NULL;
}

/**
 * \brief           Enter or leave the bxCAN initialization mode. The controller is off the bus while in it
 * \return          true if the controller confirmed the requested mode
 */
static bool
prv_set_init_mode(can_type* canx, bool enable) {
    const uint32_t expected = enable ? CAN_MSR_INAK : 0U;

    if (enable) {
        canx->pCan->MCR |= CAN_MCR_INRQ;
    } else {
        canx->pCan->MCR &= ~CAN_MCR_INRQ;
    }
    for (uint32_t tmo = CAN_MODE_TMO; tmo > 0U; tmo--) {
        if ((canx->pCan->MSR & CAN_MSR_INAK) == expected) {
            return true;
        }
    }
    return false;
}

/**
 * \brief           Put message to a free transmit mailbox
 * \note            This function must be called with atomic access
 * \return          true on success, false if all mailboxes are busy
 */
static bool
prv_send_can_message(CO_CANmodule_t* CANmodule, const CO_CANtx_t* buffer) {
    /* can_tx() reads the data as two 32-bit words, buffer->data is not aligned */
    uint32_t data[2];
    const canTxHeader_type header = {
        .StdId = buffer->ident & CANID_MASK,
        .rtr = (buffer->ident & FLAG_RTR) != 0U,
        .dataLength = buffer->DLC,
    };

    memcpy(data, buffer->data, sizeof(data));
    return can_tx(prv_get_can(CANmodule->CANptr), &header, data, NULL);
}

/**
 * \brief           Find the receive buffer for the message and call its callback
 * \return          true if the buffer was found
 */
static bool
prv_dispatch(const CO_CANrx_t* buffer, uint16_t count, CO_CANrxMsg_t* msg) {
    for (; count > 0U; count--, buffer++) {
        if (((msg->ident ^ buffer->ident) & buffer->mask) == 0U) {
            if (buffer->CANrx_callback != NULL) {
                buffer->CANrx_callback(buffer->object, msg);
            }
            return true;
        }
    }
    return false;
}

/******************************************************************************/
/* Hooks for hal/can.c, called from the CAN interrupts                        */
/******************************************************************************/

static void
prv_rx_hook(can_type* canx, uint32_t id, uint8_t fifoNumber, uint8_t data[8]) {
    CO_CANmodule_t* CANmodule = CANModule_local;
    (void)fifoNumber;

    /* CANopen uses only the standard identifiers */
    if (CANmodule == NULL || !CANmodule->CANnormal || canx->rxExtendetIdentifier) {
        return;
    }

    CO_CANrxMsg_t rcvMsg;
    rcvMsg.ident = (id & CANID_MASK) | (canx->rxRtr ? FLAG_RTR : 0U);
    rcvMsg.dlc = (canx->rxDataLength > 8U) ? 8U : canx->rxDataLength;
    memcpy(rcvMsg.data, data, sizeof(rcvMsg.data));

    /* Hardware filters are not used, match the identifier with all buffers */
    if (!prv_dispatch(CANmodule->rxArray, CANmodule->rxSize, &rcvMsg)) {
        (void)prv_dispatch(subscriptions, subscriptions_count, &rcvMsg);
    }
}

static void
prv_tx_hook(can_type* canx) {
    CO_CANmodule_t* CANmodule = CANModule_local;
    (void)canx;

    if (CANmodule == NULL) {
        return;
    }

    CANmodule->firstCANtxMessage = false; /* First CAN message (bootup) was sent successfully */
    CANmodule->bufferInhibitFlag = false; /* Clear flag from previous message */

    /* Send the waiting messages while there is a free mailbox */
    CO_LOCK_CAN_SEND(CANmodule);
    CO_CANtx_t* buffer = CANmodule->txArray;
    for (uint16_t i = CANmodule->txSize; i > 0U && CANmodule->CANtxCount > 0U; i--, buffer++) {
        if (buffer->bufferFull) {
            if (!prv_send_can_message(CANmodule, buffer)) {
                break;
            }
            buffer->bufferFull = false;
            CANmodule->CANtxCount--;
            CANmodule->bufferInhibitFlag = buffer->syncFlag;
        }
    }
    CO_UNLOCK_CAN_SEND(CANmodule);
}

/******************************************************************************/
/* CANopenNode specific implementation functions                              */
/******************************************************************************/

bool
CO_CANrxSubscribe(uint16_t ident, uint16_t mask, void* object, void (*callback)(void* object, void* message)) {
    if (callback == NULL || subscriptions_count >= CO_CANRX_SUBSCRIBE_MAX) {
        return false;
    }

    CO_CANrx_t* buffer = &subscriptions[subscriptions_count];
    buffer->ident = ident & CANID_MASK;
    buffer->mask = (mask & CANID_MASK) | FLAG_RTR;
    buffer->object = object;
    buffer->CANrx_callback = callback;
    subscriptions_count++;

    return true;
}

/******************************************************************************/
bool
CO_CANsendRaw(uint16_t ident, uint8_t dataLength, const uint8_t data[8]) {
    CO_CANmodule_t* CANmodule = CANModule_local;

    if (CANmodule == NULL || !CANmodule->CANnormal || dataLength > 8U) {
        return false;
    }

    CO_CANtx_t buffer = {.ident = ident & CANID_MASK, .DLC = dataLength};
    memcpy(buffer.data, data, sizeof(buffer.data));

    bool res;
    CO_LOCK_CAN_SEND(CANmodule);
    res = prv_send_can_message(CANmodule, &buffer);
    CO_UNLOCK_CAN_SEND(CANmodule);

    return res;
}

/******************************************************************************/
void
CO_CANsetConfigurationMode(void* CANptr) {
    can_type* canx = prv_get_can(CANptr);

    /* pCan is NULL until the first can_init() */
    if (canx != NULL && canx->pCan != NULL) {
        (void)prv_set_init_mode(canx, true);
    }
}

/******************************************************************************/
void
CO_CANsetNormalMode(CO_CANmodule_t* CANmodule) {
    if (CANmodule != NULL) {
        can_type* canx = prv_get_can(CANmodule->CANptr);

        if (canx != NULL && canx->pCan != NULL) {
            /* If the bus is occupied for too long, the controller will join it later without our help */
            (void)prv_set_init_mode(canx, false);
            CANmodule->CANnormal = true;
        }
    }
}

/******************************************************************************/
CO_ReturnError_t
CO_CANmodule_init(CO_CANmodule_t* CANmodule, void* CANptr, CO_CANrx_t rxArray[], uint16_t rxSize, CO_CANtx_t txArray[],
                  uint16_t txSize, uint16_t CANbitRate) {
    can_type* canx = prv_get_can(CANptr);

    /* verify arguments */
    if (CANmodule == NULL || rxArray == NULL || txArray == NULL || canx == NULL) {
        return CO_ERROR_ILLEGAL_ARGUMENT;
    }
    if (CANbitRate != CAN_BITRATE) {
        return CO_ERROR_ILLEGAL_BAUDRATE;
    }

    /* Configure object variables */
    CANmodule->CANptr = CANptr;
    CANmodule->rxArray = rxArray;
    CANmodule->rxSize = rxSize;
    CANmodule->txArray = txArray;
    CANmodule->txSize = txSize;
    CANmodule->CANerrorStatus = 0;
    CANmodule->CANnormal = false;
    CANmodule->useCANrxFilters = false; /* Do not use HW filters */
    CANmodule->bufferInhibitFlag = false;
    CANmodule->firstCANtxMessage = true;
    CANmodule->CANtxCount = 0U;
    CANmodule->errOld = 0U;

    for (uint16_t i = 0U; i < rxSize; i++) {
        rxArray[i].ident = 0U;
        rxArray[i].mask = 0xFFFFU;
        rxArray[i].object = NULL;
        rxArray[i].CANrx_callback = NULL;
    }
    for (uint16_t i = 0U; i < txSize; i++) {
        txArray[i].bufferFull = false;
    }

    /* can_init() leaves the controller on the bus, return it to the initialization mode until CO_CANsetNormalMode() */
    if (!can_init(canx, CAN_BUS_BR500K, false, false) || !prv_set_init_mode(canx, true)) {
        return CO_ERROR_INVALID_STATE;
    }

    /* can_init() sets NART: a frame is lost if it does not win the arbitration. Enable retransmission, and automatic
     * recovery from bus-off */
    canx->pCan->MCR &= ~CAN_MCR_NART;
    canx->pCan->MCR |= CAN_MCR_ABOM;

    /* With retransmission enabled and no other node on the bus the error interrupt would fire for each attempt.
     * Errors are polled in CO_CANmodule_process() */
    canx->pCan->IER &= ~(CAN_IER_ERRIE | CAN_IER_LECIE);

    /* Accept all, the identifiers are matched in prv_rx_hook() */
    const canFilterDescriptor_type filter_pass_all = {0};
    if (!can_filterinit(canx, &filter_pass_all, 0, 0)) {
        return CO_ERROR_INVALID_STATE;
    }

    /* Attach to the interrupts */
    CANModule_local = CANmodule;
    can_setCallback(canx, prv_tx_hook, prv_rx_hook, NULL);

    return CO_ERROR_NO;
}

/******************************************************************************/
void
CO_CANmodule_disable(CO_CANmodule_t* CANmodule) {
    if (CANmodule == NULL) {
        return;
    }

    CANmodule->CANnormal = false;

    /* CANmodule may be freed after this call, so detach it from the interrupts */
    if (CANModule_local == CANmodule) {
        can_type* canx = prv_get_can(CANmodule->CANptr);

        (void)prv_set_init_mode(canx, true);
        can_setCallback(canx, NULL, NULL, NULL);
        CANModule_local = NULL;
    }
}

/******************************************************************************/
CO_ReturnError_t
CO_CANrxBufferInit(CO_CANmodule_t* CANmodule, uint16_t index, uint16_t ident, uint16_t mask, bool_t rtr, void* object,
                   void (*CANrx_callback)(void* object, void* message)) {
    if (CANmodule == NULL || object == NULL || CANrx_callback == NULL || index >= CANmodule->rxSize) {
        return CO_ERROR_ILLEGAL_ARGUMENT;
    }

    CO_CANrx_t* buffer = &CANmodule->rxArray[index];

    /* The SDO client is reconfigured while the bus is running, do not let the interrupt see a half-written buffer */
    CO_LOCK_CAN_SEND(CANmodule);
    buffer->object = object;
    buffer->CANrx_callback = CANrx_callback;
    buffer->ident = (ident & CANID_MASK) | (rtr ? FLAG_RTR : 0x00);
    buffer->mask = (mask & CANID_MASK) | FLAG_RTR;
    CO_UNLOCK_CAN_SEND(CANmodule);

    return CO_ERROR_NO;
}

/******************************************************************************/
CO_CANtx_t*
CO_CANtxBufferInit(CO_CANmodule_t* CANmodule, uint16_t index, uint16_t ident, bool_t rtr, uint8_t noOfBytes,
                   bool_t syncFlag) {
    if (CANmodule == NULL || index >= CANmodule->txSize) {
        return NULL;
    }

    CO_CANtx_t* buffer = &CANmodule->txArray[index];

    CO_LOCK_CAN_SEND(CANmodule);
    /* The message may still wait for a mailbox if the buffer is reconfigured while the bus is running */
    if (buffer->bufferFull) {
        buffer->bufferFull = false;
        CANmodule->CANtxCount--;
    }
    buffer->ident = ((uint32_t)ident & CANID_MASK) | ((uint32_t)(rtr ? FLAG_RTR : 0x00));
    buffer->DLC = noOfBytes;
    buffer->syncFlag = syncFlag;
    CO_UNLOCK_CAN_SEND(CANmodule);

    return buffer;
}

/******************************************************************************/
CO_ReturnError_t
CO_CANsend(CO_CANmodule_t* CANmodule, CO_CANtx_t* buffer) {
    CO_ReturnError_t err = CO_ERROR_NO;

    CO_LOCK_CAN_SEND(CANmodule);
    if (buffer->bufferFull) {
        /* The previous message was not sent yet, it is replaced by the new one */
        if (!CANmodule->firstCANtxMessage) {
            /* don't set error, if bootup message is still on buffers */
            CANmodule->CANerrorStatus |= CO_CAN_ERRTX_OVERFLOW;
        }
        err = CO_ERROR_TX_OVERFLOW;
    } else if (prv_send_can_message(CANmodule, buffer)) {
        CANmodule->bufferInhibitFlag = buffer->syncFlag;
    } else {
        /* All mailboxes are busy, the message will be sent from prv_tx_hook() */
        buffer->bufferFull = true;
        CANmodule->CANtxCount++;
    }
    CO_UNLOCK_CAN_SEND(CANmodule);

    return err;
}

/******************************************************************************/
void
CO_CANclearPendingSyncPDOs(CO_CANmodule_t* CANmodule) {
    bool tpdoDeleted = false;

    CO_LOCK_CAN_SEND(CANmodule);
    /* The message which is already in the mailbox is not aborted */
    if (CANmodule->bufferInhibitFlag) {
        CANmodule->bufferInhibitFlag = false;
        tpdoDeleted = true;
    }
    /* delete pending synchronous TPDOs in TX buffers */
    CO_CANtx_t* buffer = CANmodule->txArray;
    for (uint16_t i = CANmodule->txSize; i > 0U && CANmodule->CANtxCount > 0U; i--, buffer++) {
        if (buffer->bufferFull && buffer->syncFlag) {
            buffer->bufferFull = false;
            CANmodule->CANtxCount--;
            tpdoDeleted = true;
        }
    }
    CO_UNLOCK_CAN_SEND(CANmodule);

    if (tpdoDeleted) {
        CANmodule->CANerrorStatus |= CO_CAN_ERRTX_PDO_LATE;
    } else {
        /* No synchronous TPDO was late in this SYNC window, so clear the (non-latching) PDO late flag */
        CANmodule->CANerrorStatus &= 0xFFFFU ^ CO_CAN_ERRTX_PDO_LATE;
    }
}

/******************************************************************************/
void
CO_CANmodule_process(CO_CANmodule_t* CANmodule) {
    can_type* canx = prv_get_can(CANmodule->CANptr);

    if (canx == NULL || canx->pCan == NULL) {
        return;
    }

    const uint32_t esr = canx->pCan->ESR;
    const uint32_t tx_errors = (esr & CAN_ESR_TEC) >> CAN_ESR_TEC_Pos;
    const uint32_t rx_errors = (esr & CAN_ESR_REC) >> CAN_ESR_REC_Pos;

    /* Clear the flags which are calculated below. RX overflow is not reported: hal/can.c clears FOVR when it releases
     * the FIFO */
    uint16_t status = CANmodule->CANerrorStatus;
    status &= 0xFFFFU
              ^ (CO_CAN_ERRTX_BUS_OFF | CO_CAN_ERRRX_WARNING | CO_CAN_ERRRX_PASSIVE | CO_CAN_ERRTX_WARNING
                 | CO_CAN_ERRTX_PASSIVE);

    if (esr & CAN_ESR_BOFF) {
        /* The controller recovers by itself, see ABOM in CO_CANmodule_init() */
        status |= CO_CAN_ERRTX_BUS_OFF;
    }
    if (rx_errors >= CAN_ERR_CNT_WARNING) {
        status |= CO_CAN_ERRRX_WARNING;
    }
    if (rx_errors >= CAN_ERR_CNT_PASSIVE) {
        status |= CO_CAN_ERRRX_PASSIVE;
    }
    if (tx_errors >= CAN_ERR_CNT_WARNING) {
        status |= CO_CAN_ERRTX_WARNING;
    }
    if (tx_errors >= CAN_ERR_CNT_PASSIVE) {
        status |= CO_CAN_ERRTX_PASSIVE;
    }

    /* TX overflow is set in CO_CANsend(), clear it when all waiting messages have been sent */
    if (CANmodule->CANtxCount == 0U) {
        status &= 0xFFFFU ^ CO_CAN_ERRTX_OVERFLOW;
    }

    CANmodule->CANerrorStatus = status;
}
