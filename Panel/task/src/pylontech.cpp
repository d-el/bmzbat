/*!****************************************************************************
 * @file		pylontech.cpp
 * @author		d_el
 * @version		V1.0
 * @date		Dec 4, 2026
 * @copyright	License (MIT). Copyright (c) 2024 Storozhenko Roman
 * @brief
 */

/*!****************************************************************************
 * Include
 */

/*!****************************************************************************
 * MEMORY
 */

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
#include "pylontech.h"

/*!****************************************************************************
 * MEMORY
 */

/*!****************************************************************************
 * @brief
 */
PylonParser::Result PylonParser::parse(const uint8_t *packet, size_t length, Frame &frame){
	if(!packet || length < 7){
		return Result::BAD_FORMAT;
	}
	if(packet[0] != '~' || packet[length - 1] != '\r'){
		return Result::BAD_FORMAT;
	}
	size_t body_length = length - 6; // Exclude SOI, CR and checksum.

	if(body_length < 8 || body_length >= MAX_PACKET){
		return Result::BAD_FORMAT;
	}

	uint16_t received = 0;
	for(size_t i = length - 5; i < length - 1; i++){
		int n = hex(packet[i]);

		if(n < 0){
			return Result::BAD_FORMAT;
		}
		received = (received << 4) | n;
	}

	uint16_t calculated = checksum((const char*) &packet[1], body_length);
	if(received != calculated){
		return Result::BAD_CHECKSUM;
	}
	if(!getByte((const char*) &packet[1], frame.version)){
		return Result::BAD_FORMAT;
	}
	if(!getByte((const char*) &packet[3], frame.address)){
		return Result::BAD_FORMAT;
	}
	if(!getByte((const char*) &packet[5], frame.cid1)){
		return Result::BAD_FORMAT;
	}
	if(!getByte((const char*) &packet[7], frame.cid2)){
		return Result::BAD_FORMAT;
	}
	return Result::OK;
}

/*!****************************************************************************
 * @brief
 */
bool PylonParser::build61Response(DataBff& databff, uint8_t ver, uint8_t adr, uint16_t voltage/*X_XXX*/, int16_t current/*X_XX*/, uint8_t soc, int16_t temperature/*X_XX*/){
	buildHeader(databff, ver, adr, 0x46, 0x00);
	// Analog values
	putu16(databff, voltage);
	putu16(databff, (uint16_t) current);
	putu8(databff, soc);
	putu16(databff, 0);
	putu16(databff, 0);
	putu16(databff, 0);
	putu16(databff, 0);
	putu16(databff, 0);
	putu16(databff, 0);
	putu16(databff, 0);
	putu16(databff, temperature + 2731);
	return PylonParser::buildResponse(databff);
}

/*!****************************************************************************
 * @brief
 */
bool PylonParser::build62Response(DataBff& databff, uint8_t ver, uint8_t adr, uint8_t status[4]){
	buildHeader(databff, ver, adr, 0x46, 0x00);
	// handle_get_alarm_info
	putu8(databff, status[0]);
	putu8(databff, status[1]);
	putu8(databff, status[2]);
	putu8(databff, status[3]);
	return PylonParser::buildResponse(databff);
}

/*!****************************************************************************
 * @brief
 */
bool PylonParser::build63Response(DataBff& databff, uint8_t ver, uint8_t adr, uint16_t maxChargeV/*X_XXX*/, uint16_t minDischargeV/*X_XXX*/, uint16_t maxChargeI/*X_X*/, uint16_t maxDischargeI/*X_X*/, bool chargeEnable, bool dischargeEnable){
	buildHeader(databff, ver, adr, 0x46, 0x00);
	// handle_get_charge_discharge_info
	uint8_t status = (chargeEnable ? 1 << 7 : 0) | (dischargeEnable ? 1 << 6 : 0);
	putu16(databff, maxChargeV);
	putu16(databff, minDischargeV);
	putu16(databff, maxChargeI);
	putu16(databff, maxDischargeI);
	putu8(databff, status);

	return PylonParser::buildResponse(databff);
}

/*!****************************************************************************
 * @brief
 */
int PylonParser::hex(uint8_t c){
	if(c >= '0' && c <= '9')
		return c - '0';

	if(c >= 'A' && c <= 'F')
		return c - 'A' + 10;

	if(c >= 'a' && c <= 'f')
		return c - 'a' + 10;

	return -1;
}

/*!****************************************************************************
 * @brief
 */
bool PylonParser::getByte(const char *s, uint8_t &value){
	int hi = hex(s[0]);
	int lo = hex(s[1]);

	if(hi < 0 || lo < 0)
		return false;

	value = (hi << 4) | lo;
	return true;
}

/*!****************************************************************************
 * @brief
 */
uint16_t PylonParser::checksum(const char *data, size_t length){
	uint32_t sum = 0;

	for(size_t i = 0; i < length; i++)
		sum += (uint8_t) data[i];

	return (uint16_t) (0x10000 - (sum & 0xFFFF));
}

/*!****************************************************************************
 * @brief
 */
uint16_t PylonParser::checksum(DataBff& databff){
	uint32_t sum = 0;

	for(size_t i = 0; i < databff.len - 1u; i++)
		sum += (uint8_t) databff.data[i + 1];

	return (uint16_t) (0x10000 - (sum & 0xFFFF));
}

/*!****************************************************************************
 * @brief
 */
void PylonParser::putHexByte(DataBff& databff, uint8_t value){
	databff.data[databff.len++] = HEX[value >> 4];
	databff.data[databff.len++] = HEX[value & 0x0F];
};

/*!****************************************************************************
 * @brief
 */
void PylonParser::putHexByte(uint8_t* databff, uint8_t value){
	databff[0] = HEX[value >> 4];
	databff[1] = HEX[value & 0x0F];
};

/*!****************************************************************************
 * @brief
 */
void PylonParser::putHexu16(uint8_t* databff, uint16_t value){
	putHexByte(&databff[0], (value >> 8) & 0xFF);
	putHexByte(&databff[2], value & 0xFF);
};

/*!****************************************************************************
 * @brief
 */
void PylonParser::buildHeader(DataBff& databff, uint8_t ver, uint8_t adr, uint8_t cid1, uint8_t RTN){
	databff.len = 0;
	databff.data[databff.len++] = '~';
	putHexByte(databff, ver);
	putHexByte(databff, adr);
	putHexByte(databff, cid1);
	putHexByte(databff, RTN);

	putHexByte(databff, 0 /* reserved for len */);
	putHexByte(databff, 0 /* reserved for len */);
}

/*!****************************************************************************
 * @brief
 */
void PylonParser::putu8(DataBff& databff, uint16_t value){
	putHexByte(databff, value);
}

/*!****************************************************************************
 * @brief
 */
void PylonParser::putu16(DataBff& databff, uint16_t value){
	putHexByte(databff, (value >> 8) & 0xFF);
	putHexByte(databff, value & 0xFF);
}

/*!****************************************************************************
 * @brief
 */
uint16_t PylonParser::calc_lchksum(uint16_t length){
	if(length == 0)
		return 0;
	uint16_t s = ((length >> 8) & 0x0F) + ((length >> 4) & 0x0F) + (length & 0x0F);
	s = (~s + 1) & 0x0F;
	return (s << 12) | (length & 0x0FFF);
}

/*!****************************************************************************
 * @brief
 */
bool PylonParser::buildResponse(DataBff& databff){
	uint16_t body_info_length = databff.len - 13;
	if(body_info_length + 6 > 256)
		return false;

	uint16_t lchksum = calc_lchksum(body_info_length);
	putHexu16(&databff.data[9], lchksum);


	uint16_t crc = checksum(databff);
	putu16(databff, crc);

	databff.data[databff.len++] = '\r';
	return true;
}

/******************************** END OF FILE ********************************/
