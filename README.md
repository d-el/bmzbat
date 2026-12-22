# Reverse Engineering BMZ 2500Wh 16S BMS (`bmz_bms`)

Hardware pinout, CAN bus reverse engineering notes, and Python utilities (`bmz_diag.py`, `bat.py`, and `bmz_core`) for diagnostics, live TPDO monitoring, maintenance, and cell balancing of **BMZ 2500Wh 16S** Battery Management Systems (PCB `216-003-02`).

> For detailed CLI flags, SDO object maps, and maintenance commands, see the full utility manual or the [CLI Usage & Reference](#cli-utilities--usage) section below.

---

## Hardware & Pinout

### RJ45 CAN Connector Pinout

| Pin | Signal | Notes |
| :--- | :--- | :--- |
| **1** | `CAN_H` | CAN High |
| **2** | `CAN_L` | CAN Low |
| **3** | — | Not connected / unused |
| **4** | `Vcc` | `+12V` CAN transceiver / driver power supply |
| **5** | — | Not connected / unused |
| **6** | — | Not connected / unused |
| **7** | `GND` | Ground |
| **8** | — | Not connected / unused |

### BMS Board & Isolated CAN Transceiver (`216-003-02`)
The BMZ BMS (`216-003-02`) uses an isolated CAN transceiver (`NSi1050D` with isolated DC-DC converter `WE 510`) powered externally via Pin 4 (`+12V`) and Pin 7 (`GND`) on the dual RJ45 ports:

<img src="Pictures/candriver.png" alt="BMZ 216-003-02 BMS PCB and Isolated CAN Driver" width="450" />

---

## CAN Bus Setup

Configure the SocketCAN interface at **500 kbps** and bring it up:

```bash
sudo ip link set can0 type can bitrate 500000
sudo ip link set can0 up
```

### Live CAN Traffic Overview
Once powered and connected, the BMS broadcasts periodic TPDO telemetry frames across custom COB-IDs (`0x0C1`, `0x101`, `0x141`, `0x181`, `0x1C1`, `0x201`–`0x2C1`, `0x301`, `0x381`, `0x3C1`, `0x6C1` for `Node-ID = 1`):

<img src="Pictures/can_frames.png" alt="BMZ CANopen Traffic Capture" width="750" />

---

## CLI Utilities & Usage

### Project Structure
* **`bat.py`** — Real-time TPDO stream monitor for up to 16 battery packs on the bus.
* **`bmz_diag.py`** — Full SDO diagnostic report generator, SPI Flash maintenance tool, and external balancing controller.
* **`bmz_core/`** — Shared protocol constants (`constants.py`), SDO primitives (`sdo.py`), and terminal formatting helpers (`formatting.py`).
* **`.gitignore`** — Excludes generated reports (`bmz_report*.txt`), logs, and Python cache files.

---

### 1. Live TPDO Telemetry Monitor (`bat.py`)

Run the real-time stream monitor:
```bash
./bat.py -i can0
```

**Decoded Output Example (`bat.py` v1.1 with status & bitmask decoding):**
```text
[00]: alarm SW1   -0.01A SOC92% SOH 99% 53.308V 26°C Δ1mV   Min[01]3331mV Max[04]3332mV (3331, 3331, ..., 3332)
      STATUS -> HVIL_OPEN/EXT_DIS FET:[ALL_OFF] MODE:[STANDBY] T_MM:[T1,T3]
```

<img src="Pictures/output.png" alt="Live TPDO Monitor Output with Decoded Status" width="750" />

* **Color legend:** **Yellow on red (`*`)** = active balancing; **Yellow** = max cell; **Cyan** = min cell; **Green** = normal cell.

---

### 2. Full SDO Diagnostics, Maintenance & Balancing (`bmz_diag.py`)

Run full SDO diagnostics (wakes up BMS, reads passport, 16S voltages, `0x3070` status registers, `0x3052`/`0x3054` fault logs, and `0x4001..0x4010` thresholds; saves plain-text output to `bmz_report.txt`):
```bash
python3 bmz_diag.py --channel can0 --node-id 1
```

#### Common Maintenance & Balancing Commands
* **Clear SPI Flash error logs (`0x3055:01`) and reboot (`0x3025:03`):**
  ```bash
  python3 bmz_diag.py --node-id 1 --clear-errors --reboot
  ```
* **Enter service mode (`0x700 + id`) and format Sector 0 (`0x3060:01 <- 0x1234`):**
  ```bash
  python3 bmz_diag.py --node-id 1 --service-mode --format-sec0
  ```
* **Run external balancing (`0x084`) down to 3600 mV for 60 seconds:**
  ```bash
  python3 bmz_diag.py --node-id 1 --bal-target 3600 --bal-mask 0xFFFF --bal-duration 60
  ```
* **Stop external balancing:**
  ```bash
  python3 bmz_diag.py --node-id 1 --bal-stop
  ```

---

## BMZ CAN Identifier Map

| Function | COB-ID Formula | Description |
| :--- | :--- | :--- |
| **External Balancing** | `0x084` | External balancing start/stop command frame |
| **TPDO Status / Prot** | `0x0C0 + id` | 32-bit protection flags, AFE diagnostics, and FET states |
| **TPDO Switch & Bal** | `0x100 + id` | Main switch state (`SW`) and 16-bit balancing mask |
| **TPDO Min/Max Status** | `0x140 + id` | Temperature sensor status and min/max indicators |
| **TPDO Current & SOC** | `0x1C0 + id` | Pack current (0.01 A), shunt error flag, and `SOC %` |
| **TPDO Cells 1..4** | `0x200 + id` | Cell 1–4 voltages (mV) |
| **TPDO Cells 5..8** | `0x240 + id` | Cell 5–8 voltages (mV) |
| **TPDO Cells 9..12** | `0x280 + id` | Cell 9–12 voltages (mV) |
| **TPDO Cells 13..16** | `0x2C0 + id` | Cell 13–16 voltages (mV) |
| **TPDO Temperatures** | `0x300 + id` | 6 temperature sensor readings (°C) |
| **TPDO Specs** | `0x380 + id` | Rated specification current |
| **TPDO Pack V & SOH** | `0x3C0 + id` | Total pack voltage (mV) and `SOH %` |
| **SDO Request (RX)** | `0x480 + id` | SDO request from host to BMS |
| **SDO Response (TX)** | `0x4C0 + id` | SDO response from BMS to host |
| **TPDO Ready / Mode** | `0x6C0 + id` | Operating modes (`BAL_ON`, `STANDBY`, `SHUTDOWN`, `PRECHG_FET`) |
| **Service Unlock** | `0x700 + id` | Service mode unlock frame (`AF FE EF FA 00 00 00 00`) |
