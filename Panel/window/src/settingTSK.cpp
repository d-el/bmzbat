/*!****************************************************************************
 * @file		settingTSK.c
 * @author		d_el - Storozhenko Roman
 * @version		V1.1
 * @date		01.01.2016
 * @copyright	The MIT License (MIT). Copyright (c) 2020 Storozhenko Roman
 * @brief		This task create start screen
 */

/*!****************************************************************************
 * Include
 */
#include <FreeRTOS.h>
#include <task.h>
#include <lwip/netif.h>
#include <hal/enco.h>
#include <hal/ledpwm.h>
#include <hal/rtc.h>
#include <systemTSK.h>
#include "settingTSK.h"
#include "menuSystem.h"
#include "baseTSK.h"
#include "bmzTSK.h"
#include "regulatorConnTSK.h"

using namespace Menu;

static Disp* settingDisp;

/*!****************************************************************************
 * @brief    set LCD Bright callback
 */
ItemState setBright(const MenuItem* m){
	(void)m;
	setLcdBrightness(Prm::brightness.val * 10);
	return ItemState{ true, "" };
}

/*!****************************************************************************
 * @brief    set LCD Bright callback
 */
ItemState updateDST(const MenuItem* m){
	(void)m;
	timezoneUpdate(Prm::timezone.val);
	return ItemState { true, "" };
}

/*!****************************************************************************
 * @brief    get RTC trim
 */
ItemState getRtcTrim(const MenuItem* m){
	(void)m;
	int16_t trim = 0;
	if(rtc_get_calibration(&trim)){
		Prm::rtctrim.val = trim;
		return ItemState { true, "" };
	}else{
		return ItemState { true, "Get trim error" };
	}
}

/*!****************************************************************************
 * @brief    set RTC trim
 */
ItemState setRtcTrim(const MenuItem* m){
	(void)m;
	if(rtc_set_calibration(Prm::rtctrim.val)){
		return ItemState { true, "" };
	}else{
		return ItemState { true, "Set trim error" };
	}
}

/*!****************************************************************************
 * @brief    RTC select callback
 */
ItemState rtcSelect(const MenuItem* m){
	(void)m;
	Prm::utcTime.val = time(NULL);
	return ItemState { true, "" };
}

/*!****************************************************************************
 * @brief    RTC select callback
 */
ItemState rtcUnselect(const MenuItem* m){
	(void)m;
	rtc_setTimeUnix(Prm::utcTime.val);
	return ItemState { true, "" };
}

/*!****************************************************************************
 * @brief    NET pfUnselect
 */
ItemState netUpdate(const MenuItem* m){
	(void)m;
	netSettingUpdate();
	return ItemState { true, "" };
}

/*!****************************************************************************
 * @brief    Check that there is something to show on the battery screens
 */
ItemState checkBattery(const MenuItem* m){
	(void)m;
	return ItemState { Battery::get_cells_number() > 0, "No batteries" };
}

/*!****************************************************************************
 * @brief    Battery screen, arg is the number of the page
 */
ItemState batteryScreen(const MenuItem* history[], uint8_t historyIndex){
	batInfo(*settingDisp, history[historyIndex - 1]->arg, true);
	return ItemState { true, "" };
}

/*!****************************************************************************
 * @brief    Check the connection with the inverter
 */
ItemState checkInvertor(const MenuItem* m){
	(void)m;
	regState_t state;
	return ItemState { reg_getState(&state), "No connection" };
}

/*!****************************************************************************
 * @brief    Inverter screen, arg is the number of the page
 */
ItemState invertorScreen(const MenuItem* history[], uint8_t historyIndex){
	invertorInfo(*settingDisp, history[historyIndex - 1]->arg);
	return ItemState { true, "" };
}

extern const MenuItem
m1,
	m10,
		m100,
		m101,
		m102,
	m1s0,
	m1s1,
	m1s2,
	m1s3,
	m1s4,
	m1s5,
	m1s6,
	m1s7,

mi,
	mi0,
	mi1,
	mi2,
	mi3,
	mi4,
	mi5,
	mi6,

m2,
	m20,
	m21,
	m22,
	m23,
		m230,
		m231,
		m232,
		m233,
		m234,
		m235,
	m24,
		m240,
		m241,
		m242,
		m243,
		m244,
		m245,
	m25,
		m250,
m3,
	m30,
	m31,
	m32,
	m33,
	m34,
	m35,
		m350,
		m351,
		m352,
		m353,
		m354,
m4,
m5,
	m50,
	m51,
	m52,
m6;

const MenuItem
m1("Battery", nullptr, true, 0, nullptr, nullptr, nullptr, nullptr, &mi, nullptr, &m10),
	m10("Balancing", nullptr, true, 0, nullptr, nullptr, nullptr, nullptr, &m1s0, nullptr, &m100),
		m100("Enable", &Prm::balancingOnOff, true, 0, nullptr, nullptr, nullptr, nullptr, &m101, nullptr),
		m101("Cell target", &Prm::balTarget, true, 0, nullptr, nullptr, nullptr, nullptr, &m102, &m100),
		m102("Time", &Prm::balTime, true, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &m101),
	m1s0("Parameters", nullptr, true, 0, nullptr, checkBattery, nullptr, nullptr, &m1s1, &m10, nullptr, batteryScreen),
	m1s1("Cells", nullptr, true, 1, nullptr, checkBattery, nullptr, nullptr, &m1s2, &m1s0, nullptr, batteryScreen),
	m1s2("Min/Max & temp", nullptr, true, 2, nullptr, checkBattery, nullptr, nullptr, &m1s3, &m1s1, nullptr, batteryScreen),
	m1s3("Status flags", nullptr, true, 3, nullptr, checkBattery, nullptr, nullptr, &m1s4, &m1s2, nullptr, batteryScreen),
	m1s4("Identifiers", nullptr, true, 4, nullptr, checkBattery, nullptr, nullptr, &m1s5, &m1s3, nullptr, batteryScreen),
	m1s5("Voltage limits", nullptr, true, 5, nullptr, checkBattery, nullptr, nullptr, &m1s6, &m1s4, nullptr, batteryScreen),
	m1s6("Temp & balance", nullptr, true, 6, nullptr, checkBattery, nullptr, nullptr, &m1s7, &m1s5, nullptr, batteryScreen),
	m1s7("Current & config", nullptr, true, 7, nullptr, checkBattery, nullptr, nullptr, nullptr, &m1s6, nullptr, batteryScreen),

mi("Invertor", nullptr, true, 0, nullptr, nullptr, nullptr, nullptr, &m2, &m1, &mi0),
	mi0("State", nullptr, true, INV_STATE, nullptr, checkInvertor, nullptr, nullptr, &mi1, nullptr, nullptr, invertorScreen),
	mi1("Power flow", nullptr, true, INV_POWER, nullptr, checkInvertor, nullptr, nullptr, &mi2, &mi0, nullptr, invertorScreen),
	mi2("BMS link", nullptr, true, INV_BMS, nullptr, checkInvertor, nullptr, nullptr, &mi3, &mi1, nullptr, invertorScreen),
	mi3("Battery & limits", nullptr, true, INV_BATTERY, nullptr, checkInvertor, nullptr, nullptr, &mi4, &mi2, nullptr, invertorScreen),
	mi4("Faults", nullptr, true, INV_FAULTS, nullptr, checkInvertor, nullptr, nullptr, &mi5, &mi3, nullptr, invertorScreen),
	mi5("Energy today", nullptr, true, INV_ENERGY, nullptr, checkInvertor, nullptr, nullptr, &mi6, &mi4, nullptr, invertorScreen),
	mi6("Identifiers", nullptr, true, INV_ID, nullptr, checkInvertor, nullptr, nullptr, nullptr, &mi5, nullptr, invertorScreen),

m2("Date&Time", nullptr, true, 0, nullptr, nullptr, nullptr, nullptr, &m3, &mi, &m20),
	m20("DateTime", &Prm::utcTime, true, 0, nullptr, rtcSelect, rtcUnselect, nullptr, &m21, nullptr, nullptr, clockEditor),
	m21("Time Zone", &Prm::timezone, true, 0, nullptr, nullptr, nullptr, nullptr, &m22, &m20),
	m22("DST", &Prm::dstOnOff, true, 0, nullptr, nullptr, nullptr, nullptr, &m23, &m21),
	m23("Start", nullptr, true, 0, nullptr, nullptr, updateDST, nullptr, &m24, &m22, &m230),
		m230("Mon", &Prm::DSTSMon, true, 0, nullptr, nullptr, nullptr, nullptr, &m231, nullptr),
		m231("Week", &Prm::DSTSWeek, true, 0, nullptr, nullptr, nullptr, nullptr, &m232, &m230),
		m232("Day", &Prm::DSTSDay, true, 0, nullptr, nullptr, nullptr, nullptr, &m233, &m231),
		m233("Hour", &Prm::DSTSHour, true, 0, nullptr, nullptr, nullptr, nullptr, &m234, &m232),
		m234("Min", &Prm::DSTSMin, true, 0, nullptr, nullptr, nullptr, nullptr, &m235, &m233),
		m235("Sec", &Prm::DSTSSec, true, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &m234),
	m24("End", nullptr, true, 0, nullptr, nullptr, updateDST, nullptr, &m25, &m23, &m240),
		m240("Mon", &Prm::DSTEMon, true, 0, nullptr, nullptr, nullptr, nullptr, &m241, nullptr),
		m241("Week", &Prm::DSTEWeek, true, 0, nullptr, nullptr, nullptr, nullptr, &m242, &m240),
		m242("Day", &Prm::DSTEDay, true, 0, nullptr, nullptr, nullptr, nullptr, &m243, &m241),
		m243("Hour", &Prm::DSTEHour, true, 0, nullptr, nullptr, nullptr, nullptr, &m244, &m242),
		m244("Min", &Prm::DSTEMin, true, 0, nullptr, nullptr, nullptr, nullptr, &m245, &m243),
		m245("Sec", &Prm::DSTESec, true, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &m244),
	m25("RTC Trim", nullptr, true, 0, nullptr, getRtcTrim, setRtcTrim, nullptr, nullptr, &m24, &m250),
		m250("Trim", &Prm::rtctrim, true, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr),

m3("LAN", nullptr, true, 0, nullptr, nullptr, netUpdate, nullptr, &m4, &m2, &m30),
	m30("DHCP", &Prm::dhcpOnOff, true, 0, nullptr, nullptr, nullptr, nullptr, &m31, nullptr),
	m31("IP address", &Prm::ipadr, true, 0, nullptr, nullptr, nullptr, nullptr, &m32, &m30, nullptr, ipAddressEditor),
	m32("subnet mask", &Prm::netmask, true, 0, nullptr, nullptr, nullptr, nullptr, &m33, &m31, nullptr, ipAddressEditor),
	m33("gateway", &Prm::gateway, true, 0, nullptr, nullptr, nullptr, nullptr, &m34, &m32, nullptr, ipAddressEditor),
	m34("DNS IP", &Prm::dnsServip, true, 0, nullptr, nullptr, nullptr, nullptr, &m35, &m33, nullptr, ipAddressEditor),
	m35("Info", nullptr, true, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &m34, &m350),
		m350("IP address", &Prm::currIpadr, false, 0, nullptr, nullptr, nullptr, nullptr, &m351, nullptr, nullptr, ipAddressEditor),
		m351("subnet mask", &Prm::currNetmask, false, 0, nullptr, nullptr, nullptr, nullptr, &m352, &m350, nullptr, ipAddressEditor),
		m352("gateway", &Prm::currGateway, false, 0, nullptr, nullptr, nullptr, nullptr, &m353, &m351, nullptr, ipAddressEditor),
		m353("DNS IP", &Prm::dnsServip, false, 0, nullptr, nullptr, nullptr, nullptr, &m354, &m352, nullptr, ipAddressEditor),
		m354("MAC address", &Prm::mac0, false, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &m353, nullptr, ipMacEditor),

m4("Bright", &Prm::brightness, true, 0, setBright, nullptr, nullptr, nullptr, &m5, &m3, nullptr),

m5("Beep", nullptr, true, 0, nullptr, nullptr, nullptr, nullptr, &m6, &m4, &m50),
	m50("Startup", &Prm::bpWelcomeOnOff, true, 0, nullptr, nullptr, nullptr, nullptr, &m51, nullptr),
	m51("Key", &Prm::bpKeyOnOff, true, 0, nullptr, nullptr, nullptr, nullptr, &m52, &m50),
	m52("Alarm", &Prm::bpErrOnOff, true, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &m51),

m6("Reboot", &Prm::reboot, true, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &m5, nullptr);

/*!****************************************************************************
 * @brief    Setting system task
 */
void settingTSK(void *pPrm){
	Disp& disp = *(Disp*)pPrm;
	settingDisp = &disp;
	run(disp, &m1);
	Prm::save_syssettings.val = Prm::save_do;
	selWindow(baseWindow);
	vTaskSuspend(NULL);
}

/******************************** END OF FILE ********************************/
