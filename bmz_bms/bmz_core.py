#!/usr/bin/python3
# Version: 1.0
# Storozhenko Roman
# Shared constants, SDO helpers, and decoding utilities for BMZ 16S BMS

from contextlib import contextmanager
import logging
import queue
import struct
import time
import can
import canopen

logging.getLogger("canopen").setLevel(logging.CRITICAL)

CLR_RESET = "\033[0m"
CLR_BAL = "\033[1;33;41m"   # Yellow on red background - balancing active
CLR_MAX = "\033[1;33m"      # Yellow - max cell voltage
CLR_MIN = "\033[1;36m"      # Cyan - min cell voltage
CLR_OK = "\033[0;32m"       # Green - normal cell

BMZ_ERROR_CODES = {
    0x0A: "Cell Under-Voltage L1 (UVP Warning)",
    0x0B: "Cell Under-Voltage L2 (UVP Cutoff)",
    0x0C: "Cell Under-Voltage Critical (Deep Discharge)",
    0x0F: "Cell Over-Voltage L1 (OVP Warning)",
    0x10: "Cell Over-Voltage L2 (OVP Cutoff)",
    0x11: "Cell Over-Voltage Critical (HW/Max)",
    0x15: "Pack Under-Voltage (Total V Low)",
    0x16: "Pack Voltage Sensor / Drift Warning",
    0x17: "Pack Voltage Sensor / Drift Cutoff",
    0x18: "Battery Standby / Sleep Timeout Event",
    0x19: "Precharge / System Init Event",
    0x1A: "Pack Over-Voltage (Total V High)",
    0x1B: "System Operating Mode / State Change",
    0x1E: "Discharge Over-Current L1 (DOC Warning)",
    0x1F: "Discharge Over-Current L2 (DOC Cutoff)",
    0x21: "Discharge Short-Circuit / Fast OC (DSC)",
    0x23: "Charge Over-Current L1 (COC Warning)",
    0x26: "Charge Over-Current L2 (COC Cutoff)",
    0x28: "Charge Over-Temperature L1",
    0x29: "Charge Over-Temperature L2",
    0x2A: "Charge Over-Temperature Critical",
    0x2B: "Charge Under-Temperature L1",
    0x2C: "Charge Under-Temperature L2",
    0x2E: "Discharge Over-Temperature L1",
    0x2F: "Discharge Over-Temperature L2",
    0x31: "Discharge Under-Temperature L1",
    0x32: "Discharge Under-Temperature L2",
    0x33: "PCB / MOSFET Over-Temperature",
    0x34: "Temperature Sensor Delta L1",
    0x35: "Temperature Sensor Delta L2",
    0x37: "Cell Voltage Imbalance L1",
    0x38: "Cell Voltage Imbalance L2",
    0x3A: "Pack vs Sum-of-Cells Voltage Mismatch L1",
    0x3B: "Pack vs Sum-of-Cells Voltage Mismatch L2",
    0x42: "MCU ADC Fault: Pack Voltage Sense",
    0x43: "MCU ADC Fault: Current Shunt Sense",
    0x44: "MCU ADC Fault: Reference / Aux Voltage",
    0x50: "CAN Controller Error Status 0",
    0x51: "CAN Error Warning",
    0x52: "CAN Error Passive",
    0x53: "CAN Bus-Off",
    0x57: "CAN Stuff Error",
    0x58: "CAN Form Error",
    0x59: "CAN ACK Error",
    0x5A: "CAN Bit/CRC Error",
    0x5B: "CAN RX Watchdog / Message Timeout",
    0x64: "AFE HW Fault: Cell Over-Voltage (OV)",
    0x65: "AFE HW Fault: Cell Under-Voltage (UV)",
    0x66: "AFE HW Fault: Charge Over-Current (COC)",
    0x67: "AFE HW Fault: Discharge Over-Current (DOC)",
    0x68: "AFE HW Fault: Discharge Short-Circuit (DSC)",
    0x69: "AFE HW Fault: Hardware Short/Protection",
    0x6A: "AFE HW Fault: Internal Over-Temperature",
    0x6B: "AFE HW Fault: Open-Wire / Cell Tap Fault",
    0x6E: "AFE Status: Charge FET Fail / Inhibited",
    0x6F: "AFE Status: Discharge FET Fail / Inhibited",
    0x70: "AFE Status: Precharge / Load Detect Fault",
    0x71: "AFE Status: Cell Balance Fault",
    0x72: "AFE Status: EEPROM / Register CRC Fault",
    0x73: "AFE Status: VTEMP / External Thermistor Fault",
    0x74: "AFE Status: Regulator / V3P3 Fault",
    0x76: "AFE Status: Watchdog / Oscillator Fault",
    0x77: "AFE Status: Communication Fault",
    0x91: "AFE SPI Read/Scan Timeout",
    0x92: "AFE Temperature Read Fault",
    0x93: "AFE Aux Channel Read Fault",
    0x99: "AFE Diagnostic: Open-Wire Test Failed",
    0x9B: "AFE Diagnostic: FET Control Test Failed",
    0x9D: "AFE Diagnostic: Comparator Threshold Test Failed",
    0x9F: "AFE Diagnostic: Internal Self-Test Failed",
    0xA0: "AFE Diagnostic: Register Integrity Failed",
    0xA1: "AFE Diagnostic: Secondary Protection Failed",
    0xA3: "AFE Diagnostic: Config Verification Failed",
    0xB4: "MCU Safety: Clock / Oscillator Monitor Fault",
    0xB5: "MCU Safety: CPU Core Register Test Fault",
    0xB6: "MCU Safety: Stack Overflow / Guard Fault",
    0xB7: "MCU Safety: SRAM March-C Test Fault",
    0xB8: "MCU Safety: SRAM Parity Check Fault",
    0xB9: "MCU Safety: Flash CRC32 Checksum Fault",
    0xBA: "MCU Safety: Program Flow / Watchdog Fault",
    0xBB: "MCU Safety: Peripheral Config Fault",
    0xBC: "MCU Safety: Watchdog Refresh Sequence Fault",
    0xD2: "RTOS / MPU Fault: Privileged Access Violation",
    0xD3: "RTOS / MPU Fault: Task Memory Protection Fault",
}
BITS_3070_01 = {
    0: "Charge Inhibit / Lock (bit0)",
    1: "Discharge Inhibit / Lock (bit1)",
    2: "Charge FET Hardware Fault (bit2)",
    3: "Discharge FET Hardware Fault (bit3)",
    4: "Cell Imbalance L1 Active (bit4)",
    5: "Cell Imbalance L2 Active (bit5)",
    6: "Charge Over-Temp Critical (bit6)",
    7: "Charge Over-Temp L2 Active (bit7)",
    8: "Cell Over-Temp L2 Active (bit8)",
    9: "Cell Under-Temp L2 Active (bit9)",
    10: "Discharge Over-Temp L2 Active (bit10)",
    11: "Discharge Under-Temp L2 Active (bit11)",
    12: "PCB / MOSFET Over-Temp Active (bit12)",
    13: "AFE Temp Sensor Fault Active (bit13)",
    14: "Charge Over-Current L2 Active (bit14)",
    15: "Discharge Over-Current L2 / Short Active (bit15)",
    16: "Master / Contactor Error Flag (bit16)",
    17: "AFE Secondary Protection Active (bit17)",
    19: "AFE Comms / Watchdog Active (bit19)",
    24: "System Fault Latch (bit24)",
    25: "Contactor / Precharge Weld Fault (bit25)",
    26: "Pack Voltage Mismatch Fault (bit26)",
    27: "AFE Self-Test / Safety Fault (bit27)",
    28: "MCU Internal Safety Fault (bit28)",
    29: "CAN Bus Timeout / Master Lost (bit29)",
    30: "External Interlock / HVIL Open (bit30)",
    31: "Critical Emergency Shutdown (bit31)",
}

BITS_3070_05 = {
    0: "AFE OV Active",
    1: "AFE UV Active",
    2: "AFE COC Active",
    3: "AFE DOC Active",
    4: "AFE DSC Active",
    5: "AFE HW Short Active",
    6: "AFE Internal Over-Temp",
    7: "AFE Open-Wire Active",
    8: "AFE Charge FET Status Flag",
    9: "AFE Discharge FET Status Flag",
    10: "AFE Precharge / Load Flag",
    11: "AFE Balance Fault Flag",
    12: "AFE EEPROM/CRC Flag",
    13: "AFE VTEMP Fault Flag",
    14: "AFE Regulator Fault Flag",
    15: "AFE Watchdog Fault Flag",
    16: "AFE Comm Fault Flag",
    17: "Diag: Open-Wire Test Fail",
    18: "Diag: FET Test Fail",
    19: "Diag: Comparator Test Fail",
    20: "Diag: Self-Test Fail",
    21: "Diag: Register Check Fail",
    22: "Diag: Secondary Prot Fail",
    23: "Diag: Config Verify Fail",
}

BITS_3070_06 = {
    0: "MCU ADC Pack Voltage Fault",
    1: "MCU ADC Current Shunt Fault",
    2: "MCU ADC Vref/Aux Fault",
    3: "MCU ADC Temp Sense Fault",
    4: "CAN RX Watchdog / Master Timeout (No CAN Master!)",
    5: "CAN Bus-Off / Error Passive",
    8: "AFE SPI Scan Timeout",
    9: "SPI Flash Busy / Error",
    10: "RTC / Timestamp Unsynced",
    11: "Hardware Emergency Input Active",
}

BITS_3070_08 = {
    0: "Charge Path Blocked",
    1: "Discharge Path Blocked",
    2: "Precharge Active / Fault",
    3: "Warning Level Active",
    4: "Protection Cutoff Level Active",
    5: "Permanent / Critical Fault Latch",
    6: "Service / Calibration Mode Active",
    7: "Sleep / Standby Pending",
}

def get_error_name(code: int) -> str:
    return BMZ_ERROR_CODES.get(code, f"Event / Status (0x{code:02X})")

def decode_named_bits(word: int, bit_map: dict[int, str], width: int = 32) -> str:
    if word == 0:
        return f"none (0x{0:0{width // 4}X})"
    items = []
    for b in range(width):
        if (word >> b) & 1:
            desc = bit_map.get(b, f"bit{b}")
            items.append(f"b{b}:{desc}")
    return f"0x{word:0{width // 4}X} -> {', '.join(items)}"

def decode_bitmask_32(word: int, slot: int = 0) -> str:
    if word == 0:
        return "none (0x00000000)"
    bits = []
    for b in range(32):
        if (word >> b) & 1:
            err_code = slot * 32 + b
            bits.append(f"bit{err_code} [{get_error_name(err_code)}]")
    return f"0x{word:08X} -> {', '.join(bits)}"
def create_bmz_sdo(network: canopen.Network, node_id: int = 1) -> canopen.sdo.SdoClient:
    rx_cobid = 0x480 + (node_id & 0x1F)
    tx_cobid = 0x4C0 + (node_id & 0x1F)
    sdo_client = canopen.sdo.SdoClient(rx_cobid, tx_cobid, canopen.ObjectDictionary())
    sdo_client.network = network
    sdo_client.RESPONSE_TIMEOUT = 0.5
    network.subscribe(tx_cobid, sdo_client.on_response)
    return sdo_client

@contextmanager
def bmz_session(channel: str = "can0", node_id: int = 1, bitrate: int = 500000):
    network = canopen.Network()
    network.connect(interface="socketcan", channel=channel, bitrate=bitrate)
    sdo_client = None
    try:
        sdo_client = create_bmz_sdo(network, node_id=node_id)
        yield network, sdo_client
    finally:
        if sdo_client is not None:
            network.unsubscribe(sdo_client.tx_cobid, sdo_client.on_response)
        network.disconnect()

def flush_sdo_queue(sdo: canopen.sdo.SdoClient):
    while not sdo.responses.empty():
        try:
            sdo.responses.get_nowait()
        except queue.Empty:
            break

def sdo_read(sdo: canopen.sdo.SdoClient, index: int, sub: int, timeout: float = 0.5) -> bytes | None:
    old_timeout = sdo.RESPONSE_TIMEOUT
    sdo.RESPONSE_TIMEOUT = timeout
    try:
        for attempt in range(3):
            flush_sdo_queue(sdo)
            try:
                raw = sdo.upload(index, sub)
                time.sleep(0.04)
                return raw
            except (canopen.SdoAbortedError, canopen.SdoCommunicationError):
                return None
            except can.CanOperationError:
                time.sleep(0.2 * (attempt + 1))
        return None
    finally:
        sdo.RESPONSE_TIMEOUT = old_timeout

def sdo_write(sdo: canopen.sdo.SdoClient, index: int, sub: int, data: bytes, timeout: float = 0.5) -> bool:
    old_timeout = sdo.RESPONSE_TIMEOUT
    sdo.RESPONSE_TIMEOUT = timeout
    try:
        flush_sdo_queue(sdo)
        sdo.download(index, sub, data)
        time.sleep(0.05)
        return True
    except Exception:
        return False
    finally:
        sdo.RESPONSE_TIMEOUT = old_timeout

def sdo_read_u16(sdo: canopen.sdo.SdoClient, index: int, sub: int) -> int | None:
    raw = sdo_read(sdo, index, sub)
    if raw and len(raw) >= 2:
        return struct.unpack("<H", raw[:2])[0]
    if raw and len(raw) == 1:
        return raw[0]
    return None

def wakeup_bms(sdo: canopen.sdo.SdoClient, attempts: int = 5, wait_cells: bool = False) -> bool:
    awake = False
    for _ in range(attempts):
        if sdo_read(sdo, 0x1000, 0x01, timeout=0.5) is not None:
            awake = True
            break
        time.sleep(0.15)
    if awake and wait_cells:
        for _ in range(12):
            c1 = sdo_read_u16(sdo, 0x2001, 0x00)
            if c1 is not None and 1500 <= c1 <= 4500:
                break
            time.sleep(0.25)
    return awake

def unlock_service_mode(sdo: canopen.sdo.SdoClient) -> bool:
    return sdo_write(sdo, 0x2230, 0x01, struct.pack("<I", 0x23482121))

def enter_service_mode(network: canopen.Network, node_id: int = 1):
    cob_id = 0x700 + (node_id & 0x1F)
    magic_payload = bytes([0xAF, 0xFE, 0xEF, 0xFA, 0x00, 0x00, 0x00, 0x00])
    print(f"Entering service mode via CAN 0x{cob_id:03X}: {magic_payload.hex(' ').upper()}...")
    network.send_message(cob_id, magic_payload)
    time.sleep(0.15)

def clear_bms_error_logs(sdo: canopen.sdo.SdoClient) -> bool:
    old_timeout = sdo.RESPONSE_TIMEOUT
    sdo.RESPONSE_TIMEOUT = 1.0
    triggered = False
    try:
        flush_sdo_queue(sdo)
        try:
            sdo.upload(0x3055, 0x01)
            triggered = True
        except canopen.SdoAbortedError:
            triggered = True
        except canopen.SdoCommunicationError:
            return False
    finally:
        sdo.RESPONSE_TIMEOUT = old_timeout
    if triggered:
        time.sleep(2.5)
    return triggered

def format_flash_sector0(sdo: canopen.sdo.SdoClient) -> bool:
    ok = sdo_write(sdo, 0x3060, 0x01, struct.pack("<I", 0x1234), timeout=2.0)
    if ok:
        time.sleep(2.0)
    return ok

def reboot_bms(sdo: canopen.sdo.SdoClient) -> bool:
    raw = sdo_read(sdo, 0x3025, 0x03, timeout=1.0)
    return raw is not None and len(raw) >= 1 and raw[0] == 1

def read_passport_block(sdo: canopen.sdo.SdoClient, index: int, subs: range) -> bytes:
    chunks = []
    for sub in subs:
        raw = sdo_read(sdo, index, sub, timeout=4.0)
        if raw is None:
            break
        chunks.append(raw)
        time.sleep(0.08)
    return b"".join(chunks)

def format_ascii_or_hex(raw: bytes) -> str:
    if not raw:
        return "<unavailable>"
    trimmed = raw.rstrip(b"\x00\xff")
    if trimmed and all(32 <= b < 127 for b in trimmed):
        return f"'{trimmed.decode('ascii')}' [{raw.hex(' ').upper()}]"
    return f"[{raw.hex(' ').upper()}] ({len(raw)}B raw/BCD)"

def read_cells(sdo: canopen.sdo.SdoClient) -> list[tuple[int, int]]:
    cells = []
    for sub in range(0x10):
        raw = sdo_read(sdo, 0x2001, sub)
        if raw and len(raw) >= 2:
            mv, = struct.unpack("<H", raw[:2])
            if 1500 <= mv <= 4500:
                cells.append((sub, mv))
    return cells

def read_balancing_mask(sdo: canopen.sdo.SdoClient) -> tuple[int, int]:
    bal_status = sdo_read_u16(sdo, 0x3070, 0x0A) or 0
    if (bal_status & 1) == 0:
        return bal_status, 0
    m1 = sdo_read_u16(sdo, 0x2081, 0x01) or 0
    m2 = sdo_read_u16(sdo, 0x2081, 0x02) or 0
    bal_mask = (m1 & 0xFF) | ((m2 & 0xFF) << 8)
    return bal_status, bal_mask

def format_cells_grid(cells: list[tuple[int, int]], bal_mask: int, use_color: bool = True) -> list[str]:
    if not cells:
        return ["  Cells [mV]                : <none>"]
    cell_list = [mv for _, mv in cells]
    v_min, v_max = min(cell_list), max(cell_list)
    parts = []
    for sub, mv in cells:
        is_bal = bool((bal_mask >> sub) & 1)
        token = f"C{sub + 1:02d}:{mv}{'*' if is_bal else ' '}"
        if use_color:
            if is_bal:
                token = f"{CLR_BAL}{token}{CLR_RESET}"
            elif mv == v_max:
                token = f"{CLR_MAX}{token}{CLR_RESET}"
            elif mv == v_min:
                token = f"{CLR_MIN}{token}{CLR_RESET}"
            else:
                token = f"{CLR_OK}{token}{CLR_RESET}"
        parts.append(token)
    lines = ["  Cells [mV] (* = bal)      : " + "  ".join(parts[:8])]
    if len(parts) > 8:
        lines.append("                              " + "  ".join(parts[8:]))
    return lines
