add_library(task STATIC
	src/bmzBalance.cpp
	src/bmzInfo.cpp
	src/bmzTSK.cpp
	src/canopenTSK.cpp
	src/monitorTSK.c
	src/pylontech.cpp
	src/pylontechTSK.cpp
	src/systemTSK.cpp
	)

target_include_directories(task PUBLIC
	include
	)

target_compile_definitions(task PRIVATE
	"BATTERIES_ATTRIBUTE=__attribute__((section(\".ccmbss\")))"
	)

target_link_libraries(task canopen freertos hal utils lwip systems prmsystem window net regulator)

target_link_options(task PUBLIC -Wl,--require-defined=vApplicationMallocFailedHook)
