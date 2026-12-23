/*!****************************************************************************
 * @file		pylontech.h
 * @author		d_el
 * @version		V1.0
 * @date		Dec 4, 2026
 * @copyright	License (MIT). Copyright (c) 206 Storozhenko Roman
 * @brief
 */

#ifndef pylontech_H
#define pylontech_H

/*!****************************************************************************
 * Include
 */
#include <stdint.h>
#include <stddef.h>

class PylonParser{
public:
	static constexpr size_t MAX_PACKET = 256;
	struct Frame{
		uint8_t version;
		uint8_t address;
		uint8_t cid1;
		uint8_t cid2;
	};

	struct DataBff{
		uint8_t* data;
		uint8_t len;
	};

	enum class Result{
		OK,
		BAD_FORMAT,
		BAD_CHECKSUM,
		BUFFER_TOO_SMALL
	};

public:
	static Result parse(const uint8_t *packet, size_t length, Frame &frame);
	static bool build61Response(DataBff& databff, uint8_t ver, uint8_t adr,
			uint16_t voltage/*X_XXX*/, int16_t current/*X_XX*/, uint8_t soc, int16_t temperature/*X_XX*/);
	static bool build62Response(DataBff& databff, uint8_t ver, uint8_t adr, uint8_t status[4]);
	static bool build63Response(DataBff& databff, uint8_t ver, uint8_t adr,
			uint16_t maxChargeV/*X_XXX*/, uint16_t minDischargeV/*X_XXX*/, uint16_t maxChargeI/*X_X*/, uint16_t maxDischargeI/*X_X*/,
			bool chargeEnable, bool dischargeEnable);

private:
	static constexpr char HEX[] = "0123456789ABCDEF";
	static int hex(uint8_t c);
	static bool getByte(const char *s, uint8_t &value);
	static uint16_t checksum(const char *data, size_t length);
	static uint16_t checksum(DataBff& databff);
	static void putHexByte(DataBff& databff, uint8_t value);
	static void putHexByte(uint8_t* databff, uint8_t value);
	static void putHexu16(uint8_t* databff, uint16_t value);
	static void buildHeader(DataBff& databff, uint8_t ver, uint8_t adr, uint8_t cid1, uint8_t RTN);
	static void putu8(DataBff& databff, uint16_t value);
	static void putu16(DataBff& databff, uint16_t value);
	static uint16_t calc_lchksum(uint16_t length);
	static bool buildResponse(DataBff& databff);
};

#endif //pylontech_H
/******************************** END OF FILE ********************************/
