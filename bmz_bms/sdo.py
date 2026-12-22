"""CANopen SDO client and BMS control primitives."""

import queue
import struct
import time
import can
import canopen


def create_bmz_sdo(network: canopen.Network, node_id: int = 1) -> canopen.sdo.SdoClient:
    """Create and subscribe a BMZ SDO client (RX=0x480+id, TX=0x4C0+id)."""
    rx_cobid = 0x480 + (node_id & 0x1F)
    tx_cobid = 0x4C0 + (node_id & 0x1F)
    sdo_client = canopen.sdo.SdoClient(rx_cobid, tx_cobid, canopen.ObjectDictionary())
    sdo_client.network = network
    sdo_client.RESPONSE_TIMEOUT = 0.5
    network.subscribe(tx_cobid, sdo_client.on_response)
    return sdo_client


def flush_sdo_queue(sdo: canopen.sdo.SdoClient):
    """Drain any stale responses from the SDO receive queue."""
    while not sdo.responses.empty():
        try:
            sdo.responses.get_nowait()
        except queue.Empty:
            break


def sdo_read(sdo: canopen.sdo.SdoClient, index: int, sub: int, timeout: float = 0.5) -> bytes | None:
    """Read raw bytes from an SDO object with retries."""
    old_timeout = sdo.RESPONSE_TIMEOUT
    sdo.RESPONSE_TIMEOUT = timeout
    try:
        for attempt in range(3):
            flush_sdo_queue(sdo)
            try:
                raw = sdo.upload(index, sub)
                time.sleep(0.03)
                return raw
            except (canopen.SdoAbortedError, canopen.SdoCommunicationError):
                return None
            except can.CanOperationError:
                time.sleep(0.2 * (attempt + 1))
        return None
    finally:
        sdo.RESPONSE_TIMEOUT = old_timeout


def sdo_write(sdo: canopen.sdo.SdoClient, index: int, sub: int, data: bytes, timeout: float = 0.5) -> bool:
    """Write raw bytes to an SDO object."""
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
    """Read an unsigned 16-bit integer (or 8-bit fallback) via SDO."""
    raw = sdo_read(sdo, index, sub)
    if raw and len(raw) >= 2:
        return struct.unpack("<H", raw[:2])[0]
    if raw and len(raw) == 1:
        return raw[0]
    return None


def wakeup_bms(sdo: canopen.sdo.SdoClient, attempts: int = 5, wait_cells: bool = False) -> bool:
    """Wake up BMS via SDO polling and optionally wait for initial AFE cell scan."""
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


def enter_service_mode(network: canopen.Network, node_id: int = 1):
    """Send magic unlock frame on CAN 0x700+NodeID."""
    cob_id = 0x700 + (node_id & 0x1F)
    magic_payload = bytes([0xAF, 0xFE, 0xEF, 0xFA, 0x00, 0x00, 0x00, 0x00])
    network.send_message(cob_id, magic_payload)
    time.sleep(0.15)


def unlock_service_mode(sdo: canopen.sdo.SdoClient) -> bool:
    """Unlock service access via SDO 0x2230:01."""
    return sdo_write(sdo, 0x2230, 0x01, struct.pack("<I", 0x23482121))


def clear_bms_error_logs(sdo: canopen.sdo.SdoClient) -> bool:
    """Trigger SPI Flash error log erase (0x3052..0x3054) via SDO 0x3055:01."""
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
    """Format SPI Flash Sector 0 (0x3060:01 <- 0x1234) to reset persistent state latch."""
    ok = sdo_write(sdo, 0x3060, 0x01, struct.pack("<I", 0x1234), timeout=2.0)
    if ok:
        time.sleep(2.0)
    return ok


def reboot_bms(sdo: canopen.sdo.SdoClient) -> bool:
    """Safely save counters to Flash and trigger MCU reset via SDO 0x3025:03."""
    raw = sdo_read(sdo, 0x3025, 0x03, timeout=1.0)
    return raw is not None and len(raw) >= 1 and raw[0] == 1


def read_passport_block(sdo: canopen.sdo.SdoClient, index: int, subs: range) -> bytes:
    """Read multi-subindex ASCII/binary passport block from SPI Flash."""
    chunks = []
    for sub in subs:
        raw = sdo_read(sdo, index, sub, timeout=4.0)
        if raw is None:
            break
        chunks.append(raw)
        time.sleep(0.08)
    return b"".join(chunks)


def read_cells(sdo: canopen.sdo.SdoClient) -> list[tuple[int, int]]:
    """Read valid cell voltages (1500..4500 mV) from 0x2001:00..0F."""
    cells = []
    for sub in range(0x10):
        raw = sdo_read(sdo, 0x2001, sub)
        if raw and len(raw) >= 2:
            mv = struct.unpack("<H", raw[:2])[0]
            if 1500 <= mv <= 4500:
                cells.append((sub, mv))
    return cells


def read_balancing_mask(sdo: canopen.sdo.SdoClient) -> tuple[int, int]:
    """Return (bal_status, bal_mask_16bit) from 0x3070:0A and 0x2081:01..02."""
    bal_status = sdo_read_u16(sdo, 0x3070, 0x0A) or 0
    if (bal_status & 1) == 0:
        return bal_status, 0
    m1 = sdo_read_u16(sdo, 0x2081, 0x01) or 0
    m2 = sdo_read_u16(sdo, 0x2081, 0x02) or 0
    bal_mask = (m1 & 0xFF) | ((m2 & 0xFF) << 8)
    return bal_status, bal_mask
