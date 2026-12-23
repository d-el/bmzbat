/*!****************************************************************************
 * @file		regulatorConnTSK.h
 * @author		d_el
 * @version		V2.1
 * @date		27.11.2021
 * @copyright	The MIT License (MIT). Copyright (c) 2025 Storozhenko Roman
 * @brief		connect interface with regulator
 */
#ifndef uartTSK_H
#define uartTSK_H

#ifdef __cplusplus
extern "C" {
#endif

/*!****************************************************************************
 * Include
 */
#include <stdint.h>
#include <stdbool.h>
#include <time.h>

/*!****************************************************************************
 * Define
 */

/******************************************************************************
 * Typedef
 */
typedef struct __attribute__ ((packed)){
	uint16_t deviceType;
	uint16_t protocolVersion;
	int16_t reserved;
	uint8_t sn[10];
} regVersion_t;

typedef struct __attribute__ ((packed)){
	int32_t voltage_set;
	int32_t current_set;
	int32_t vdac;
	int32_t idac;
	uint16_t mode;
	uint32_t time_set;	///< [ms]
} regTarget_t;

typedef enum {
	reg_overcurrentShutdown,
	reg_limitation,
	reg_lowCurrentShutdown,
	reg_raw
} regMode_t;

typedef enum {
	reg_save_nop,
	reg_save_do,
	reg_save_ok,
	reg_save_nothing,
	reg_save_error
} regSave_t;

typedef enum {
	reg_crange_hi,
	reg_crange_auto
} regCrange_t;

typedef union __attribute__ ((packed)){
	struct{
	uint16_t s_limitation :1;
	uint16_t s_cRangeLoOverflow :1;
	uint16_t s_overheated :1;
	uint16_t s_calibrationEmpty :1;
	};
	uint16_t all;
} regStatus_t;

typedef union __attribute__ ((packed)){
	struct{
	uint16_t e_temperatureSensor :1;
	uint16_t e_temperatureSensorRef :1;
	uint16_t e_temperatureSensorShunt :1;
	uint16_t e_lowInputV1 :1;
	uint16_t e_lowInputV2 :1;
	uint16_t e_lowInputV3 :1;
	uint16_t e_lowInputV4 :1;
	uint16_t e_lowInputVg :1;
	uint16_t e_fan :1;
	uint16_t e_fanOvercurrent :1;
	};
	uint16_t all;
} regError_t;

typedef enum {
	v_none = 0,
	v_errorTemperatureSensor = 1,
	v_overheated = 2,
	v_lowInputVoltage = 3,
	v_reverseVoltage = 4,
	v_overCurrent = 5,
	v_timeShutdown = 6,
	v_lowCurrentShutdown = 7,
	v_request = 8
} disablecause_t;

typedef struct __attribute__ ((packed)){
	uint16_t voltage;		///< [X V]
	int32_t current;		///< [X_XXXXXX A]
	uint16_t loadPower;		///< [X W]
	int32_t resistance;		///< [X_XXXX Ohm]
	uint32_t time;			///< [X_XXX s]
	uint32_t capacity;		///< [X_XXX Ah]
	int16_t temp_dc;		///< [X_X °С]
	int16_t temp_ac;		///< [X_X °С]
	int16_t realTimeTemperature;
	uint16_t ratedPower;	///< [X_X W]
	int16_t status;
	regError_t error;
	uint16_t disablecause;
	int32_t vadc;			///< [LSB]
	int32_t iadc;			///< [LSB]
	uint16_t batteryMaxCapacity;	///< [X Ah]
	int16_t batteryChargingCurrentLimit;	///< [X A]
	uint16_t batteryChargingVoltage;	///< [X_XX V]
	uint16_t batteryVoltage;	///< [X_XX V]
	int16_t batteryCurrent;	///< [X_XX A]
} regState_t;

// Registers 0x0000..0x0012
typedef struct __attribute__ ((packed)){
	uint16_t deviceType;
	uint16_t modbusAddress;
	uint16_t protocolVersion;	///< [major << 8 | minor]
	uint16_t sn[5];				///< ASCII, high byte is first
	uint16_t reserved0[2];
	uint16_t commVersionLo;		///< [BCD]
	uint16_t mainVersion[3];	///< [BCD], high part is the last
	uint16_t commVersionHi;		///< [BCD]
	uint16_t reserved1;
	uint16_t ratedPower[2];
	uint16_t mpptPhases;		///< bits 8..11 - number of MPPT, bits 0..3 - number of phases
} regId_t;

// Registers 0x0046..0x0054
typedef struct __attribute__ ((packed)){
	uint16_t batCharge;		///< [X_X kWh]
	uint16_t batDischarge;	///< [X_X kWh]
	uint16_t reserved0[4];
	uint16_t gridImport;	///< [X_X kWh]
	uint16_t gridExport;	///< [X_X kWh]
	uint16_t reserved1;
	uint16_t gridFrequency;	///< [X_XX Hz]
	uint16_t reserved2[4];
	uint16_t load;			///< [X_X kWh]
} regDay_t;

// Registers 0x0065..0x006A
typedef struct __attribute__ ((packed)){
	uint16_t warning[2];
	uint16_t fault[4];
} regFaults_t;

// Registers 0x00A9..0x00B2
typedef struct __attribute__ ((packed)){
	int16_t grid;			///< [X W], plus is import
	uint16_t reserved0[5];
	int16_t invertor;		///< [X W]
	uint16_t reserved1[2];
	int16_t load;			///< [X W]
} regGridPower_t;

// Registers 0x00B8..0x00C2
typedef struct __attribute__ ((packed)){
	uint16_t soc;			///< [X %]
	uint16_t reserved0;
	uint16_t pv1;			///< [X W]
	uint16_t pv2;			///< [X W]
	uint16_t reserved1[2];
	int16_t battery;		///< [X W], plus is discharge
	uint16_t reserved2[3];
	uint16_t gridConnected;
} regSources_t;

// Registers 0x0139..0x0145, data received by the inverter from the BMS
typedef struct __attribute__ ((packed)){
	uint16_t dischargeVoltage;	///< [X_XX V]
	uint16_t chargeCurrent;		///< [X A]
	uint16_t dischargeCurrent;	///< [X A]
	uint16_t soc;				///< [X %]
	uint16_t voltage;			///< [X_XX V]
	int16_t current;			///< [X A]
	uint16_t reserved0;
	uint16_t maxChargeCurrent;	///< [X A]
	uint16_t maxDischargeCurrent;	///< [X A]
	uint16_t alarm;
	uint16_t fault;
	uint16_t reserved1;
	uint16_t protocol;
} regBms_t;

/******************************************************************************
 * Prototypes for the functions
 */
void regulatorConnTSK(void *pPrm);

bool reg_versionGet(regVersion_t *v);
bool reg_serialGet(uint32_t* sn);
bool reg_dacMaxValueGet(int32_t *val);

bool reg_getTarget(regTarget_t *target);

// Reading on request, one command each. Blocks the caller up to the command timeout
bool reg_getId(regId_t *data);
bool reg_getDay(regDay_t *data);
bool reg_getPvDay(uint16_t *data);			///< [X_X kWh]
bool reg_getFaults(regFaults_t *data);
bool reg_getGridVoltage(uint16_t *data);	///< [X_X V]
bool reg_getGridPower(regGridPower_t *data);
bool reg_getSources(regSources_t *data);
bool reg_getBms(regBms_t *data);

bool reg_voltageSet(int32_t uV);

bool reg_enableSet(bool state);
bool reg_enableGet(bool *state);
bool reg_getState(regState_t *state);
bool reg_getStateStr(const char** str);
void reg_setBatteryCapacity(uint16_t capacity);	///< [X Ah], 0 - do not change the setting of the inverter

bool reg_modbusTunnelRequest(uint8_t* req, uint16_t* req_length);
bool reg_tcpModbusRequest(void** readdata, uint16_t* buflen);
bool reg_tcpModbusClosedConnection(void);
void reg_modbusTunnelEnable(bool enable);
bool reg_getremote(void);

#ifdef __cplusplus
}
#endif

#endif //uartTSK_H
/******************************** END OF FILE ********************************/
