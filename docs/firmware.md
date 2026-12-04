# How the firmware works

The firmware is written in C for [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 6 with [LVGL](https://lvgl.io) 9 for the screens. These come from the ESP component registry ([main/idf_component.yml](https://github.com/grodansparadis/vscp-demo-esp32-t-hmi-energy/blob/main/main/idf_component.yml)):

| Component | Use |
| --- | --- |
| `lvgl/lvgl` 9.2 | Graphics |
| `espressif/esp_lvgl_port` | LVGL task, tick, display flush and locking |
| `espressif/mqtt` | MQTT client |
| `espressif/cjson` | JSON |

## Files

| File | |
| --- | --- |
| `main.c` | Startup, and a status line in the log every 30 seconds |
| `board.h` | Pins of the T-HMI |
| `display.c` | Power pins, backlight (LEDC PWM), Intel 8080 bus, ST7789 panel, LVGL port |
| `touch.c` | XPT2046 touch controller, calibration, LVGL input device |
| `config.c` | Settings from menuconfig and `config.json` |
| `energy.c` | The readings: names, units, gauge ranges and colours, the latest values, the 1 hour history and the VSCP JSON parser |
| `datalog.c` | SD card, the CSV log, reading the history, energy used today |
| `net.c` | Wi-Fi, SNTP and MQTT |
| `ui.c` | The screens |
| `logo.c` | The VSCP logo as an LVGL image, made by `tools/make_logo.py` |

## Startup

1. NVS (saved settings) and the reading store are started
2. The display is started and the logo shown; then the backlight is turned on
3. The SD card is mounted and the settings read (`config.json` overrides the built-in settings, and a Wi-Fi network chosen on the screen, saved in NVS, overrides both)
4. The logging task is started, and Wi-Fi. When the board has an IP address, SNTP and MQTT are started
5. When the logo has been shown for five seconds the main screen is shown (or the touch calibration, if BOOT is held or a magnet is at the reed switch, or Wi-Fi setup, if no Wi-Fi network is set)

## Data flow

```
MQTT client task ──> energy_handle_json() ──> latest values (energy.c)
                                                   │
                         ┌─────────────────────────┼──────────────────────────┐
                         │                         │                          │
             sample task, every 5 s        LVGL timer, every 0.5 s     history task (on request)
             ├─ 1 hour history (memory)    └─ gauges, labels, graphs   └─ reads the log on the SD card
             └─ CSV row every minute (SD)
```

- **The MQTT client** calls `energy_handle_json()` for each message. It parses the JSON, checks the class and GUID, and stores the value with the time it came. Nothing else is done in the MQTT task.
- **The sample task** (`datalog.c`) wakes every 5 seconds. It copies the latest values into the in-memory history (720 points, one hour), adds them to the sums of the current minute, and when the minute is over writes the means as a row in the log.
- **The screens** are only touched from the LVGL task. A timer every 0.5 seconds reads the latest values and updates the page that is shown. When the graph of the last 10 minutes or hour is shown, it is read again from memory every 5 seconds.
- **The history task** reads the log for the 24 h and 7 d graphs, so the screen is not blocked while the SD card is read. The screen asks for the history with `datalog_history_request()` and polls `datalog_history_poll()` until it is done. A day's file is about 430 kB; the monitor logs how long each read took (`datalog: History of reading 4, 86400 s: ... ms`).

The latest values and the history are protected by a spinlock, and the SD card by a mutex, since the sample task and the history task both use it.

## The screens

LVGL 9 widgets:

- **Gauges** are `lv_scale` in round mode (270°) with a section per colour zone, a line needle and a label with the value. The ranges and zones are in the table of readings in `energy.c`.
- **Graphs** are `lv_chart` line charts with 240 points. Values are down-sampled to the points (mean) and the y range is set from the values.
- **Tabs** are an `lv_tabview`. A reading's page is a separate screen, deleted when you go back.

## Touch

The XPT2046 is read over SPI at 1 MHz when its IRQ pin is low (touched). Five X and Y samples are read and the median is used, and the pressure (Z1) must be above a threshold. The screen position is calculated from the raw values with an affine transform:

```
x = a·raw_x + b·raw_y + c
y = d·raw_x + e·raw_y + f
```

Three touched points give six equations for the six factors, which handles any rotation, mirroring and scale. The factors are saved in NVS.

## Adapting the demo

**Another meter or driver.** The table `energy_channels[]` in `energy.c` has the name, unit, scale (event unit to shown unit), decimals, gauge range, ticks and colour zones of each reading. Change it to fit your readings, and set the [GUID](settings.md).

**Other gauge ranges.** For a house with a larger main fuse, change `POWER_TOTAL`, `POWER_PHASE` and `CURRENT` in `energy.c`.

**A new logo.** `python3 tools/make_logo.py my_logo.png main/logo.c --height 240` (needs Pillow).
