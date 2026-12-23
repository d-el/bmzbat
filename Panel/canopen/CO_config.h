/*
 * CANopenNode stack configuration for the BMZ battery panel (STM32F407).
 *
 * @file        CO_config.h
 *
 * Overrides the stack defaults. The CO_CONFIG_xxx flags used here are defined and documented in
 * lib/CANopenNode/301/CO_config.h. CO_driver.h always takes that file, because it is in the same directory, so this
 * one has to be included from CO_driver_target.h.
 *
 * The panel is the host, the batteries are the slaves. BMZ firmware does not use the CiA 301 default COB-IDs:
 *   0x084                 host -> BMS   cell balancing command
 *   0x0C0 .. 0x3C0 + id   BMS -> host   telemetry
 *   0x480 + id            host -> BMS   SDO request
 *   0x4C0 + id            BMS -> host   SDO response
 *   0x6C0 + id            BMS -> host   ready/mode
 *   0x700 + id            host -> BMS   service mode unlock (not a heartbeat)
 * where id = 1..31. Use a panel Node-ID in the range 32..63 to keep its own COB-IDs clear of these.
 */

#ifndef BMZ_CO_CONFIG_H
#define BMZ_CO_CONFIG_H

#ifndef CO_CONFIG_FLAGS_H
#error "Do not include this file directly, include 301/CO_driver.h"
#endif

/* Common flags. CO_app.c polls CO_process() every 1 ms and passes NULL as timerNext_us, so neither the wake-up
 * callbacks nor the timerNext calculation are used. */
#define CO_CONFIG_GLOBAL_FLAG_CALLBACK_PRE    (0)
#define CO_CONFIG_GLOBAL_RT_FLAG_CALLBACK_PRE (0)
#define CO_CONFIG_GLOBAL_FLAG_TIMERNEXT       (0)

/* NMT master: the panel switches the batteries to OPERATIONAL with CO_NMT_sendCommand(). */
#define CO_CONFIG_NMT (CO_CONFIG_NMT_MASTER)

/* The batteries do not send heartbeats and do not answer node guarding. Detect a lost battery by telemetry timeout. */
#define CO_CONFIG_HB_CONS       (0)
#define CO_CONFIG_NODE_GUARDING (0)

/* Emergency: only the local error history (OD 0x1003).
 * - Producer is off: EMCY is sent on 0x080 + Node-ID, for Node-ID 4 this is 0x084, the balancing command.
 * - Consumer is off: it accepts 0x080..0x0FF and would take the battery status 0x0C0 + id for an emergency. */
#define CO_CONFIG_EM (CO_CONFIG_EM_HISTORY)

/* SDO server: access to the panel's own object dictionary. */
#define CO_CONFIG_SDO_SRV             (CO_CONFIG_SDO_SRV_SEGMENTED)
#define CO_CONFIG_SDO_SRV_BUFFER_SIZE 32U

/* SDO client: access to the battery object dictionary. Select the battery before a transfer:
 *   CO_SDOclient_setup(CO->SDOclient, 0x480 + id, 0x4C0 + id, id);
 * Block transfer is off, as is SDO_CLI_BLOCK in CO_app.c. Requires OD_CNT_SDO_CLI = 1 (OD 0x1280). */
#define CO_CONFIG_SDO_CLI             (CO_CONFIG_SDO_CLI_ENABLE | CO_CONFIG_SDO_CLI_SEGMENTED)
#define CO_CONFIG_SDO_CLI_BUFFER_SIZE 32U

/* Required by the SDO client. CRC16 is needed for block transfer only. */
#define CO_CONFIG_FIFO  (CO_CONFIG_FIFO_ENABLE)
#define CO_CONFIG_CRC16 (0)

/* PDO: off, battery TPDOs are received with CO_CANrxSubscribe(), see canopenTSK.cpp. RPDO does not fit here: 0x100 + id and
 * 0x140 + id are rejected by CO_IS_RESTRICTED_CAN_ID(), and 16 batteries would need almost 200 RPDOs. */
#define CO_CONFIG_PDO (0)

/* SYNC and TIME are not used by the batteries. */
#define CO_CONFIG_SYNC (0)
#define CO_CONFIG_TIME (0)

/* CO_app.c uses CO->LEDs and calls CO_LSSinit() unconditionally, do not disable these two. */
#define CO_CONFIG_LEDS (CO_CONFIG_LEDS_ENABLE)
#define CO_CONFIG_LSS  (CO_CONFIG_LSS_SLAVE)

/* CO_storageBlank.c is only a stub. Panel settings are saved by prmsystem. */
#define CO_CONFIG_STORAGE (0)

/* Not used */
#define CO_CONFIG_GFC   (0)
#define CO_CONFIG_SRDO  (0)
#define CO_CONFIG_GTW   (0)
#define CO_CONFIG_TRACE (0)
#define CO_CONFIG_DEBUG (0)

#endif /* BMZ_CO_CONFIG_H */
