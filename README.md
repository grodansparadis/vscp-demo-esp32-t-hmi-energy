# vscp-demo-esp32-t-hmi-energy

A [VSCP](https://www.vscp.org) energy display on the [LilyGO T-HMI](https://lilygo.cc/en-us/products/t-hmi) (ESP32-S3 with a 2.8" touch screen). It shows the readings of the electricity meter on the [VSCP demo server](https://github.com/grodansparadis/vscp/wiki/VSCP-Demo-server) live, as gauges and graphs, like the web page [demo.vscp.org/power.html](https://demo.vscp.org/power.html). The readings are logged to the SD card, so the history can be shown on the display and read on a computer.

| | | |
| --- | --- | --- |
| ![Total](images/screen_total.png) | ![Power L1-L3](images/screen_power.png) | ![Voltage L1-L3](images/screen_voltage.png) |
| ![Power graph](images/screen_power_graph.png) | ![Detail](images/screen_detail_gauge.png) | ![All readings](images/screen_all.png) |

- The VSCP logo is shown for five seconds at startup
- Connects to Wi-Fi and subscribes to the VSCP events on an MQTT broker (`vscp/#` on `mqtt.vscp.org` by default), or receives them by VSCP multicast, VSCP UDP (plain, AES or AES+HMAC) or from a VSCP websocket server (ws1 or ws2)
- Touch screen: tabs for the total, power, current and voltage of the three phases (gauges or a graph), a list of all readings, and an info page. Touch a gauge or a reading for its own page, with a gauge and the last 10 minutes, hour, 24 hours or 7 days
- Logs all readings to the SD card every minute, one CSV file a day
- Choose the Wi-Fi network on the touch screen (scan, password keyboard), or set it in `menuconfig` or a `config.json` file on the SD card

The full documentation is at **https://grodansparadis.github.io/vscp-demo-esp32-t-hmi-energy/** (from [docs/](docs/README.md), a [docsify](https://docsify.js.org) site: getting started, settings, the screens, the VSCP events, the SD card log, hardware, a box for the display, firmware and troubleshooting).

## The readings

The electricity meter in the demo house is read from its P1/HAN port by the [energy-p1 driver](https://github.com/grodansparadis/vscpl2drv-energy-p1) on Raspberry Pi 6, which publishes a [CLASS2.MEASUREMENT_STR](https://grodansparadis.github.io/vscp-doc-spec/#/./class2.measurement_str) event for each reading every second. The GUIDs are `25:00:00:00:00:00:00:00:00:00:00:00:08:0D:00:xx`, where the last byte is the reading (sensor index). They are described [here](https://github.com/grodansparadis/vscp/wiki/VSCP-Demo-GUID%27s#raspberry-pi-6).

| Reading | OBIS | Description | Shown as |
| :-: | :-: | --- | --- |
| 0, 1 | 1.8.0, 2.8.0 | Active energy out/in (total) | kWh |
| 2, 3 | 3.8.0, 4.8.0 | Reactive energy out/in (total) | kvarh |
| 4, 5 | 1.7.0, 2.7.0 | Active power out/in | kW, gauge 0-18 |
| 6, 7 | 3.7.0, 4.7.0 | Reactive power out/in | kvar, gauge 0-5 |
| 8-10 | 21/41/61.7.0 | Active power out L1-L3 | kW, gauge 0-10 |
| 11-13 | 22/42/62.7.0 | Active power in L1-L3 | kW, gauge 0-10 |
| 14-16 | 23/43/63.7.0 | Reactive power out L1-L3 | kvar, gauge 0-2 |
| 17-19 | 24/44/64.7.0 | Reactive power in L1-L3 | kvar, gauge 0-2 |
| 20-22 | 32/52/72.7.0 | Voltage L1-L3 | V, gauge 200-260 |
| 23-25 | 31/51/71.7.0 | Current L1-L3 | A, gauge 0-25 |

The coloured zones of the gauges are the ones on [power.html](https://demo.vscp.org/power.html). Events are read in the JSON format of the demo server (the value is in `measurement.value`) and in the plain VSCP JSON format (the value is decoded from the event data, CLASS2.MEASUREMENT_STR or CLASS2.MEASUREMENT_FLOAT). Events from other GUIDs are ignored, so the display works with `vscp/#` and with a narrower topic.

## Hardware

The [LilyGO T-HMI](https://github.com/Xinyuan-LilyGO/T-HMI): ESP32-S3R8 (16 MB flash, 8 MB PSRAM), 2.8" 320x240 ST7789 display on an 8-bit parallel bus, XPT2046 resistive touch and a micro SD card slot. Nothing else is needed. The pins are in [main/board.h](main/board.h).

- The display is used in landscape, turned the same way as in the LilyGO examples
- **BOOT button (IO0)**: next tab, or back from a reading's page. **Hold it while the logo is shown** to calibrate the touch screen (press it after the logo has appeared: held during reset it starts the bootloader)
- **Reed switch (IO21)**, on the board near the USB-C connector: hold a magnet at it for the previous tab, or back
- A 3D printable box is in [enclosure/](enclosure/) (FreeCAD script, STL and STEP files), see [the documentation](docs/enclosure.md)
- An SD card is not required. Without it nothing is logged, and the 24 h and 7 d graphs are not available (10 min and 1 h are kept in memory)

## Build and flash

Install [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/) 6.0 or later. LVGL, the LVGL port, the MQTT client and cJSON come from the ESP component registry.

```bash
git clone https://github.com/grodansparadis/vscp-demo-esp32-t-hmi-energy.git
cd vscp-demo-esp32-t-hmi-energy
cp sdkconfig.defaults.local.example sdkconfig.defaults.local   # then set the Wi-Fi SSID and password (optional)
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

The board is flashed and monitored over its USB-C connector (USB Serial/JTAG, `/dev/ttyACM0` on Linux). If the port does not show up, hold the BOOT button while pressing reset.

## Settings

The settings are in `idf.py menuconfig` under **VSCP Energy Display**:

| Setting | Default |
| --- | --- |
| Wi-Fi SSID, password | |
| Where the events come from | MQTT (or VSCP multicast, UDP, websocket ws1/ws2, see [event source](docs/settings.md#event-source)) |
| MQTT broker URI | `mqtt://mqtt.vscp.org:1883` (the VSCP demo server) |
| MQTT user, password | `vscp`, `secret` |
| MQTT topic | `vscp/#` |
| GUID of the meter driver | `25:00:00:00:00:00:00:00:00:00:00:00:08:0D` (first 14 bytes) |
| SNTP server | `pool.ntp.org` |
| Time zone ([POSIX TZ](https://www.gnu.org/software/libc/manual/html_node/TZ-Variable.html)) | `CET-1CEST,M3.5.0,M10.5.0/3` (Central Europe) |
| Seconds between log rows | 60 |
| Alarm levels: total power, phase power, phase current | Off (hysteresis 5 %). A value over its level is highlighted and a red frame blinks, see [alarms](docs/using.md#alarms) |
| Seconds the logo is shown | 5 (`splash_time`) |

Local settings go in `sdkconfig.defaults.local`, which is not committed, so the Wi-Fi password stays on your computer. Delete `sdkconfig` (or run `idf.py reconfigure`) after changing it.

The Wi-Fi network can also be chosen on the touch screen: Info page, **Wi-Fi setup** (shown at startup when no network is set). It lists the networks found; touch one and type the password. When the connection works the network is written to `config.json` on the SD card (without an SD card it is saved in NVS and overrides `config.json` and `menuconfig`, until **Forget the saved network** is touched). See [Wi-Fi setup](docs/using.md#wi-fi-setup).

The settings can also be changed without building: put a `config.json` file in the root of the SD card ([config.json.example](config.json.example)). Values in it override the built-in ones, and keys that are left out keep their built-in value. The info page shows where the settings came from. **Settings** on the info page changes the alarm levels, the event source, the GUID, the time zone and the log interval on the display, and writes them to `config.json`, so all settings are in one file on the SD card.

```json
{
  "wifi_ssid": "my-network",
  "wifi_password": "my-password",
  "mqtt_uri": "mqtt://192.168.1.7:1883",
  "timezone": "CET-1CEST,M3.5.0,M10.5.0/3"
}
```

The other keys are `source`, `mqtt_user`, `mqtt_password`, `mqtt_topic`, `multicast_group`, `multicast_port`, `udp_port`, `frame_key`, `frame_hmac_key`, `ws_uri`, `ws_user`, `ws_password`, `ws_key`, `guid`, `sntp_server`, `log_interval`, `alarm_power_w`, `alarm_phase_power_w`, `alarm_phase_current_a`, `alarm_hysteresis_pct`, `splash_time`, `brightness` and `touch_calibration`: every setting can be in the file. The brightness and the touch calibration are written to it when they are set on the display. For multicast, UDP and the websockets see [event source](docs/settings.md#event-source).

## The log on the SD card

Every minute (when the clock has been set by SNTP) a row is added to `energy/YYYYMMDD.csv` on the SD card, one file per day (local date):

```
epoch,time,Active energy out (total) (kWh),Active energy in (total) (kWh),...,Current L3 (A)
1796377140,2026-12-04 10:39:00,122442.703,0.001,1788.059,13400.208,6015.556,0.000,...,8.989
```

`epoch` is the end of the minute in Unix time and `time` the same in local time. Then come the 26 readings in the unit of the events (W, var, V, A, kWh, kvarh): the mean over the minute, or the last value for the meter readings (0-3). A reading without a value is empty. The files can be opened in a spreadsheet, or shown with [tools/plot_history.py](tools/plot_history.py):

```bash
python3 tools/plot_history.py /media/$USER/SDCARD/energy --list          # the readings
python3 tools/plot_history.py /media/$USER/SDCARD/energy -r 4 --days 7   # active power out, last week
python3 tools/plot_history.py /media/$USER/SDCARD/energy -r 20 -r 21 -r 22 --out voltage.png
```

"Used today" on the first page is the energy out (reading 0) now, minus the value in the first row of today's file.

## The screens

| Screen | |
| --- | --- |
| Total | Active power out (gauge), energy used today, meter reading, power in (export), power of each phase, and when the meter was last heard from. Touch the gauge for its page |
| Power, Current, Voltage | L1, L2 and L3 as gauges, or as a graph of the last 10 minutes (Gauges/Graph at the bottom). Touch a gauge for its page |
| All | All 26 readings. Touch one for its page |
| Info | Time, Wi-Fi, the event source, number of events received, SD card, backlight, Wi-Fi setup, settings and touch calibration |
| Settings | Alarm levels, event source, GUID, time zone, SNTP server and log interval, written to `config.json` on the SD card |
| Wi-Fi setup | The networks found, a keyboard for the password, and whether the connection worked |
| A reading | Gauge (or the value, for the meter readings), and graphs of the last 10 minutes or hour (from memory, a point every 5 s), or 24 hours or 7 days (from the SD card log). Back with the arrow or a button |

![24 hours](images/screen_detail_24h.png) ![Meter reading](images/screen_detail_counter.png) ![Info](images/screen_info.png)

### Touch calibration

A default calibration (from the LilyGO examples) is used until the screen has been calibrated. To calibrate, press **Calibrate touch** on the info page, or hold the BOOT button while the logo is shown, and touch the centre of the three crosses with a stylus. The calibration is saved in NVS, and in `config.json` when there is an SD card. If nothing is touched for 30 s the calibration is not changed.

## Files

| File | |
| --- | --- |
| [main/main.c](main/main.c) | Start: logo, SD card, settings, logging, Wi-Fi, then the main screen |
| [main/energy.c](main/energy.c) | The readings (names, units, gauge ranges and zones), what is used from an event, latest values and the in-memory history |
| [main/datalog.c](main/datalog.c) | SD card, the CSV log, reading the history, energy used today |
| [main/net.c](main/net.c) | Wi-Fi and SNTP |
| [main/source.c](main/source.c) | The event source: MQTT, VSCP multicast or UDP, or a VSCP websocket server (ws1, ws2) |
| [main/vscp_frame.c](main/vscp_frame.c) | VSCP binary frames (multicast, UDP): AES, HMAC, CRC |
| [main/ui.c](main/ui.c) | The screens (LVGL 9) |
| [main/display.c](main/display.c) | ST7789 on the Intel 8080 bus, backlight, LVGL port |
| [main/touch.c](main/touch.c) | XPT2046 touch controller and calibration |
| [main/config.c](main/config.c) | Settings from menuconfig and `config.json`, the settings on the Settings screen, writing `config.json` |
| [main/logo.c](main/logo.c) | The VSCP logo, made with [tools/make_logo.py](tools/make_logo.py) from [images/vscp_logo_text_box.png](images/vscp_logo_text_box.png) |

## License

MIT, see [LICENSE](LICENSE). Copyright (C) 2026 Åke Hedman, the VSCP project.

## Manual as PDF

The whole manual is available as a PDF:
[vscp-demo-esp32-t-hmi-energy.pdf](https://github.com/grodansparadis/vscp-demo-esp32-t-hmi-energy/releases/download/docs-latest/vscp-demo-esp32-t-hmi-energy.pdf) (latest, made from the docs on main).
Every release includes the PDF manual of its own version, made by the
**PDF manual** workflow; see [docs/tools/README.md](docs/tools/README.md).
