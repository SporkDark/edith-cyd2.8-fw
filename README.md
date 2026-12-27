# E.D.I.T.H. Open Firmware (`CLASSIC` + `RING`)

Open-source ESP32 OBD-II gauge dashboard firmware featuring the **`RING`** and **`CLASSIC`** drive layouts, custom color themes, Bluetooth Classic **ELM327** support, and an optional **4-channel CSV data logger** (`RPM / TPS / MAF / Lambda`).

> Looking for 1-click browser flashing or **PRO** themes (`GT-7`, `R34 MFD`, `OUTRUN NIGHT`, `MECHA PIXEL HUD`, `CLASSIC V2`, DPF/HV monitors)?
> Visit: https://edith-dash.edithlab.workers.dev/

## Included Features
- **2 Core Drive Layouts:** `RING` and `CLASSIC`
- **Multiple Color Palettes** + custom color theme editor
- **Bluetooth Classic ELM327 OBD-II** (`ATSP0` + safe CAN/K-Line fallback)
- **Built-in Simulator Mode** (bench testing without a car)
- **Optional 4-Channel CSV Logger (`esp32dev-csvlog`):**
  - Fast priority polling for `RPM (010C)`, `TPS (0111)`, `MAF (0110)`, `Lambda (0124)` / `O2 V1 (0114)`
  - Auto-writes `/log_001.csv` to microSD card (CYD 2.8" VSPI `CS=5`)
  - Streams `CSVLOG,...` over USB Serial (`115200`) for live graphing & data table inspection in [`tools/csv_log_viewer.html`](tools/csv_log_viewer.html) (Chrome/Edge)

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

## License
MIT License — see [LICENSE](LICENSE).
