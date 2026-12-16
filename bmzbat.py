#!/usr/bin/python3
# Version: 0.1
# Storozhenko Roman

import time
import canopen
from canopen import objectdictionary as od
import struct
import textwrap
import argparse
from functools import partial

# First node id in battery chain
NODE_ID = 0x41

# Node ID CAN objects
ID_NMT = 0x080
TPDO_main_switch_bal = 0xC0
TPDO_cells_minmax_status = 0x100
TPDO_current = 0x180
TPDO_cells_voltage_03 = 0x1C0
TPDO_cells_voltage_47 = 0x200
TPDO_cells_voltage_811 = 0x240
TPDO_cells_voltage_1215 = 0x280
TPDO_temperature = 0x2C0
TPDO_specs = 0x340
TPDO_ready = 0x680

class battery():
    id = None
    main_switch = 0
    status_c0x = 0
    status10x = 0
    values = list()
    vmax = 0
    imax = 0
    vmin = 0
    imin = 0
    vd = 0
    voltage = 0
    current = 0
    soc = 0
    temperatures = list()
    temperature = 0
    spec_current = 0
    ready = 0

    def get_ready_string(self):
        stat = [ "busy", "nc", "redy" ]
        if self.ready > 2:
            return f"status0 {self.ready :#10x}"
        return stat[self.ready]
        

    vtpdo = {}

    def __init__(self, id):
        self.id = id

    def get_set_bit_positions(self, n):
        positions = []
        while n > 0:
            lowest_bit = n & -n
            positions.append(lowest_bit.bit_length())
            n &= n - 1  # Clear the lowest set bit
        return positions

    def handle_main_switch_bal(self, can_id, data):
        self.status_c0x, self.bal, self.main_switch = struct.unpack_from("<h1xhb1x", data, 0)
        print(f"status_c0x {self.status_c0x :#06x}, bal {self.get_set_bit_positions(self.bal)}")

    def handle_cells_minmax_status(self, can_id, data):
        min, max, status = struct.unpack_from("<hhh", data, 0)
        self.status10x = status
        #print(f"{hex(status) :06}, {status :018b}, {get_set_bit_positions(status)}")

    def handle_current(self, can_id, data):
        value, value2 = struct.unpack_from("<h3xB", data, 0)
        self.current = value / 100.0
        self.soc = int(value2)

    def handle_voltage(self, can_id, data):
        self.vtpdo[can_id] = data
        if TPDO_cells_voltage_03 in self.vtpdo and TPDO_cells_voltage_47 in self.vtpdo and TPDO_cells_voltage_811 in self.vtpdo and TPDO_cells_voltage_1215 in self.vtpdo:
            self.values = struct.unpack('<4H', self.vtpdo[TPDO_cells_voltage_03]) + struct.unpack('<4H', self.vtpdo[TPDO_cells_voltage_47]) + struct.unpack('<4H', self.vtpdo[TPDO_cells_voltage_811]) + struct.unpack('<4H', self.vtpdo[TPDO_cells_voltage_1215])
            self.vmax = max(self.values)
            self.imax = self.values.index(self.vmax) + 1
            self.vmin = min(self.values)
            self.imin = self.values.index(self.vmin) + 1
            self.vd = self.vmax - self.vmin
            self.voltage = sum(self.values)
            del self.vtpdo[TPDO_cells_voltage_03]
            del self.vtpdo[TPDO_cells_voltage_47]
            del self.vtpdo[TPDO_cells_voltage_811]
            del self.vtpdo[TPDO_cells_voltage_1215]

    def handle_temperature(self, can_id, data):
        self.temperatures = struct.unpack('<6b2x', data)
        self.temperature = max(self.temperatures)

    def handle_specs(self, can_id, data):
        self.spec_current = struct.unpack('<H6x', data)[0] / 10.0

    def handle_ready(self, can_id, data):
        self.ready = struct.unpack('<4xb3x', data)[0]

bats = {}

def handle_tpdo_main_switch(can_id, data, timestamp):
    node_id = can_id - TPDO_main_switch_bal
    bats[node_id].handle_main_switch_bal(can_id, data)

def handle_tpdo_cells_minmax_status(can_id, data, timestamp):
    node_id = can_id - TPDO_cells_minmax_status
    bats[node_id].handle_cells_minmax_status(can_id, data)

def handle_tpdo_current(can_id, data, timestamp):
    node_id = can_id - TPDO_current
    bats[node_id].handle_current(can_id, data)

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

def handle_tpdo_ready(can_id, data, timestamp):
    node_id = can_id - TPDO_ready
    bats[node_id].handle_ready(can_id - node_id, data)

def handle_nmt(can_id, data, timestamp):
    id = can_id - ID_NMT

    b3err = (data[3] & 0x01) != 0
    if (data[0] == 0x01 and b3err == False):
        print("BMZ_ST_OK")
    elif b3err:
        print("BMZ_ST_ALARM_B3")
    else:
        print("BMZ_ST_ALARM")

    if id not in bats:
        bats[id] = battery(id)
        network.subscribe(TPDO_main_switch_bal + id, handle_tpdo_main_switch)
        #network.subscribe(TPDO_main_switch + id, partial(handle_tpdo_main_switch, bats[id]))
        network.subscribe(TPDO_cells_minmax_status + id, handle_tpdo_cells_minmax_status)
        network.subscribe(TPDO_current + id, handle_tpdo_current)
        network.subscribe(TPDO_cells_voltage_03 + id, handle_tpdo_voltage_03)
        network.subscribe(TPDO_cells_voltage_47 + id, handle_tpdo_voltage_47)
        network.subscribe(TPDO_cells_voltage_811 + id, handle_tpdo_voltage_811)
        network.subscribe(TPDO_cells_voltage_1215 + id, handle_tpdo_voltage_1215)
        network.subscribe(TPDO_temperature + id, handle_tpdo_temperature)
        network.subscribe(TPDO_specs + id, handle_tpdo_secs)
        network.subscribe(TPDO_ready + id, handle_tpdo_ready)

if __name__ == '__main__':
    ap = argparse.ArgumentParser(description='BMZ battery manager',
                        formatter_class=argparse.RawDescriptionHelpFormatter,
                        epilog=textwrap.dedent('''\
    Example:
        ./bat.py -i can0
        '''))
    ap.add_argument('-i', '--interface', required=False, default="can0", help='Interface')
    args = ap.parse_args()

    network = canopen.Network()
    network.connect(interface="socketcan", channel=args.interface)

    #################
    # Create Object Dictionary
    #odict = canopen.ObjectDictionary()
    #obj = od.ODVariable("Object 0010", 0x0010)
    #obj.add_subobject(0) if hasattr(obj, "add_subobject") else None
    #odict.add_object(obj)
    #################

    # Put Node 0x41 into OPERATIONAL state so it starts sending TPDOs
    node = network.add_node(1, canopen.ObjectDictionary())
    node.nmt.state = "OPERATIONAL"

    # NMT subscribe
    for i in range(NODE_ID, NODE_ID + 16):
        network.subscribe(ID_NMT + i, handle_nmt)

    # View loop
    try:
        while True:
            time.sleep(1)
            for i in bats:
                b = bats[i]
                print(f"[{i-NODE_ID :02}]: {b.get_ready_string()} SW{b.main_switch} {b.current :5.2f}A SOC{b.soc :2}% {b.voltage / 1000.0 :5.3f}V {b.temperature}°C Δ{str(b.vd)+'mV':<4} Min[{b.imin :02}]{b.vmin}mV Max[{b.imax :02}]{b.vmax}mV {b.values}")
            print("-----------")

    except KeyboardInterrupt:
        network.disconnect()
