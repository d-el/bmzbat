/*
 * CO_app_STM32.h
 *
 *  Created on: Aug 7, 2022
 *      Author: hamed
 */

#ifndef CANOPENSTM32_CO_APP_STM32_H_
#define CANOPENSTM32_CO_APP_STM32_H_

#include "CANopen.h"
#include <hal/can.h>

/* CANHandle : CAN peripheral from hal/can.h, can1. The driver initializes it, see CO_CANmodule_init().
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t desiredNodeID; /*This is the Node ID that you ask the CANOpen stack to assign to your device, although it
                            * might not always be the final NodeID, after calling canopen_app_init() you should check
                            * ActiveNodeID of CANopenNodeSTM32 structure for assigned Node ID.
                            */
    uint8_t activeNodeID;  /* Assigned Node ID */
    uint16_t baudrate;     /* Bitrate in kbit/s, hal/can.c supports only 500 */

    can_type* CANHandle; /* CAN peripheral used for all CANopen communication */

    uint8_t outStatusLEDGreen; // This will be updated by the stack - Use them for the LED management
    uint8_t outStatusLEDRed;   // This will be updated by the stack - Use them for the LED management
    CO_t* canOpenStack;

} CANopenNodeSTM32;

// In order to use CANOpenSTM32, you'll have it have a canopenNodeSTM32 structure somewhere in your codes, it is usually
// residing in CO_app_STM32.c
extern CANopenNodeSTM32* canopenNodeSTM32;

/* CANopen object, NULL if the stack is not started. It is recreated on communication reset */
extern CO_t* CO;

/* Receive CAN frames which are not processed by the CANopen stack: (identifier & mask) == ident.
 * The callback is called from the CAN interrupt, read the message with CO_CANrxMsg_readIdent(), CO_CANrxMsg_readDLC()
 * and CO_CANrxMsg_readData(). Call before canopen_app_init(), the subscription is kept on communication reset.
 * Returns false if there is no free place, see CO_CANRX_SUBSCRIBE_MAX. */
#define CO_CANRX_SUBSCRIBE_MAX 16
bool CO_CANrxSubscribe(uint16_t ident, uint16_t mask, void* object, void (*callback)(void* object, void* message));

/* Send a CAN frame which does not belong to the CANopen stack. The data is always 8 bytes long, dataLength of them are
 * sent. Returns false if CANopen is not running or all mailboxes are busy, try again later. */
bool CO_CANsendRaw(uint16_t ident, uint8_t dataLength, const uint8_t data[8]);

/* This function will initialize the required CANOpen Stack objects, allocate the memory and prepare stack for
 * communication reset*/
int canopen_app_init(CANopenNodeSTM32* canopenSTM32);
/* This function will reset the CAN communication periperhal and also the CANOpen stack variables */
int canopen_app_resetCommunication();
/* This function will check the input buffers and any outstanding tasks that are not time critical, this function should
 * be called regurarly from your code (i.e from your while(1))*/
void canopen_app_process();
/* Thread function executes in constant intervals, this function can be called from FreeRTOS tasks or Timers ********/
void canopen_app_interrupt(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CANOPENSTM32_CO_APP_STM32_H_ */
