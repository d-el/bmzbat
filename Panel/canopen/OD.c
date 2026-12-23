/*
 * CANopen object dictionary of the panel for CANopenNode V4, see OD.h.
 */

#define OD_DEFINITION
#include "301/CO_ODinterface.h"
#include "OD.h"

#if CO_VERSION_MAJOR < 4
#error This Object dictionary is compatible with CANopenNode V4.0 and above!
#endif

/* OD data initialization of all groups */
OD_PERSIST_COMM_t OD_PERSIST_COMM = {
    .x1000_deviceType = 0x00000000,
    .x1017_producerHeartbeatTime = 0, /* Heartbeat is off, the batteries do not need it */
    .x1018_identity = {
        .highestSub_indexSupported = 0x04,
        .vendor_ID = 0x00000000,
        .productCode = 0x00000000,
        .revisionNumber = 0x00000000,
        .serialNumber = 0x00000000
    },
    .x1280_SDOClientParameter = {
        .highestSub_indexSupported = 0x03,
        .COB_IDClientToServerTx = 0x80000000, /* Not valid until CO_SDOclient_setup() */
        .COB_IDServerToClientRx = 0x80000000,
        .node_IDOfTheSDOServer = 0x01
    }
};

OD_RAM_t OD_RAM = {
    .x1001_errorRegister = 0x00,
    .x1200_SDOServerParameter = {
        .highestSub_indexSupported = 0x02,
        .COB_IDClientToServerRx = 0x00000600,
        .COB_IDServerToClientTx = 0x00000580
    }
};

/* All OD objects (constant definitions) */
typedef struct {
    OD_obj_var_t o_1000_deviceType;
    OD_obj_var_t o_1001_errorRegister;
    OD_obj_array_t o_1003_pre_definedErrorField;
    OD_obj_var_t o_1017_producerHeartbeatTime;
    OD_obj_record_t o_1018_identity[5];
    OD_obj_record_t o_1200_SDOServerParameter[3];
    OD_obj_record_t o_1280_SDOClientParameter[4];
} ODObjs_t;

#define OD_RECORD(var, sub, attr) {.dataOrig = &(var), .subIndex = (sub), .attribute = (attr), .dataLength = sizeof(var)}

static CO_PROGMEM ODObjs_t ODObjs = {
    .o_1000_deviceType = {
        .dataOrig = &OD_PERSIST_COMM.x1000_deviceType,
        .attribute = ODA_SDO_R | ODA_MB,
        .dataLength = 4
    },
    .o_1001_errorRegister = {
        .dataOrig = &OD_RAM.x1001_errorRegister,
        .attribute = ODA_SDO_R,
        .dataLength = 1
    },
    .o_1003_pre_definedErrorField = {
        .dataOrig0 = NULL,
        .dataOrig = NULL,
        .attribute0 = ODA_SDO_RW,
        .attribute = ODA_SDO_R | ODA_MB,
        .dataElementLength = 4,
        .dataElementSizeof = sizeof(uint32_t)
    },
    .o_1017_producerHeartbeatTime = {
        .dataOrig = &OD_PERSIST_COMM.x1017_producerHeartbeatTime,
        .attribute = ODA_SDO_RW | ODA_MB,
        .dataLength = 2
    },
    .o_1018_identity = {
        OD_RECORD(OD_PERSIST_COMM.x1018_identity.highestSub_indexSupported, 0, ODA_SDO_R),
        OD_RECORD(OD_PERSIST_COMM.x1018_identity.vendor_ID, 1, ODA_SDO_R | ODA_MB),
        OD_RECORD(OD_PERSIST_COMM.x1018_identity.productCode, 2, ODA_SDO_R | ODA_MB),
        OD_RECORD(OD_PERSIST_COMM.x1018_identity.revisionNumber, 3, ODA_SDO_R | ODA_MB),
        OD_RECORD(OD_PERSIST_COMM.x1018_identity.serialNumber, 4, ODA_SDO_R | ODA_MB)
    },
    .o_1200_SDOServerParameter = {
        OD_RECORD(OD_RAM.x1200_SDOServerParameter.highestSub_indexSupported, 0, ODA_SDO_R),
        OD_RECORD(OD_RAM.x1200_SDOServerParameter.COB_IDClientToServerRx, 1, ODA_SDO_R | ODA_MB),
        OD_RECORD(OD_RAM.x1200_SDOServerParameter.COB_IDServerToClientTx, 2, ODA_SDO_R | ODA_MB)
    },
    .o_1280_SDOClientParameter = {
        OD_RECORD(OD_PERSIST_COMM.x1280_SDOClientParameter.highestSub_indexSupported, 0, ODA_SDO_R),
        OD_RECORD(OD_PERSIST_COMM.x1280_SDOClientParameter.COB_IDClientToServerTx, 1, ODA_SDO_RW | ODA_MB),
        OD_RECORD(OD_PERSIST_COMM.x1280_SDOClientParameter.COB_IDServerToClientRx, 2, ODA_SDO_RW | ODA_MB),
        OD_RECORD(OD_PERSIST_COMM.x1280_SDOClientParameter.node_IDOfTheSDOServer, 3, ODA_SDO_RW)
    }
};

/* Object dictionary, the order must match OD_ENTRY_Hxxxx in OD.h */
static OD_entry_t ODList[] = {
    {0x1000, 0x01, ODT_VAR, &ODObjs.o_1000_deviceType, NULL},
    {0x1001, 0x01, ODT_VAR, &ODObjs.o_1001_errorRegister, NULL},
    {0x1003, OD_CNT_ARR_1003 + 1, ODT_ARR, &ODObjs.o_1003_pre_definedErrorField, NULL},
    {0x1017, 0x01, ODT_VAR, &ODObjs.o_1017_producerHeartbeatTime, NULL},
    {0x1018, 0x05, ODT_REC, &ODObjs.o_1018_identity, NULL},
    {0x1200, 0x03, ODT_REC, &ODObjs.o_1200_SDOServerParameter, NULL},
    {0x1280, 0x04, ODT_REC, &ODObjs.o_1280_SDOClientParameter, NULL},
    {0x0000, 0x00, 0, NULL, NULL}
};

static OD_t _OD = {
    (sizeof(ODList) / sizeof(ODList[0])) - 1,
    &ODList[0]
};

OD_t *OD = &_OD;
