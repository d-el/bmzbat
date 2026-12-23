#!/usr/bin/python3
# Version: 1.1
# Storozhenko Roman
# Parse and monitor live TPDO frames from BMZ 16S BMS

import argparse
import struct
import textwrap
import time
import canopen

from bmz_core import CLR_BAL, CLR_MAX, CLR_MIN, CLR_OK, CLR_RESET

NODE_ID = 0x01

ID_NMT = 0x0C0
TPDO_main_switch_bal = 0x100
TPDO_cells_minmax_status = 0x140
TPDO_current = 0x1C0
TPDO_cells_voltage_03 = 0x200
TPDO_cells_voltage_47 = 0x240
TPDO_cells_voltage_811 = 0x280
TPDO_cells_voltage_1215 = 0x2C0
TPDO_temperature = 0x300
TPDO_specs = 0x380
TPDO_overall_voltage = 0x3C0
TPDO_ready = 0x6C0

TPDO_080_PROT_BITS = {
    1: "OVP_L1", 2: "OVP_L2", 3: "OVP_CRIT",
    4: "UVP_L1", 5: "UVP_L2", 6: "UVP_DEEP",
    7: "PACK_OVP", 8: "PACK_UVP",
    9: "CHG_OTP_CRIT", 10: "DSG_OTP_CRIT",
    11: "CHG_OTP_L1", 12: "DSG_OTP_L1",
    13: "CHG_OTP_L2", 14: "DSG_OTP_L2",
    15: "CHG_UTP_L1", 16: "DSG_UTP_L1",
    17: "CHG_UTP_L2", 18: "DSG_UTP_L2",
    19: "DOC_L1", 20: "COC_L1",
    21: "DOC_L2", 22: "COC_L2",
    23: "DSC_SHORT", 24: "CHG_SHORT",
    26: "CELL_IMBAL", 27: "TEMP_DELTA_L1", 28: "TEMP_DELTA_L2",
    31: "HVIL_OPEN/EXT_DIS",
}

TPDO_080_FET_BITS = {
    0: "DSG_FET", 1: "CHG_FET", 2: "AUX_PRECHG", 3: "BAL_ACTIVE",
    4: "CONT_CH0", 5: "FAULT_LATCH", 6: "PRECHG_OK", 7: "CONT_CH1",
}

TPDO_680_B4_BITS = {
    0: "BAL_ON", 1: "STANDBY", 2: "SHUTDOWN",
    3: "PRECHG_FET", 4: "CHG_SENS_ERR",
}


class battery:
    def __init__(self, id):
        self.id = id
        self.main_switch = 0
        self.status_c0x = 0
        self.bal = 0
        self.status10x = 0
        self.values = ()
        self.vmax = 0
        self.imax = 0
        self.vmin = 0
        self.imin = 0
        self.vd = 0
        self.voltage = 0
        self.current = 0.0
        self.current_err = False
        self.soc = 0
        self.soh = 0
        self.temperatures = ()
        self.temperature = 0
        self.spec_current = 0
        self.ready = 0
        self.b3err = 0
        self.prot_word_080 = 0
        self.afe_word_080 = 0
        self.crit_byte_080 = 0
        self.fet_byte_080 = 0
        self.b4_680 = 0
        self.b5_680 = 0
        self.b6_680 = 0
        self.b7_680 = 0
        self.vtpdo = {}

    def get_ready_string(self):
        if self.b3err == 0:
            return "alarm"
        stat = ["busy ", "nc   ", "redy "]
        if self.ready > 2:
            return f"st:{self.ready:#04x}"
        return stat[self.ready]

    def get_set_bit_positions(self, n):
        positions = []
        while n > 0:
            lowest_bit = n & -n
            positions.append(lowest_bit.bit_length())
            n &= n - 1
        return positions

    def get_colored_cells(self) -> str:
        if not self.values:
            return "()"
        parts = []
        for idx, mv in enumerate(self.values):
            is_bal = bool((self.bal >> idx) & 1)
            label = f"{mv}{'*' if is_bal else ''}"
            if is_bal:
                token = f"{CLR_BAL}{label}{CLR_RESET}"
            elif mv == self.vmax and self.vd > 0:
                token = f"{CLR_MAX}{label}{CLR_RESET}"
            elif mv == self.vmin and self.vd > 0:
                token = f"{CLR_MIN}{label}{CLR_RESET}"
            else:
                token = f"{CLR_OK}{label}{CLR_RESET}"
            parts.append(token)
        return "(" + ", ".join(parts) + ")"

    def get_decoded_status(self) -> str:
        items = []
        for bit, name in TPDO_080_PROT_BITS.items():
            if (self.prot_word_080 >> bit) & 1:
                items.append(name)
        if self.afe_word_080:
            items.append(f"AFE_DIAG:0x{self.afe_word_080:04X}")
        if self.crit_byte_080:
            items.append(f"AFE_CRIT:0x{self.crit_byte_080:02X}")
        if self.current_err:
            items.append("CUR_SENS_ERR")
        fets = [name for bit, name in TPDO_080_FET_BITS.items() if (self.fet_byte_080 >> bit) & 1]
        items.append("FET:[" + (",".join(fets) if fets else "ALL_OFF") + "]")
        modes = [name for bit, name in TPDO_680_B4_BITS.items() if (self.b4_680 >> bit) & 1]
        if modes:
            items.append("MODE:[" + ",".join(modes) + "]")
        if self.b7_680:
            items.append(f"SYS_ERR:0x{self.b7_680:02X}")
        if self.status10x:
            # Cells with the lowest and the highest voltage
            c_idx = [f"C{p}" for p in self.get_set_bit_positions(self.status10x)]
            items.append("C_MM:[" + ",".join(c_idx) + "]")
        if self.bal:
            items.append(f"BAL:{self.get_set_bit_positions(self.bal)}")
        return " ".join(items) if items else "NORMAL"
    def handle_nmt(self, can_id, data):
        self.b3err = (data[0] & 0x01) != 0
        if len(data) == 8:
            self.prot_word_080, self.afe_word_080, self.crit_byte_080, self.fet_byte_080 = struct.unpack("<IHBB", data)

    def handle_main_switch_bal(self, can_id, data):
        self.status_c0x, self.bal, self.main_switch = struct.unpack_from("<H1xHb1x", data, 0)

    def handle_cells_minmax_status(self, can_id, data):
        _, _, status = struct.unpack_from("<hhH", data, 0)
        self.status10x = status

    def handle_current(self, can_id, data):
        raw_i16, flags_b2, self.soc = struct.unpack_from("<hB2xB", data, 0)
        self.current = raw_i16 / 100.0
        self.current_err = bool(flags_b2 & 0x01)

    def handle_voltage(self, can_id, data):
        self.vtpdo[can_id] = data
        if (
            TPDO_cells_voltage_03 in self.vtpdo
            and TPDO_cells_voltage_47 in self.vtpdo
            and TPDO_cells_voltage_811 in self.vtpdo
            and TPDO_cells_voltage_1215 in self.vtpdo
        ):
            self.values = (
                struct.unpack("<4H", self.vtpdo[TPDO_cells_voltage_03])
                + struct.unpack("<4H", self.vtpdo[TPDO_cells_voltage_47])
                + struct.unpack("<4H", self.vtpdo[TPDO_cells_voltage_811])
                + struct.unpack("<4H", self.vtpdo[TPDO_cells_voltage_1215])
            )
            self.values = tuple(v & 0x3FFF for v in self.values)
            self.vmax = max(self.values)
            self.imax = self.values.index(self.vmax) + 1
            self.vmin = min(self.values)
            self.imin = self.values.index(self.vmin) + 1
            self.vd = self.vmax - self.vmin
            del self.vtpdo[TPDO_cells_voltage_03]
            del self.vtpdo[TPDO_cells_voltage_47]
            del self.vtpdo[TPDO_cells_voltage_811]
            del self.vtpdo[TPDO_cells_voltage_1215]

    def handle_temperature(self, can_id, data):
        self.temperatures = struct.unpack("<6b2x", data)
        self.temperature = max(self.temperatures)

    def handle_specs(self, can_id, data):
        self.spec_current = struct.unpack("<H6x", data)[0]

    def handle_overall_voltage(self, can_id, data):
        self.voltage, self.soh = struct.unpack("<H3xB2x", data)

    def handle_ready(self, can_id, data):
        self.b4_680, self.b5_680, self.b6_680, self.b7_680 = struct.unpack("<4xBBBB", data)
        self.ready = self.b4_680


bats = {}


def handle_tpdo_main_switch(can_id, data, timestamp):
    bats[can_id - TPDO_main_switch_bal].handle_main_switch_bal(can_id, data)


def handle_tpdo_cells_minmax_status(can_id, data, timestamp):
    bats[can_id - TPDO_cells_minmax_status].handle_cells_minmax_status(can_id, data)


def handle_tpdo_current(can_id, data, timestamp):
    bats[can_id - TPDO_current].handle_current(can_id, data)


def handle_tpdo_voltage_03(can_id, data, timestamp):
    node_id = can_id - TPDO_cells_voltage_03
    bats[node_id].handle_voltage(can_id - node_id, data)


def handle_tpdo_voltage_47(can_id, data, timestamp):
    node_id = can_id - TPDO_cells_voltage_47
    bats[node_id].handle_voltage(can_id - node_id, data)


def handle_tpdo_voltage_811(can_id, data, timestamp):
    node_id = can_id - TPDO_cells_voltage_811
    bats[node_id].handle_voltage(can_id - node_id, data)


def handle_tpdo_voltage_1215(can_id, data, timestamp):
    node_id = can_id - TPDO_cells_voltage_1215
    bats[node_id].handle_voltage(can_id - node_id, data)


def handle_tpdo_temperature(can_id, data, timestamp):
    node_id = can_id - TPDO_temperature
    bats[node_id].handle_temperature(can_id - node_id, data)


def handle_tpdo_secs(can_id, data, timestamp):
    node_id = can_id - TPDO_specs
    bats[node_id].handle_specs(can_id - node_id, data)


def handle_tpdo_overall_voltage(can_id, data, timestamp):
    node_id = can_id - TPDO_overall_voltage
    bats[node_id].handle_overall_voltage(can_id - node_id, data)


def handle_tpdo_ready(can_id, data, timestamp):
    node_id = can_id - TPDO_ready
    bats[node_id].handle_ready(can_id - node_id, data)


def handle_nmt(can_id, data, timestamp):
    node_id = can_id - ID_NMT
    if node_id not in bats:
        bats[node_id] = battery(node_id)
        network.subscribe(TPDO_main_switch_bal + node_id, handle_tpdo_main_switch)
        network.subscribe(TPDO_cells_minmax_status + node_id, handle_tpdo_cells_minmax_status)
        network.subscribe(TPDO_current + node_id, handle_tpdo_current)
        network.subscribe(TPDO_cells_voltage_03 + node_id, handle_tpdo_voltage_03)
        network.subscribe(TPDO_cells_voltage_47 + node_id, handle_tpdo_voltage_47)
        network.subscribe(TPDO_cells_voltage_811 + node_id, handle_tpdo_voltage_811)
        network.subscribe(TPDO_cells_voltage_1215 + node_id, handle_tpdo_voltage_1215)
        network.subscribe(TPDO_temperature + node_id, handle_tpdo_temperature)
        network.subscribe(TPDO_specs + node_id, handle_tpdo_secs)
        network.subscribe(TPDO_overall_voltage + node_id, handle_tpdo_overall_voltage)
        network.subscribe(TPDO_ready + node_id, handle_tpdo_ready)
    bats[node_id].handle_nmt(can_id - node_id, data)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(
        description="BMZ battery manager",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=textwrap.dedent("Example:\n    ./bat.py -i can0\n"),
    )
    ap.add_argument("-i", "--interface", required=False, default="can0", help="Interface")
    args = ap.parse_args()

    network = canopen.Network()
    network.connect(interface="socketcan", channel=args.interface)

    node = network.add_node(1, canopen.ObjectDictionary())
    node.nmt.state = "OPERATIONAL"

    for i in range(NODE_ID, NODE_ID + 16):
        network.subscribe(ID_NMT + i, handle_nmt)

    try:
        while True:
            time.sleep(1)
            for i in sorted(bats.keys()):
                b = bats[i]
                print(
                    f"[{i - NODE_ID:02}]: {b.get_ready_string()} SW{b.main_switch} "
                    f"{b.current:+7.2f}A SOC{b.soc:2}% SOH{b.soh:3}% "
                    f"{b.voltage / 1000.0:5.3f}V {b.temperature}°C Δ{str(b.vd) + 'mV':<5} "
                    f"Min[{b.imin:02}]{b.vmin}mV Max[{b.imax:02}]{b.vmax}mV {b.get_colored_cells()}"
                )
                print(f"      STATUS -> {b.get_decoded_status()}")
            print("-----------")
    except KeyboardInterrupt:
        print("Stopped")
        network.disconnect()
