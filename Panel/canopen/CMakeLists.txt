set(CANOPENNODE ${PROJECT_SOURCE_DIR}/lib/CANopenNode)

add_library(canopen STATIC
	CO_app.c
	CO_driver.c
	CO_storageBlank.c
	OD.c
	${CANOPENNODE}/CANopen.c
	${CANOPENNODE}/301/CO_Emergency.c
	${CANOPENNODE}/301/CO_fifo.c
	${CANOPENNODE}/301/CO_NMT_Heartbeat.c
	${CANOPENNODE}/301/CO_ODinterface.c
	${CANOPENNODE}/301/CO_SDOclient.c
	${CANOPENNODE}/301/CO_SDOserver.c
	${CANOPENNODE}/303/CO_LEDs.c
	${CANOPENNODE}/305/CO_LSSslave.c
	)

target_include_directories(canopen PUBLIC
	.
	${CANOPENNODE}
	)

target_compile_definitions(canopen PRIVATE
	"CO_BSS_ATTRIBUTE=__attribute__((section(\".ccmbss\")))"
	"OD_DATA_ATTRIBUTE=__attribute__((section(\".ccmdata\")))"
	)

target_link_libraries(canopen freertos hal utils)
