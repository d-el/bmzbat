# BMZ 16S BMS — Diagnostic, Monitoring & Maintenance Utilities (`bmz_bms`)

A set of Python command-line utilities and a shared library for interacting with **BMZ** 16-series (16S) Battery Management Systems over a CAN bus (SocketCAN / CANopen).

Key features:
* Read comprehensive SDO diagnostics (device passport, 16-cell voltages, AFE/MCU status flags, historical fault bitmasks, error event counters, and protection thresholds) and export plain-text reports to `bmz_report.txt`.
* Control external cell balancing via CAN (`0x084`).
* Clear SPI Flash error logs, format persistent state Sector 0, and safely reboot the BMS microcontroller.
* Monitor live TPDO streams in real time for up to 16 battery packs with ANSI color-coded cell highlighting.

---

## Project Structure

* **`bmz_diag.py`** — Main CLI utility for full SDO diagnostics, maintenance operations, and external balancing control.
* **`bat.py`** — Real-time TPDO frame stream monitor for one or more BMZ batteries on the bus.
* **`bmz_core/`** — Shared core package:
  * `constants.py` — ANSI color definitions, firmware event/error dictionary (`BMZ_ERROR_CODES`), `0x3070` register bitmaps, and TPDO bit flags.
  * `sdo.py` — BMZ SDO client (`RX=0x480+id`, `TX=0x4C0+id`), BMS wakeup polling, service mode unlock, cell voltage reader, log clearing, and MCU reboot helpers.
  * `formatting.py` — Terminal cell grid formatters, bitmask decoders, and ANSI escape strippers.
  * `__init__.py` — Public API re-exports.
* **`.gitignore`** — Excludes generated diagnostic reports (`bmz_report*.txt`), logs, Python cache, virtual environments, and editor files from version control.

---

## Requirements & Setup

1. **Linux OS** with **SocketCAN** support and **Python 3.10+**.
2. Install required Python packages:
   ```bash
   pip install canopen python-can
   ```
3. Bring up the SocketCAN interface before running the tools (standard BMZ CAN bus bitrate is `500000` bps):
   ```bash
   sudo ip link set can0 up type can bitrate 500000
   ```

---

## 1. Diagnostics & Maintenance (`bmz_diag.py`)

The tool automatically wakes up the BMS (`wakeup_bms`), waits for the initial AFE cell scan, and executes the requested command.

### Full Diagnostic Report
Reads all diagnostic sections (device passport `0x1001..0x1010`, 16S cell voltages `0x2001`, pack current, temperature sensors, status registers `0x3070`, fault logs `0x3052`/`0x3054`, and thresholds `0x4001..0x4010`):
```bash
python3 bmz_diag.py --channel can0 --node-id 1
```
* Prints a color-coded report to the terminal and automatically saves a clean, ANSI-free copy to **`bmz_report.txt`** (ignored by Git via `.gitignore`).

### `bmz_diag.py` CLI Arguments

| Argument | Default | Description |
| :--- | :--- | :--- |
| `--channel` | `can0` | SocketCAN interface name (`can0`, `vcan0`, etc.). |
| `--node-id` | `1` | BMS Node-ID in range `1..31`. |
| `--service-mode` | `False` | Send magic unlock frame `AF FE EF FA 00 00 00 00` on `0x700 + NodeID`. |
| `--clear-errors` | `False` | Clear SPI Flash error logs (`0x3055:01`) and wait for flash erase (~2.5 s). |
| `--format-sec0` | `False` | Format SPI Flash Sector 0 (`0x3060:01 <- 0x1234`) to reset persistent fault latches and reboot. |
| `--reboot` | `False` | Save counters to Flash and safely reboot the MCU (`0x3025:03`). |
| `--bal-target <mV>` | — | Start external balancing down to target voltage (in mV) via CAN `0x084`. |
| `--bal-mask <hex/int>` | `0xFFFF` | 16-bit cell mask to balance (e.g., `0x00FF` for cells 1–8). |
| `--bal-duration <sec>` | `0` | Balance for N seconds, then stop (`0` = send the start command and exit, the BMS balances for up to 2 hours). |
| `--bal-stop` | `False` | Stop external balancing via CAN `0x084`. |

### Maintenance & Balancing Examples

**Clear error logs and reboot the BMS:**
```bash
python3 bmz_diag.py --node-id 1 --clear-errors --reboot
```

**Enter service mode and format Sector 0:**
```bash
python3 bmz_diag.py --node-id 1 --service-mode --format-sec0
```

**Balance all 16 cells down to 3600 mV for 60 seconds with live telemetry:**
```bash
python3 bmz_diag.py --node-id 1 --bal-target 3600 --bal-mask 0xFFFF --bal-duration 60
```

**Force stop external balancing:**
```bash
python3 bmz_diag.py --node-id 1 --bal-stop
```

---

## 2. Live TPDO Stream Monitor (`bat.py`)

Sets the CANopen network state to `OPERATIONAL`, automatically discovers up to 16 batteries on the bus (via `0x0C0 + NodeID` frames), and prints a live status line every second.

```bash
python3 bat.py -i can0
```

### Terminal Output Format
```text
[00]: redy  SW1   -12.50A SOC85% SOH100% 52.840V 24°C Δ8mV   Min[04]3301mV Max[12]3309mV (3304, ..., 3309, ...)
      STATUS -> FET:[DSG_FET,CHG_FET]
```

**Cell Color Legend:**
* **Yellow text on red background (`*`)** — Active balancing on cell.
* **Yellow** — Highest cell voltage (`Max`).
* **Cyan** — Lowest cell voltage (`Min`).
* **Green** — Normal cell voltage.

---

## BMZ CAN Identifier Map

BMZ firmware uses custom COB-ID offsets rather than standard CiA 301 defaults:

| Function | COB-ID Formula | Description |
| :--- | :--- | :--- |
| **External Balancing** | `0x084` | External balancing start/stop command frame |
| **TPDO Status / Prot** | `0x0C0 + id` | 32-bit protection flags, AFE diagnostics, and FET states |
| **TPDO Switch & Bal** | `0x100 + id` | Main switch state (`SW`) and 16-bit balancing mask |
| **TPDO Cell Min/Max** | `0x140 + id` | Lowest and highest cell voltage and the numbers of these cells |
| **TPDO Temp Min/Max** | `0x180 + id` | Lowest and highest temperature and the numbers of these sensors |
| **TPDO Current & SOC** | `0x1C0 + id` | Pack current (0.01 A), shunt error flag, and `SOC %` |
| **TPDO Cells 1..4** | `0x200 + id` | Cell 1–4 voltages (mV) |
| **TPDO Cells 5..8** | `0x240 + id` | Cell 5–8 voltages (mV) |
| **TPDO Cells 9..12** | `0x280 + id` | Cell 9–12 voltages (mV) |
| **TPDO Cells 13..16** | `0x2C0 + id` | Cell 13–16 voltages (mV) |
| **TPDO Temperatures** | `0x300 + id` | 6 temperature sensor readings (°C) |
| **TPDO Specs** | `0x380 + id` | Current limits (0.1 A) |
| **TPDO Pack V & SOH** | `0x3C0 + id` | Total pack voltage (mV) and `SOH %` |
| **SDO Request (RX)** | `0x480 + id` | SDO request from host to BMS |
| **SDO Response (TX)** | `0x4C0 + id` | SDO response from BMS to host |
| **TPDO Ready / Mode** | `0x6C0 + id` | Operating modes (`BAL_ON`, `STANDBY`, `SHUTDOWN`, `PRECHG_FET`) |
| **Service Unlock** | `0x700 + id` | Service mode unlock frame (`AF FE EF FA 00 00 00 00`) |
