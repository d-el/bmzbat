# BMZ 2500Wh 16S BMS — Reverse Engineering, Protocol & Tools (`bmz_bms`)

Complete technical documentation, connector pinouts, CANopen / SDO protocol specification, and Python utilities (`bat.py`, `bmz_diag.py`, `bmz_core`) for diagnostics, live telemetry monitoring, and cell balancing of **BMZ 2500Wh 16S** Battery Management Systems (PCB `216-003-02`) over SocketCAN.

---

## Table of Contents
1. [Hardware & Physical Layer](#1-hardware--physical-layer)
2. [CAN Setup & Project Structure](#2-can-setup--project-structure)
3. [CLI Utilities Guide (`bat.py` & `bmz_diag.py`)](#3-cli-utilities-guide-batpy--bmz_diagpy)
4. [CAN Identifier Map (COB-ID)](#4-can-identifier-map-cob-id)
5. [Telemetry Frame Layouts (TPDO)](#5-telemetry-frame-layouts-tpdo)
6. [Control Commands (Host → BMS)](#6-control-commands-host--bms)
7. [SDO Object Dictionary (`0x1000` .. `0x4010`)](#7-sdo-object-dictionary-0x1000--0x4010)
8. [Firmware Event & Error Code Reference (`BMZ_ERROR_CODES`)](#8-firmware-event--error-code-reference-bmz_error_codes)

---

## 1. Hardware & Physical Layer

* **Bus Bitrate:** `500,000 bps` (500 kbps).
* **Frame Format:** Standard 11-bit identifier (CAN 2.0A), **Little-Endian** (`<`) byte order.
* **Node Addressing (`Node-ID`):** Supports `1..31` (`id & 0x1F`), up to 16 battery packs on a single bus. Default `Node-ID = 1` (stored in `0x400E:01`).
* **Galvanic Isolation:** The `216-003-02` board uses an isolated CAN transceiver (`NSi1050D`) paired with an isolated DC-DC converter (`WE 510`). An external `+12V` power supply on the RJ45 connector is required to power the CAN transceiver.

### RJ45 CAN Connector Pinout

| Pin | Signal | Description |
| :--- | :--- | :--- |
| **1** | `CAN_H` | CAN High |
| **2** | `CAN_L` | CAN Low |
| **3** | — | Not connected / unused |
| **4** | `Vcc` | `+12V` (CAN transceiver driver power supply) |
| **5** | — | Not connected / unused |
| **6** | — | Not connected / unused |
| **7** | `GND` | Transceiver power ground |
| **8** | — | Not connected / unused |

<img src="Pictures/candriver.png" alt="BMZ 216-003-02 BMS PCB and Isolated CAN Driver" width="450" />

---

## 2. CAN Setup & Project Structure

### Bringing Up SocketCAN (Linux)

```bash
sudo ip link set can0 type can bitrate 500000
sudo ip link set can0 up
```

Once powered and supplied with `+12V` on the transceiver, the BMS broadcasts periodic TPDO telemetry frames across custom COB-IDs (for `Node-ID = 1`: `0x0C1`, `0x101`, `0x141`, `0x181`, `0x1C1`, `0x201`–`0x2C1`, `0x301`, `0x381`, `0x3C1`, `0x6C1`):

<img src="Pictures/can_frames.png" alt="BMZ CANopen Traffic Capture" width="750" />

### Repository Structure

* **`bat.py`** — Real-time console TPDO telemetry monitor (supports up to 16 battery packs simultaneously).
* **`bmz_diag.py`** — Full SDO diagnostic report generator, SPI Flash fault log reader/eraser, safe reboot tool, and external balancing controller.
* **`bmz_core/`** — Shared package containing protocol constants (`constants.py`), SDO primitives (`sdo.py`), and terminal formatting helpers (`formatting.py`).
* **`.gitignore`** — Excludes generated reports (`bmz_report*.txt`), logs, and Python cache artifacts.

---

## 3. CLI Utilities Guide (`bat.py` & `bmz_diag.py`)

### 3.1. Live Telemetry Monitor (`bat.py`)

```bash
sudo ip link set can0 type can bitrate 500000
sudo ip link set can0 up
./bat.py -i can0
```

**Decoded Output Example:**

```text
[00]: alarm SW1   -0.01A SOC92% SOH 99% 53.308V 26°C Δ1mV   Min[01]3331mV Max[04]3332mV (3331, 3331, ..., 3332)
      STATUS -> HVIL_OPEN/EXT_DIS FET:[ALL_OFF] MODE:[STANDBY] C_MM:[C1,C4]
```

<img src="Pictures/batpy.png" alt="Live TPDO Monitor Output with Decoded Status" width="750" />

* **Cell Color Legend:** **Yellow on red (`*`)** = active balancing; **Yellow** = highest cell voltage; **Cyan** = lowest cell voltage; **Green** = normal cell.

### 3.2. SDO Diagnostics, Maintenance & Balancing (`bmz_diag.py`)

* **Generate a full diagnostic report** (wakes up BMS, reads device passport, 16S cell voltages, `0x3070` status registers, `0x3052`/`0x3054` fault logs, and `0x4001..0x4010` thresholds; saves plain-text report to `bmz_report.txt`):
  ```bash
  python3 bmz_diag.py --channel can0 --node-id 1
  ```
  
  Output:
  
```
Waking up BMS...
Reading diagnostics (~10-15s)...
============================================================================
BMZ 16S BMS DIAGNOSTIC REPORT (2026-12-23 02:00:28)
============================================================================

[1] DEVICE PASSPORT, VERSIONS & SPI FLASH INFO (0x1000 .. 0x1015)
  Manufacturer (0x1001)     : 'BMZ Group' [42 4D 5A 20 47 72 6F 75 70 00 00 00 00 00 00 00]
  Model / PCB  (0x1002)     : '36999' [33 36 39 39 39 00 00 00 00 00 00 00 00 00 00 00]
  Batch / Ext  (0x1011)     : '61803100' [36 31 38 30 33 31 30 30 00 00 00 00 00 00 00 00]
  Serial ID    (0x1005)     : [00 A6 02 0C 00 00 00 81 01 01 01 01 02 02 02] (15B raw/BCD)
  FW Version   (0x1003:01)  : 1.01 (raw=101)
  Mfg Date     (0x1003:05)  : 1671325502 (2022-12-18 01:05:02 UTC)
  Prod Lot/ID  (0x1003:07)  : 393147
  Flash Sec 5 Timestamp     : 1671360481 (2022-12-18 10:48:01 UTC)

[2] LIVE TELEMETRY & 16S CELL VOLTAGES (0x2001 .. 0x2133)
  Detected Cells            : 16S
  Sum Cell Voltage          : 53214 mV (53.214 V)
  Min / Max / Delta         : 3325 mV / 3326 mV / 1 mV
  Balancing State / Mask    : state=0x00, mask=0x0000
  Cells [mV] (* = bal)      : C01:3326   C02:3326   C03:3325   C04:3326   C05:3326   C06:3326   C07:3326   C08:3326 
                              C09:3326   C10:3326   C11:3326   C12:3326   C13:3325   C14:3326   C15:3326   C16:3326 
  Battery Current (0x2061)  : -3 mA (-0.003 A)
  Temp Sensors (0x2031)     : T1:26C, T2:27C, T3:25C, T4:25C, T5:25C, T6:25C
  Pack V Limits (0x2023)    : 58400 mV max / 50400 mV min
  Current Calib (0x2133)    : gain 1.006 dsg / 1.004 chg

[3] POWER FETs, LIVE STATUS (0x3070) & FAULT LOGS (0x3011 .. 0x3054)
  Power FETs (0x3011)       : FET_CH1=1, FET_CH2=1, FET_CH3=1, SW_INHIBIT_1=0, SW_INHIBIT_2=0
  Live BMS Status & LED Lock Registers (0x3070):
    Prot/LED Lock (0x3070:01): 0x40000000 -> b30:External Interlock / HVIL Open (bit30)
    AFE1 Status   (0x3070:02): none (0x0000)
    AFE2 Status   (0x3070:03): none (0x0000)
    AFE3 Status   (0x3070:04): none (0x0000)
    AFE HW/Diag   (0x3070:05): none (0x00000000)
    MCU/CAN/ADC   (0x3070:06): none (0x0000)
    System SubSt  (0x3070:07): none (0x00)
    Master State  (0x3070:08): none (0x00)
  Historical Fault Bitmask (0x3054):
    none
  Error Event Counters (0x3052):
    none

[4] PROTECTION & CONFIG THRESHOLDS (0x4001 .. 0x4010)
  OVP Level 1 [mV]             (0x4001:01) : 3650
  OVP Level 1 Recovery [mV]    (0x4001:03) : 3640
  OVP Level 2 [mV]             (0x4001:05) : 3700
  OVP Hardware / Max [mV]      (0x4001:0F) : 3775
  UVP Warning [mV]             (0x4002:01) : 3150
  UVP Working Min [mV]         (0x4002:07) : 3000
  UVP Cutoff [mV]              (0x4002:05) : 2500
  UVP Deep Discharge [mV]      (0x4002:0D) : 2300
  Balancing Start [mV]         (0x400A:01) : 3450
  Balancing Delta [mV]         (0x400A:02) : 40
  Bal Min Cell Limit [mV]      (0x400C:04) : 3200
  Over-Temp Level 1 [degC]     (0x4004:01) : 54
  Over-Temp Level 2 [degC]     (0x4004:05) : 56
  Under-Temp Level 1 [degC]    (0x4005:01) : -14
  Under-Temp Level 2 [degC]    (0x4005:05) : -16
  Current Limit #1             (0x4008:01) : 29000
  Current Limit #2             (0x4009:09) : 40000
  Active NodeID                (0x400E:01) : 1
  Config Profile Version       (0x4010:01) : 5

============================================================================
Saved report to 'bmz_report.txt'.
```

* **Clear SPI Flash error logs (`0x3055:01`) and trigger safe reboot (`0x3025:03`):**
  
  ```bash
  python3 bmz_diag.py --node-id 1 --clear-errors --reboot
  ```
  
* **Enter service mode (`0x700 + id`) and format Sector 0 (`0x3060:01 <- 0x1234`):**
  ```bash
  python3 bmz_diag.py --node-id 1 --service-mode --format-sec0
  ```
  
* **Run external forced balancing (`0x084`) down to 3600 mV for 60 seconds:**
  ```bash
  python3 bmz_diag.py --node-id 1 --bal-target 3600 --bal-mask 0xFFFF --bal-duration 60
  ```
  
* **Stop external balancing:**
  ```bash
  python3 bmz_diag.py --node-id 1 --bal-stop
  ```

---

## 4. CAN Identifier Map (COB-ID)

BMZ firmware uses custom COB-ID offsets rather than standard CiA 301 defaults:

| COB-ID | Type | Direction | Purpose |
| :--- | :--- | :--- | :--- |
| `0x084` | Broadcast CMD | Host → BMS | External cell balancing control |
| `0x0C0 + id` | TPDO Status | BMS → Host | Alarm status, 32-bit protection mask, AFE diagnostics, and FET states |
| `0x100 + id` | TPDO Switch/Bal | BMS → Host | `c0x` status word, 16-bit active balancing mask, and main switch state |
| `0x140 + id` | TPDO Cell Min/Max | BMS → Host | Lowest and highest cell voltage and the numbers of these cells |
| `0x180 + id` | TPDO Temp Min/Max | BMS → Host | Lowest and highest temperature and the numbers of these sensors |
| `0x1C0 + id` | TPDO Current/SOC | BMS → Host | Pack current (`0.01 A` resolution), shunt error flag, and `SOC` (`%`) |
| `0x200 + id` | TPDO Cells 1..4 | BMS → Host | Cell voltages `C01..C04` (mV, `uint16`) |
| `0x240 + id` | TPDO Cells 5..8 | BMS → Host | Cell voltages `C05..C08` (mV, `uint16`) |
| `0x280 + id` | TPDO Cells 9..12 | BMS → Host | Cell voltages `C09..C12` (mV, `uint16`) |
| `0x2C0 + id` | TPDO Cells 13..16 | BMS → Host | Cell voltages `C13..C16` (mV, `uint16`) |
| `0x300 + id` | TPDO Temps | BMS → Host | 6 temperature sensor readings `T1..T6` (`int8`, °C) |
| `0x380 + id` | TPDO Specs | BMS → Host | Current limits (`0.1 A` resolution) |
| `0x3C0 + id` | TPDO Pack/SOH | BMS → Host | Total pack voltage (mV, `uint16`) and `SOH` (`%`) |
| `0x480 + id` | SDO Request (RX) | Host → BMS | Client SDO request (Object Dictionary read/write) |
| `0x4C0 + id` | SDO Response (TX) | BMS → Host | Server SDO response from BMS |
| `0x6C0 + id` | TPDO Ready/Mode | BMS → Host | Operating mode flags and system error flags |
| `0x700 + id` | Service Unlock | Host → BMS | Magic unlock frame to enter service mode |

---

## 5. Telemetry Frame Layouts (TPDO)

### 5.1. `0x0C0 + id` — Master Status, Protections & FET States (8 bytes)
Unpack format: `<IHBB`

| Bytes | Type | Field | Description |
| :--- | :--- | :--- | :--- |
| `0..3` | `uint32` | `prot_word_080` | Active protection bitmask. Bit `0` (`data[0] & 0x01`) indicates no-alarm state (`0` = `alarm`, `1` = normal). It is set only if both `prot_word_080` and `afe_word_080` have no active flags, so an alarm may be caused by `afe_word_080` alone. |
| `4..5` | `uint16` | `afe_word_080` | AFE diagnostic status word (`AFE_DIAG:0xXXXX`). |
| `6` | `uint8` | `crit_byte_080` | AFE critical fault byte (`AFE_CRIT:0xXX`). |
| `7` | `uint8` | `fet_byte_080` | Power FET and contactor state bitmask. |

* **Protection Flags `prot_word_080` (bytes 0..3):**
  * `bit 1`: `OVP_L1` | `bit 2`: `OVP_L2` | `bit 3`: `OVP_CRIT` (Cell Over-Voltage)
  * `bit 4`: `UVP_L1` | `bit 5`: `UVP_L2` | `bit 6`: `UVP_DEEP` (Cell Under-Voltage)
  * `bit 7`: `PACK_OVP` | `bit 8`: `PACK_UVP` (Total Pack Over/Under-Voltage)
  * `bit 9`: `CHG_OTP_CRIT` | `bit 10`: `DSG_OTP_CRIT` (Critical Charge/Discharge Over-Temperature)
  * `bit 11`: `CHG_OTP_L1` | `bit 12`: `DSG_OTP_L1` | `bit 13`: `CHG_OTP_L2` | `bit 14`: `DSG_OTP_L2`
  * `bit 15`: `CHG_UTP_L1` | `bit 16`: `DSG_UTP_L1` | `bit 17`: `CHG_UTP_L2` | `bit 18`: `DSG_UTP_L2`
  * `bit 19`: `DOC_L1` | `bit 20`: `COC_L1` | `bit 21`: `DOC_L2` | `bit 22`: `COC_L2` (Discharge/Charge Over-Current)
  * `bit 23`: `DSC_SHORT` | `bit 24`: `CHG_SHORT` (Short-Circuit)
  * `bit 26`: `CELL_IMBAL` (Cell Voltage Imbalance)
  * `bit 27`: `TEMP_DELTA_L1` | `bit 28`: `TEMP_DELTA_L2` (Temperature Sensor Delta)
  * `bit 31`: `HVIL_OPEN/EXT_DIS` (HVIL Interlock Open / External Disable)

* **Power FET Flags `fet_byte_080` (byte 7):**
  * `bit 0`: `DSG_FET` (Discharge MOSFET) | `bit 1`: `CHG_FET` (Charge MOSFET)
  * `bit 2`: `AUX_PRECHG` (Auxiliary Precharge) | `bit 3`: `BAL_ACTIVE` (Balancing Active)
  * `bit 4`: `CONT_CH0` (Contactor Channel 0) | `bit 5`: `FAULT_LATCH` (Fault Latch Active)
  * `bit 6`: `PRECHG_OK` (Precharge Complete) | `bit 7`: `CONT_CH1` (Contactor Channel 1)

### 5.2. `0x100 + id` — Main Switch & Balancing Mask (8 bytes)
Unpack format: `<H1xHb1x`

| Bytes | Type | Field | Description |
| :--- | :--- | :--- | :--- |
| `0..1` | `uint16` | `status_c0x` | Status word `c0x` |
| `2` | `uint8` | — | Reserved |
| `3..4` | `uint16` | `bal` | 16-bit active cell balancing mask (`bit 0` = C01 .. `bit 15` = C16) |
| `5` | `int8` | `main_switch` | Main switch state (`SW0` / `SW1`) |
| `6..7` | — | — | Reserved |

### 5.3. `0x140 + id` — Cell Voltage Min/Max (8 bytes)
Unpack format: `<HHHBB`

| Bytes | Type | Field | Description |
| :--- | :--- | :--- | :--- |
| `0..1` | `uint16` | `cell_min` | Lowest cell voltage in mV (`val & 0x3FFF`); `bit 15` = balancing is active |
| `2..3` | `uint16` | `cell_max` | Highest cell voltage in mV (`val & 0x3FFF`); `bit 15` = balancing is active |
| `4..5` | `uint16` | `status10x` | Bitmask of two cells, the lowest and the highest one (`bit 0` = C01 .. `bit 15` = C16) |
| `6` | `uint8` | — | Message counter |
| `7` | `uint8` | — | Checksum |

> `bat.py` prints this mask as `C_MM:[C1,C4]`.

### 5.4. `0x180 + id` — Temperature Min/Max (8 bytes)
Unpack format: `<bBbBHBB`

| Bytes | Type | Field | Description |
| :--- | :--- | :--- | :--- |
| `0` | `int8` | `temp_min` | Lowest temperature (°C) |
| `1` | `uint8` | — | Status of `temp_min` (`0` in normal state) |
| `2` | `int8` | `temp_max` | Highest temperature (°C) |
| `3` | `uint8` | — | Status of `temp_max` (`0` in normal state) |
| `4..5` | `uint16` | — | Bitmask of two sensors, the coldest and the hottest one (`bit 0` = T1 .. `bit 5` = T6) |
| `6` | `uint8` | — | Message counter |
| `7` | `uint8` | — | Checksum |

### 5.5. `0x1C0 + id` — Pack Current & State of Charge (6+ bytes)
Unpack format: `<hB2xB`

| Bytes | Type | Field | Description |
| :--- | :--- | :--- | :--- |
| `0..1` | `int16` | `raw_i16` | Signed pack current in `0.01 A` units (`I [A] = raw_i16 / 100.0`; `-` discharge, `+` charge) |
| `2` | `uint8` | `flags_b2` | Current sense flags: `bit 0` = `CUR_SENS_ERR` (current shunt fault) |
| `3..4` | — | — | Reserved |
| `5` | `uint8` | `soc` | State of Charge `SOC` (`0..100 %`) |

### 5.6. `0x200 + id` .. `0x2C0 + id` — 16S Cell Voltages (8 bytes each)
Unpack format per frame: `<4H` (4 cells × 2 bytes, `val & 0x3FFF` is the voltage in mV, `val >> 14` is the cell status: `0` = normal, `1` = measurement is not valid, `2` = balancing is active):

* `0x200 + id`: Cells `C01..C04`
* `0x240 + id`: Cells `C05..C08`
* `0x280 + id`: Cells `C09..C12`
* `0x2C0 + id`: Cells `C13..C16`

### 5.7. `0x300 + id` — Temperature Sensors (8 bytes)
Unpack format: `<6b2x`

* Bytes `0..5` (`int8`): Readings from 6 temperature sensors `T1..T6` in degrees Celsius (°C).
* Bytes `6..7`: Reserved.

### 5.8. `0x380 + id` — Current Limits (8 bytes)
Unpack format: `<H6x`

* Bytes `0..1` (`uint16`): Current limit (`spec_current`) in `0.1 A` units, use `val & 0x0FFF`.
* Bytes `2..5`: The layout depends on the firmware. In `5.1.45` bytes `0..5` are four 12-bit fields in `0.1 A` units: two current limits, then the actual and the averaged pack current. In the bus capture above the second limit takes the whole bytes `2..3` instead.
* Byte `6`: Message counter. Byte `7`: Checksum.

### 5.9. `0x3C0 + id` — Total Pack Voltage & SOH (8 bytes)
Unpack format: `<H3xB2x`

| Bytes | Type | Field | Description |
| :--- | :--- | :--- | :--- |
| `0..1` | `uint16` | `voltage` | Total pack voltage in mV (`V = voltage / 1000.0`) |
| `2..4` | — | — | Reserved |
| `5` | `uint8` | `soh` | State of Health `SOH` (`0..100 %`) |
| `6..7` | — | — | Reserved |

### 5.10. `0x6C0 + id` — Operating Mode (8 bytes)
Unpack format: `<4xBBBB`

| Bytes | Type | Field | Description |
| :--- | :--- | :--- | :--- |
| `0..3` | — | — | Two internal state words (big-endian), not decoded |
| `4` | `uint8` | `b4_680` | Independent mode flags, several of them may be set at once:<br>`bit 0`: `BAL_ON`, `bit 1`: `STANDBY`, `bit 2`: `SHUTDOWN`, `bit 3`: `PRECHG_FET`, `bit 4`: `CHG_SENS_ERR` |
| `5..6` | `uint8` | `b5_680`, `b6_680` | Auxiliary status flags (`bits 0..2` of each byte) |
| `7` | `uint8` | `b7_680` | System error flags (`bits 0..5`), not an error code |

> The states `busy` / `nc` / `redy` of `bat.py` are the values `0` / `1` / `2` of byte 4, i.e. no flags, `BAL_ON` and `STANDBY`.

---

## 6. Control Commands (Host → BMS)

### 6.1. BMS Wakeup Sequence
When the BMS is in sleep/standby mode, it wakes up upon receiving SDO traffic. Standard wakeup procedure: poll SDO Upload on `0x1000:01` every `150 ms` until a response is received, then poll `0x2001:00` until valid cell voltages (`1500..4500 mV`) are reported by the AFE.

### 6.2. Entering Service Mode (Service Unlock)
Two unlock mechanisms are supported:

1. **CAN Unlock Frame on `0x700 + id`:** Send 8 bytes `AF FE EF FA 00 00 00 00`.
2. **SDO Service Key:** Write `uint32` value `0x23482121` (bytes: `21 21 48 23`) to object **`0x2230:01`**.

### 6.3. External Cell Balancing (`0x084`)
External forced balancing is controlled by sending an 8-byte frame to COB-ID **`0x084`** (pack format `<BBHHBB`):

| Byte | Type | Field | Description |
| :--- | :--- | :--- | :--- |
| `0` | `uint8` | `node_id` | Target BMS Node-ID, `0` = all batteries |
| `1` | `uint8` | `cmd` | Command key in the low nibble (`cmd & 0x0F`): **`2`** = start, **`1`** = stop |
| `2..3` | `uint16` | `target_mv` | Target cell voltage in mV (set to `0` on stop) |
| `4..5` | `uint16` | `mask` | 16-bit cell mask (`0xFFFF` = all 16 cells; set to `0` on stop) |
| `6..7` | `uint16` | `reserved` | `0x0000` |

The keys are constants of the firmware configuration, the same in all its profiles. They are not available by SDO: objects `0x4002:05..08` do not contain them.

**The start command is accepted if** the target is not less than `3400` mV and is greater than the balancing minimum cell limit `0x400C:04`:

| Firmware profile | `0x400C:04` | Lowest accepted target | A cell is discharged above |
| :--- | :--- | :--- | :--- |
| `1`, `2`, `4`, `6`, `7`, `255` | `3400` mV | **`3401` mV** | target + `10` mV |
| `3` | `3500` mV | **`3501` mV** | target + `15` mV |
| `5`, `8` | `3506` mV | **`3507` mV** | target + `15` mV |

The cell threshold also rises by `0.33` mV per ampere of the pack current. Cells at or below `3350` mV are never discharged.

**Balancing does not run if:**
* the lowest temperature is `10` °C or less;
* the pack is discharged with `1 A` or more (in profiles `6` and `7` a charge current is required);
* some of the protections are active.

**Notes:**
* After one start command the BMS balances for up to 2 hours by itself, even if the host is disconnected. Always send the stop command.
* A new target is ignored while external balancing is running: send stop first, then start.
* Re-transmit the start command periodically (e.g., every `2.0 s`) to continue after the 2 hour limit.
* Every third cell is discharged at a time, the group changes every 3 s, so the active balancing mask changes too.

> These values are taken from the firmware image `20240521_Unified_5p1p45`, its profiles are for cells with a 4.12–4.15 V limit. The limits of other firmware versions, e.g. for LFP packs, may be different.

---

## 7. SDO Object Dictionary (`0x1000` .. `0x4010`)

SDO communication uses `RX = 0x480 + id` (Client → BMS) and `TX = 0x4C0 + id` (BMS → Client).

### 7.1. Device Passport & SPI Flash Metadata (`0x1000` .. `0x1011`)

| Index | SubIndex | Type | Description |
| :--- | :--- | :--- | :--- |
| `0x1000` | `0x01` | — | Communication ping / wakeup register |
| `0x1001` | `0x01..0x04` | `ASCII/Raw` | Manufacturer name block |
| `0x1002` | `0x02..0x05` | `ASCII/Raw` | Model / PCB revision block |
| `0x1003` | `0x01` | `uint16` | Firmware version (scaled by `100`, e.g., `105` -> `1.05`) |
| `0x1003` | `0x05` | `uint32` | Manufacturing date (Unix Timestamp UTC) |
| `0x1003` | `0x07` | `uint32` | Production Lot / Batch ID |
| `0x1005` | `0x01..0x04` | `ASCII/Raw` | Battery Serial ID block |
| `0x1010` | `0x01` | `uint32` | SPI Flash Sector 5 timestamp (Unix Timestamp UTC) |
| `0x1011` | `0x02..0x05` | `ASCII/Raw` | Extended batch / assembly identifier block |

### 7.2. Live Telemetry (`0x2001` .. `0x2230`)

| Index | SubIndex | Type | Description |
| :--- | :--- | :--- | :--- |
| `0x2001` | `0x00..0x0F` | `uint16` | Cell voltages `C01..C16` in mV (valid range `1500..4500`) |
| `0x2023` | `0x01`, `0x02` | `uint32` | Pack voltage limits, the highest and the lowest one (mV). Constants of the pack configuration (`16 × 3650` and `16 × 3150` mV), not counters. BMS does not report its capacity |
| `0x2031` | `0x00` | `int8[4]` | Temperature sensors `T1..T4` (°C) |
| `0x2031` | `0x01` | `int8[2]` | Temperature sensors `T5..T6` (°C) |
| `0x2061` | `0x01` | `int32` | Pack current in milliamperes (mA) |
| `0x2081` | `0x01` | `uint8` | Balancing mask low byte (Cells 1–8) |
| `0x2081` | `0x02` | `uint8` | Balancing mask high byte (Cells 9–16) |
| `0x2133` | `0x01`, `0x02` | `uint32` | Pack current calibration gains in `1/1000`: discharge (`0x01`) and charge (`0x02`), valid range `850..1150` |
| `0x2133` | `0x03` | `int32` | Pack current calibration offset in mA, valid range `-3600..3600`: `I = (raw - offset) * gain / 1000`. If any of the three values is out of range, no calibration is applied |
| `0x2230` | `0x01` | `uint32` (W) | Service mode unlock key (`0x23482121`) |

### 7.3. Status Registers, Power FETs, Fault Logs & Maintenance (`0x3011` .. `0x3070`)

| Index | SubIndex | Type | Description |
| :--- | :--- | :--- | :--- |
| `0x3011` | `0x01..0x03` | `uint8` | Power FET states: `FET_CH1`, `FET_CH2`, `FET_CH3` |
| `0x3011` | `0x04..0x05` | `uint8` | Software inhibit flags: `SW_INHIBIT_1`, `SW_INHIBIT_2` |
| `0x3025` | `0x03` | `uint8` (R) | **Safe BMS Reboot:** SDO Upload saves counters to Flash and triggers MCU reset (returns `1`) |
| `0x3052` | `0x00..0x3F` | `uint16` / `uint32` | **Error Event Counters (32 pairs):**<br>• Even `sub = pair * 2` (`uint16`): occurrence count for event `pair`<br>• Odd `sub = pair * 2 + 1` (`uint32`): timestamp of last occurrence (uptime in ms) |
| `0x3054` | `0x00..0x07` | `uint32` | **Historical Fault Bitmask (8 slots × 32 bits):**<br>Error code = `slot * 32 + bit`. Reserved masked bits: `slot 0/2 bit 0`, `slot 7 bit 31`. |
| `0x3055` | `0x01` | — (R) | **Clear Error Logs (`0x3052..0x3054`):** SDO Upload triggers SPI Flash erase (~2.5 s) |
| `0x3060` | `0x01` | `uint32` (W) | **Format SPI Flash Sector 0:** Writing `0x1234` clears persistent state latches (~2.0 s) |
| `0x3070` | `0x01` | `uint32` | Protection & LED Lock register |
| `0x3070` | `0x02..0x04` | `uint16` | `AFE1`, `AFE2`, `AFE3` chip status registers |
| `0x3070` | `0x05` | `uint32` | AFE hardware & diagnostic flags |
| `0x3070` | `0x06` | `uint16` | MCU ADC, CAN controller & timer flags |
| `0x3070` | `0x07` | `uint8` | System SubState |
| `0x3070` | `0x08` | `uint8` | Master BMS State |
| `0x3070` | `0x0A` | `uint16` | Balancing status (`bit 0 == 1` indicates active balancing) |

#### Bit Definitions for `0x3070`
* **`0x3070:01` (Prot/LED Lock):** `b0` Charge Inhibit, `b1` Discharge Inhibit, `b2` Charge FET Fault, `b3` Discharge FET Fault, `b4/b5` Cell Imbalance L1/L2, `b6..b12` temperature protections, `b13` AFE Temp Sensor Fault, `b14/b15` Over-Current L2, `b16` Contactor Error, `b17` AFE Secondary Prot, `b19` AFE Comms/WDT, `b24` System Fault Latch, `b25` Precharge Weld, `b26` Pack Voltage Mismatch, `b27` AFE Safety Fault, `b28` MCU Safety Fault, `b29` CAN Timeout, `b30` HVIL Open, `b31` Emergency Shutdown.
* **`0x3070:05` (AFE HW/Diag):** `b0` OV, `b1` UV, `b2` COC, `b3` DOC, `b4` DSC, `b5` HW Short, `b6` Internal OT, `b7` Open-Wire, `b8` CHG FET, `b9` DSG FET, `b10` Precharge, `b11` Balance Fault, `b12` EEPROM/CRC, `b13` VTEMP Fault, `b14` Regulator, `b15` WDT, `b16` Comm, `b17..b23` AFE self-test failures.
* **`0x3070:06` (MCU/CAN/ADC):** `b0` ADC Pack V, `b1` ADC Shunt, `b2` ADC Vref, `b3` ADC Temp, `b4` CAN RX Watchdog (No CAN Master), `b5` CAN Bus-Off, `b8` AFE SPI Timeout, `b9` SPI Flash Busy/Err, `b10` RTC Unsynced, `b11` HW Emergency Input.
* **`0x3070:08` (Master State):** `b0` Charge Blocked, `b1` Discharge Blocked, `b2` Precharge Active/Fault, `b3` Warning Level, `b4` Protection Cutoff, `b5` Critical Fault Latch, `b6` Service Mode Active, `b7` Sleep/Standby Pending.

### 7.4. Protection Thresholds & Profile Configuration (`0x4001` .. `0x4010`)

| Index | SubIndex | Type | Description |
| :--- | :--- | :--- | :--- |
| `0x4001` | `0x01` | `uint16` | Cell Over-Voltage OVP Level 1 (mV) |
| `0x4001` | `0x03` | `uint16` | OVP Level 1 Recovery (mV) |
| `0x4001` | `0x05` | `uint16` | OVP Level 2 Cutoff (mV) |
| `0x4001` | `0x0F` | `uint16` | Hardware / Max OVP Threshold (mV) |
| `0x4002` | `0x01` | `uint16` | Cell Under-Voltage UVP Warning (mV) |
| `0x4002` | `0x03` | `uint16` | Under-voltage protection threshold (mV), purpose is not identified |
| `0x4002` | `0x05` | `uint16` | UVP Cutoff (mV) |
| `0x4002` | `0x06` | `uint16` | Not identified (`500` in the firmware profiles, probably a delay) |
| `0x4002` | `0x07` | `uint16` | UVP Working Min (mV) |
| `0x4002` | `0x08` | `uint16` | Not identified (`5000` in the firmware profiles, probably a delay) |
| `0x4002` | `0x0D` | `uint16` | UVP Deep Discharge Cutoff (mV) |
| `0x4004` | `0x01`, `0x05` | `int8` | Over-Temperature Level 1 / Level 2 (°C) |
| `0x4005` | `0x01`, `0x05` | `int8` | Under-Temperature Level 1 / Level 2 (°C) |
| `0x4008` | `0x01` | `uint16` | Current Limit #1 |
| `0x4009` | `0x09` | `uint16` | Current Limit #2 |
| `0x400A` | `0x01` | `uint16` | Internal Balancing Start Voltage (mV) |
| `0x400A` | `0x02` | `uint16` | Internal Balancing Delta Threshold (mV) |
| `0x400C` | `0x04` | `uint16` | Balancing Minimum Cell Limit (mV). The target of external balancing must be greater than it, see 6.3 |
| `0x400E` | `0x01` | `uint8` | Active BMS `Node-ID` |
| `0x4010` | `0x01` | `uint8` | Configuration Profile Version |

---

## 8. Firmware Event & Error Code Reference (`BMZ_ERROR_CODES`)

Used in `0x3052` event counters and `0x3054` historical fault bitmasks:

| Code | Description | Code | Description |
| :--- | :--- | :--- | :--- |
| `0x0A` | Cell Under-Voltage L1 (UVP Warning) | `0x52` | CAN Error Passive |
| `0x0B` | Cell Under-Voltage L2 (UVP Cutoff) | `0x53` | CAN Bus-Off |
| `0x0C` | Cell Under-Voltage Critical (Deep Discharge) | `0x57`..`0x5A` | CAN Stuff / Form / ACK / Bit-CRC Error |
| `0x0F` | Cell Over-Voltage L1 (OVP Warning) | `0x5B` | CAN RX Watchdog / Message Timeout |
| `0x10` | Cell Over-Voltage L2 (OVP Cutoff) | `0x64`..`0x69` | AFE HW Fault: OV / UV / COC / DOC / DSC / Short |
| `0x11` | Cell Over-Voltage Critical (HW/Max) | `0x6A` | AFE HW Fault: Internal Over-Temperature |
| `0x15` | Pack Under-Voltage (Total V Low) | `0x6B` | AFE HW Fault: Open-Wire / Cell Tap Fault |
| `0x16`..`0x17` | Pack Voltage Sensor / Drift Warning & Cutoff | `0x6E`..`0x6F` | AFE Status: Charge / Discharge FET Fail |
| `0x18`..`0x19` | Battery Standby / Precharge Init Event | `0x70`..`0x71` | AFE Status: Precharge / Cell Balance Fault |
| `0x1A` | Pack Over-Voltage (Total V High) | `0x72`..`0x74` | AFE Status: EEPROM CRC / VTEMP / V3P3 Fault |
| `0x1B` | System Operating Mode / State Change | `0x76`..`0x77` | AFE Status: Watchdog / Communication Fault |
| `0x1E`..`0x1F` | Discharge Over-Current L1 / L2 (DOC) | `0x91`..`0x93` | AFE SPI Scan / Temp / Aux Read Fault |
| `0x21` | Discharge Short-Circuit / Fast OC (DSC) | `0x99`..`0xA3` | AFE Diagnostic Self-Tests Failed |
| `0x23`, `0x26` | Charge Over-Current L1 / L2 (COC) | `0xB4`..`0xB6` | MCU Safety: Clock / CPU Reg / Stack Fault |
| `0x28`..`0x2A` | Charge Over-Temperature L1 / L2 / Critical | `0xB7`..`0xB9` | MCU Safety: SRAM March-C / Parity / Flash CRC32 |
| `0x2B`..`0x2C` | Charge Under-Temperature L1 / L2 | `0xBA`..`0xBC` | MCU Safety: Program Flow / Periph / WDT Seq |
| `0x2E`..`0x2F` | Discharge Over-Temperature L1 / L2 | `0xD2`..`0xD3` | RTOS / MPU Fault: Access / Memory Violation |
| `0x31`..`0x32` | Discharge Under-Temperature L1 / L2 | `0x37`..`0x38` | Cell Voltage Imbalance L1 / L2 |
| `0x33` | PCB / MOSFET Over-Temperature | `0x3A`..`0x3B` | Pack vs Sum-of-Cells Voltage Mismatch L1 / L2 |
| `0x34`..`0x35` | Temperature Sensor Delta L1 / L2 | `0x42`..`0x44` | MCU ADC Fault: Pack V / Current Shunt / Vref |
| `0x50`..`0x51` | CAN Controller Error Status 0 / Warning | — | — |
