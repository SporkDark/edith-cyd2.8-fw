# E.D.I.T.H. Open Firmware (`CLASSIC` + `RING`)

Open-source ESP32 **OBD-II gauge dashboard** firmware featuring the **`RING`** and **`CLASSIC`** drive layouts, custom color themes, Bluetooth Classic **ELM327** support, live graphs, DTC diagnostics, and an optional **4-channel CSV data logger** (`RPM / TPS / MAF / Lambda`).

> Looking for 1-click browser flashing or **PRO** themes (`RETRO`, `GT3`, `GT-7`, `R34 MFD`, `OUTRUN NIGHT`, `MECHA PIXEL HUD`, `CLASSIC V2`, DPF/HV monitors)?
> Visit: https://edith-dash.edithlab.workers.dev/

## Screenshots

| `RING` Drive Layout | `CLASSIC` Drive Layout |
|---|---|
| ![RING Layout](docs/ring.png) | ![CLASSIC Layout](docs/classic.png) |

| `DATA` Live Grid | `GRAPH` Real-Time Plot |
|---|---|
| ![DATA Page](docs/data.png) | ![GRAPH Page](docs/graph.png) |

| `DIAG` DTC & Health | `SETUP` Settings Menu |
|---|---|
| ![DIAG Page](docs/diag.png) | ![SETUP Page](docs/setup.png) |

## Included Features
- **2 Core Drive Layouts:** `RING` (dual-ring tachometer/speed + 4 side slots) and `CLASSIC` (RPM bar + 4 swappable cards)
- **Multiple Color Palettes** + built-in custom theme editor
- **Bluetooth Classic ELM327 OBD-II** (`ATSP0` auto-detect + safe CAN/K-Line fallback)
- **Built-in Simulator Mode** for bench testing without a car
- **Live Data Grid, Real-Time Graph & DTC Diagnostics** (`Mode 03` read)
- **Optional 4-Channel CSV Logger (`esp32dev-csvlog`):**
  - Fast priority polling for `RPM (010C)`, `TPS (0111)`, `MAF (0110)`, `Lambda (0124)` / `O2 V1 (0114)`
  - Auto-writes `/log_001.csv` to microSD card (FAT32, CYD 2.8" VSPI `CS=5`)
  - Streams `CSVLOG,...` over USB Serial (`115200`) for live graphing & data table inspection in [`tools/csv_log_viewer.html`](tools/csv_log_viewer.html) (Chrome/Edge)

## Hardware You Need
- **ESP32 2.8" Display Board:** CYD `ESP32-2432S028R` (1-USB or 2-USB) or NiceMCU 2.8" IPS (`ST7789` + `CST816`)
- **OBD-II Bluetooth Classic Adapter:** ELM327 v1.5 / **vGate iCar Pro BT3.0/BT4.0** *(note: ESP32 Classic SPP does not connect to BLE-only adapters without changing transport)*
- **Optional:** microSD card (FAT32) for CSV logging on CYD 2.8" (`SCK=18`, `MISO=19`, `MOSI=23`, `CS=5`)

## Supported Boards (`platformio.ini`)
| Environment | Hardware |
|---|---|
| `esp32dev` | CYD 2.8" (`ILI9341`, non-inverted, XPT2046 resistive) |
| `esp32dev-invert` | CYD 2.8" (`ILI9341`, inverted panel, XPT2046 resistive) |
| `esp32dev-csvlog` | CYD 2.8" + optional 4-channel microSD/USB CSV logger |
| `cyd28-2usb` | CYD 2.8" 2-USB (`ST7789`, XPT2046 resistive) |
| `nicemcu28` | NiceMCU 2.8" IPS (`ST7789`, CST816 capacitive) |

## Build & Flash
```bash
# Build
pio run -e esp32dev

# Upload (replace COMx with your board's USB-UART port)
pio run -e esp32dev -t upload --upload-port COMx
```

> **Tip:** If colors look washed out or inverted on a CYD 2.8" (`ILI9341`), switch between `esp32dev` and `esp32dev-invert`.

## Contributing & Issues
PRs, custom theme ideas, and vehicle PID findings are welcome! Feel free to open an issue if you hit a display variant or ECU quirk.

## License
MIT License — see [LICENSE](LICENSE).
