/*!****************************************************************************
 * @file		htmlPage.c
 * @author		d_el - Storozhenko Roman
 * @version		V1.0
 * @date		20.09.2017
 * @copyright	The MIT License (MIT). Copyright (c) 2017 Storozhenko Roman
 */

/*!****************************************************************************
 * Include
 */
#include <string.h>
#include "htmlPage.h"
#include "webData.h"

/*!****************************************************************************
 * MEMORY
 */
#define resource_reg(resource) \
	extern const char *const _binary_##resource##_start; \
	extern const char *const _binary_##resource##_end; \
	extern const size_t _binary_##resource##_size;

#define resource_add(resource) \
		.data.payload = &_binary_##resource##_start, \
		.data.size = (size_t)&_binary_##resource##_size

resource_reg(net_resource_index_html)
resource_reg(net_resource_overall_js)
resource_reg(net_resource_styles_css)
resource_reg(net_resource_favicon_png)
resource_reg(net_resource_404_html)

const httpResource_type httpResource[] = {
	{
		.url = "/ ",
		.data.type = urlDataType_html,
		resource_add(net_resource_index_html),
		.handler = NULL
	},
	{
		.url = "/overall.js",
		.data.type = urlDataType_js,
		resource_add(net_resource_overall_js),
		.handler = NULL
	},
	{
		.url = "/styles.css",
		.data.type = urlDataType_css,
		resource_add(net_resource_styles_css),
		.handler = NULL
	},
	{
		.url = "/battery.bin",
		.data.type = urlDataType_bin,
		.handler = webData_battery
	},
	{
		.url = "/batinfo.bin",
		.data.type = urlDataType_bin,
		.handler = webData_batteryInfo
	},
	{
		.url = "/inverter.bin",
		.data.type = urlDataType_bin,
		.handler = webData_inverter
	},
	{
		.url = "/favicon.png",
		.data.type = urlDataType_ico,
		resource_add(net_resource_favicon_png),
		.handler = NULL
	},
	{
		.url = "/404",
		.data.type = urlDataType_html,
		resource_add(net_resource_404_html),
		.handler = NULL
	},
};

const uint8_t getUrlNumber = sizeof(httpResource) / sizeof(httpResource[0]);

/******************************** END OF FILE ********************************/
