#!/usr/bin/python3
# Version: 1.0
# Storozhenko Roman
# BMZ 16S BMS Full Diagnostic, Maintenance & Balancing Utility

import argparse
import datetime
import re
import struct
import time

from bmz_core import (
    BMZ_ERROR_CODES,
    BITS_3070_01,
    BITS_3070_05,
    BITS_3070_06,
    BITS_3070_08,
    bmz_session,
    clear_bms_error_logs,
    decode_bitmask_32,
    decode_named_bits,
    enter_service_mode,
    format_ascii_or_hex,
    format_cells_grid,
    format_flash_sector0,
    get_error_name,
    read_balancing_mask,
    read_cells,
    read_passport_block,
    reboot_bms,
    sdo_read,
    sdo_read_u16,
    unlock_service_mode,
    wakeup_bms,
)


# Command keys of 0x084, constants of BMS firmware, they are not available by SDO
BAL_KEY_START = 2
BAL_KEY_STOP = 1
BAL_TARGET_MIN_MV = 3400


def run_external_balancing(
    sdo,
    node_id: int,
    target_mv: int,
    mask: int = 0xFFFF,
    duration_sec: int = 0,
    stop: bool = False,
):
    stop_frame = struct.pack("<BBHHBB", node_id & 0x1F, BAL_KEY_STOP, 0, 0, 0, 0)
    if stop:
        print(f"[TX STOP 0x084] {stop_frame.hex(' ').upper()}")
        sdo.network.send_message(0x084, stop_frame)
        return

    # BMS requires the target to be greater than this limit, otherwise the command is ignored
    cell_min_mv = sdo_read_u16(sdo, 0x400C, 0x04)
    print(f"Balancing minimum cell limit (0x400C:04) = {cell_min_mv} mV")
    if target_mv < BAL_TARGET_MIN_MV or (cell_min_mv is not None and target_mv <= cell_min_mv):
        print(
            f"WARNING: target {target_mv} mV may be ignored by BMS, it must be >= {BAL_TARGET_MIN_MV} mV "
            f"and > {cell_min_mv} mV"
        )

    frame = struct.pack("<BBHHBB", node_id & 0x1F, BAL_KEY_START, target_mv, mask & 0xFFFF, 0, 0)

    # A new target is ignored while balancing is running, so stop it first
    sdo.network.send_message(0x084, stop_frame)
    time.sleep(0.5)

    end_time = time.monotonic() + duration_sec
    try:
        while True:
            sdo.network.send_message(0x084, frame)
            cells = read_cells(sdo)
            bal_state, bal_mask = read_balancing_mask(sdo)
            ts = datetime.datetime.now().strftime("%H:%M:%S")
            print(f"\n[{ts}] [TX 0x084] {frame.hex(' ').upper()} | Target={target_mv} mV | State=0x{bal_state:02X}")
            if cells:
                vals = [mv for _, mv in cells]
                print(
                    f"  Pack: {sum(vals) / 1000:.3f} V | Min={min(vals)} mV | Max={max(vals)} mV | "
                    f"Delta={max(vals) - min(vals)} mV | BalMask=0x{bal_mask:04X}"
                )
            for line in format_cells_grid(cells, bal_mask, use_color=True):
                print(line)
            if duration_sec <= 0 or time.monotonic() >= end_time:
                break
            time.sleep(2.0)
    except KeyboardInterrupt:
        print("\nBalancing loop interrupted by user.")
    finally:
        # BMS continues to balance for up to 2 hours without the host
        if duration_sec > 0:
            print(f"[TX STOP 0x084] {stop_frame.hex(' ').upper()}")
            sdo.network.send_message(0x084, stop_frame)


def generate_full_report(sdo, use_color: bool = True) -> str:
    sep = "=" * 76
    ts_now = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    out = [sep, f"BMZ 16S BMS DIAGNOSTIC REPORT ({ts_now})", sep]

    out.append("")
    out.append("[1] DEVICE PASSPORT, VERSIONS & SPI FLASH INFO (0x1000 .. 0x1015)")
    out.append(f"  Manufacturer (0x1001)     : {format_ascii_or_hex(read_passport_block(sdo, 0x1001, range(0x01, 0x05)))}")
    out.append(f"  Model / PCB  (0x1002)     : {format_ascii_or_hex(read_passport_block(sdo, 0x1002, range(0x02, 0x06)))}")
    out.append(f"  Batch / Ext  (0x1011)     : {format_ascii_or_hex(read_passport_block(sdo, 0x1011, range(0x02, 0x06)))}")
    out.append(f"  Serial ID    (0x1005)     : {format_ascii_or_hex(read_passport_block(sdo, 0x1005, range(0x01, 0x05)))}")

    fw_raw = sdo_read(sdo, 0x1003, 0x01)
    if fw_raw and len(fw_raw) >= 2:
        fw_ver = struct.unpack("<H", fw_raw[:2])[0]
        out.append(f"  FW Version   (0x1003:01)  : {fw_ver / 100:.2f} (raw={fw_ver})")

    mfg_ts_raw = sdo_read(sdo, 0x1003, 0x05)
    if mfg_ts_raw and len(mfg_ts_raw) == 4:
        mfg_ts, = struct.unpack("<I", mfg_ts_raw)
        if mfg_ts > 0:
            dt_mfg = datetime.datetime.fromtimestamp(mfg_ts, tz=datetime.timezone.utc).strftime("%Y-%m-%d %H:%M:%S UTC")
            out.append(f"  Mfg Date     (0x1003:05)  : {mfg_ts} ({dt_mfg})")

    lot_raw = sdo_read(sdo, 0x1003, 0x07)
    if lot_raw and len(lot_raw) == 4:
        lot_num, = struct.unpack("<I", lot_raw)
        out.append(f"  Prod Lot/ID  (0x1003:07)  : {lot_num}")

    ts_raw = sdo_read(sdo, 0x1010, 0x01)
    if ts_raw and len(ts_raw) == 4:
        ts, = struct.unpack("<I", ts_raw)
        dt_str = datetime.datetime.fromtimestamp(ts, tz=datetime.timezone.utc).strftime("%Y-%m-%d %H:%M:%S UTC")
        out.append(f"  Flash Sec 5 Timestamp     : {ts} ({dt_str})")

    out.append("")
    out.append("[2] LIVE TELEMETRY & 16S CELL VOLTAGES (0x2001 .. 0x2133)")
    cells = read_cells(sdo)
    bal_status, bal_mask = read_balancing_mask(sdo)

    if cells:
        cell_list = [mv for _, mv in cells]
        out.append(f"  Detected Cells            : {len(cell_list)}S")
        out.append(f"  Sum Cell Voltage          : {sum(cell_list)} mV ({sum(cell_list) / 1000:.3f} V)")
        out.append(f"  Min / Max / Delta         : {min(cell_list)} mV / {max(cell_list)} mV / {max(cell_list) - min(cell_list)} mV")
        out.append(f"  Balancing State / Mask    : state=0x{bal_status:02X}, mask=0x{bal_mask:04X}")
        out.extend(format_cells_grid(cells, bal_mask, use_color=use_color))
    cur_raw = sdo_read(sdo, 0x2061, 0x01)
    if cur_raw and len(cur_raw) == 4:
        cur_ma, = struct.unpack("<i", cur_raw)
        out.append(f"  Battery Current (0x2061)  : {cur_ma} mA ({cur_ma / 1000:.3f} A)")

    st_0 = sdo_read(sdo, 0x2031, 0x00)
    st_1 = sdo_read(sdo, 0x2031, 0x01)
    if st_0 and st_1:
        t_bytes = st_0[:4] + st_1[:2]
        temps = [f"T{i + 1}:{struct.unpack('<b', bytes([b]))[0]}C" for i, b in enumerate(t_bytes)]
        out.append(f"  Temp Sensors (0x2031)     : {', '.join(temps)}")

    v_max, v_min = sdo_read(sdo, 0x2023, 0x01), sdo_read(sdo, 0x2023, 0x02)
    if v_max and v_min:
        out.append(f"  Pack V Limits (0x2023)    : {struct.unpack('<I', v_max)[0]} mV max / {struct.unpack('<I', v_min)[0]} mV min")

    # Calibration of the pack current: I = (raw - offset) * gain / 1000
    gain_dsg, gain_chg, offset = (sdo_read(sdo, 0x2133, sub) for sub in (0x01, 0x02, 0x03))
    if gain_dsg and gain_chg:
        line = f"  Current Calib (0x2133)    : gain {struct.unpack('<i', gain_dsg)[0] / 1000:.3f} dsg / {struct.unpack('<i', gain_chg)[0] / 1000:.3f} chg"
        if offset and len(offset) == 4:
            line += f", offset {struct.unpack('<i', offset)[0]} mA"
        out.append(line)

    out.append("")
    out.append("[3] POWER FETs, LIVE STATUS (0x3070) & FAULT LOGS (0x3011 .. 0x3054)")
    fet_names = {1: "FET_CH1", 2: "FET_CH2", 3: "FET_CH3", 4: "SW_INHIBIT_1", 5: "SW_INHIBIT_2"}
    fets = [f"{name}={r[0]}" for sub, name in fet_names.items() if (r := sdo_read(sdo, 0x3011, sub))]
    if fets:
        out.append(f"  Power FETs (0x3011)       : {', '.join(fets)}")

    out.append("  Live BMS Status & LED Lock Registers (0x3070):")
    status_defs = [
        (0x01, "<I", 32, "Prot/LED Lock (0x3070:01)", BITS_3070_01),
        (0x02, "<H", 16, "AFE1 Status   (0x3070:02)", {}),
        (0x03, "<H", 16, "AFE2 Status   (0x3070:03)", {}),
        (0x04, "<H", 16, "AFE3 Status   (0x3070:04)", {}),
        (0x05, "<I", 32, "AFE HW/Diag   (0x3070:05)", BITS_3070_05),
        (0x06, "<H", 16, "MCU/CAN/ADC   (0x3070:06)", BITS_3070_06),
        (0x07, "<B", 8,  "System SubSt  (0x3070:07)", {}),
        (0x08, "<B", 8,  "Master State  (0x3070:08)", BITS_3070_08),
    ]
    for sub, fmt, width, label, bmap in status_defs:
        raw = sdo_read(sdo, 0x3070, sub)
        if raw and len(raw) >= struct.calcsize(fmt):
            val, = struct.unpack(fmt, raw[:struct.calcsize(fmt)])
            out.append(f"    {label}: {decode_named_bits(val, bmap, width=width)}")

    out.append("  Historical Fault Bitmask (0x3054):")
    has_active_faults = False
    for slot in range(0x08):
        raw = sdo_read(sdo, 0x3054, slot)
        if raw and len(raw) == 4:
            mask = struct.unpack("<I", raw)[0]
            if slot in (0, 2):
                mask &= ~0x00000001
            elif slot == 7:
                mask &= ~0x80000000
            if mask != 0:
                has_active_faults = True
                out.append(f"    Slot 0x{slot:02X}: {decode_bitmask_32(mask, slot=slot)}")
    if not has_active_faults:
        out.append("    none")

    out.append("  Error Event Counters (0x3052):")
    found_err = False
    for pair in range(32):
        code_raw = sdo_read(sdo, 0x3052, pair * 2)
        if not code_raw:
            break
        if len(code_raw) >= 2 and code_raw[:2] != b"\x00\x00" and code_raw[:2] != b"\xff\xff":
            count = struct.unpack("<H", code_raw[:2])[0]
            ts_err_raw = sdo_read(sdo, 0x3052, pair * 2 + 1)
            ts_val = struct.unpack("<I", ts_err_raw[:4])[0] if (ts_err_raw and len(ts_err_raw) >= 4) else 0
            if ts_val == 0xFFFFFFFF:
                continue
            err_code = pair
            found_err = True
            uptime_s = ts_val / 1000.0
            out.append(
                f"    Code=0x{err_code:02X} ({err_code:3d}) | "
                f"Count={count:<4d} | Uptime={uptime_s:>10.1f}s | {get_error_name(err_code)}"
            )
    if not found_err:
        out.append("    none")

    out.append("")
    out.append("[4] PROTECTION & CONFIG THRESHOLDS (0x4001 .. 0x4010)")
    if sdo_read(sdo, 0x4001, 0x01) is None:
        wakeup_bms(sdo, attempts=3)
        if sdo_read(sdo, 0x4001, 0x01) is None:
            unlock_service_mode(sdo)

    thresholds = [
        (0x4001, 0x01, "<H", "OVP Level 1 [mV]"), (0x4001, 0x03, "<H", "OVP Level 1 Recovery [mV]"),
        (0x4001, 0x05, "<H", "OVP Level 2 [mV]"), (0x4001, 0x0F, "<H", "OVP Hardware / Max [mV]"),
        (0x4002, 0x01, "<H", "UVP Warning [mV]"), (0x4002, 0x07, "<H", "UVP Working Min [mV]"),
        (0x4002, 0x05, "<H", "UVP Cutoff [mV]"), (0x4002, 0x0D, "<H", "UVP Deep Discharge [mV]"),
        (0x400A, 0x01, "<H", "Balancing Start [mV]"), (0x400A, 0x02, "<H", "Balancing Delta [mV]"),
        (0x400C, 0x04, "<H", "Bal Min Cell Limit [mV]"),
        (0x4004, 0x01, "<b", "Over-Temp Level 1 [degC]"), (0x4004, 0x05, "<b", "Over-Temp Level 2 [degC]"),
        (0x4005, 0x01, "<b", "Under-Temp Level 1 [degC]"), (0x4005, 0x05, "<b", "Under-Temp Level 2 [degC]"),
        (0x4008, 0x01, "<H", "Current Limit #1"), (0x4009, 0x09, "<H", "Current Limit #2"),
        (0x400E, 0x01, "<B", "Active NodeID"), (0x4010, 0x01, "<B", "Config Profile Version"),
    ]
    for idx, sub, fmt, label in thresholds:
        raw = sdo_read(sdo, idx, sub)
        if raw and len(raw) >= struct.calcsize(fmt):
            val, = struct.unpack(fmt, raw[:struct.calcsize(fmt)])
            out.append(f"  {label:<28} (0x{idx:04X}:{sub:02X}) : {val}")

    out.append("")
    out.append(sep)
    return "\n".join(out)


def main():
    parser = argparse.ArgumentParser(description="BMZ 16S BMS Diagnostic, Maintenance & Balancing Tool")
    parser.add_argument("--channel", default="can0", help="SocketCAN interface (default: can0)")
    parser.add_argument("--node-id", type=int, default=1, help="BMS Node-ID 1..31 (default: 1)")
    parser.add_argument("--clear-errors", action="store_true", help="Clear BMS error logs in SPI Flash (0x3055:01)")
    parser.add_argument("--format-sec0", action="store_true", help="Format SPI Flash Sector 0 (0x3060:01=0x1234) and reboot")
    parser.add_argument("--reboot", action="store_true", help="Safely save state and reboot BMS (0x3025:03)")
    parser.add_argument("--service-mode", action="store_true", help="Send magic key 0xFAEFFEAF on CAN 0x700+NodeID")
    parser.add_argument("--bal-target", type=int, help="Start external balancing down to target mV via CAN 0x084")
    parser.add_argument("--bal-mask", type=lambda x: int(x, 0), default=0xFFFF, help="16-bit cell mask (default: 0xFFFF)")
    parser.add_argument("--bal-duration", type=int, default=0, help="Balance for N seconds, then stop (0 = send start and exit, BMS balances up to 2 hours)")
    parser.add_argument("--bal-stop", action="store_true", help="Stop external balancing via CAN 0x084")
    args = parser.parse_args()

    with bmz_session(channel=args.channel, node_id=args.node_id) as (network, sdo_client):
        print("Waking up BMS...")
        wakeup_bms(sdo_client, wait_cells=True)

        if args.service_mode:
            enter_service_mode(network, args.node_id)

        if args.clear_errors:
            print("Clearing error logs (0x3055:01) and waiting for SPI Flash erase...")
            if clear_bms_error_logs(sdo_client):
                print("Error logs cleared successfully.")
            else:
                print("Failed to communicate with BMS while clearing error logs.")

        if args.format_sec0:
            print("Formatting SPI Flash Sector 0 (0x3060:01 <- 0x1234)...")
            if format_flash_sector0(sdo_client):
                print("Sector 0 formatted. Rebooting BMS to apply clean defaults...")
                reboot_bms(sdo_client)
            else:
                print("Failed to format Sector 0.")
            return

        if args.bal_stop or args.bal_target is not None:
            run_external_balancing(
                sdo_client,
                node_id=args.node_id,
                target_mv=args.bal_target or 0,
                mask=args.bal_mask,
                duration_sec=args.bal_duration,
                stop=args.bal_stop,
            )
            return

        if args.reboot and not args.clear_errors:
            print("Sending safe reboot command (0x3025:03)...")
            if reboot_bms(sdo_client):
                print("BMS reboot initiated (saving counters to Flash and resetting MCU).")
            else:
                print("Failed to trigger BMS reboot.")
            return

        print("Reading diagnostics (~10-15s)...")
        colored_report = generate_full_report(sdo_client, use_color=True)
        print(colored_report)
        plain_report = re.sub(r"\x1b\[[0-9;]*m", "", colored_report)
        with open("bmz_report.txt", "w", encoding="utf-8") as f:
            f.write(plain_report + "\n")
        print("Saved report to 'bmz_report.txt'.")

        if args.reboot:
            print("Sending safe reboot command (0x3025:03)...")
            if reboot_bms(sdo_client):
                print("BMS reboot initiated (saving counters to Flash and resetting MCU).")
            else:
                print("Failed to trigger BMS reboot.")


if __name__ == "__main__":
    main()
