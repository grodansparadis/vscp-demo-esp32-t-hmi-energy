# Changes in vscp-demo-esp32-t-hmi-energy

Every change that goes into a release is listed here, newest release first.
Add each change under **Unreleased** when it is made. When a release is
tagged, rename **Unreleased** to the version and date, and start a new
**Unreleased** section above it.

## Unreleased

## 1.3.0 - 2026-12-04

- Every setting can be in `config.json`: new keys `splash_time`, `brightness` and `touch_calibration`. With an SD card the brightness slider and the touch calibration are written to `config.json` (the calibration is still saved in the board too, for use without a card)
- The Settings screen also sets the brightness and how long the logo is shown

## 1.2.0 - 2026-12-04

- A Settings screen (Info page): alarm levels, event source and its settings, meter GUID, time zone, SNTP server and log interval, checked and written to `config.json` on the SD card, so all settings are in one file. Alarm levels are used at once, the others after a restart (a Restart button is shown)
- A Wi-Fi network chosen on the screen is written to `config.json` when there is an SD card (in NVS only without one)

## 1.1.0 - 2026-12-04

- The VSCP events can come from VSCP multicast, VSCP UDP or a VSCP websocket server (ws1 or ws2) instead of MQTT (`source` setting). Multicast and UDP frames can be plain, AES-128/192/256 encrypted, or encrypted with HMAC-SHA256, as from vscpl2drv-multicast and vscpl2drv-udp; with a key set only encrypted frames are used. The websocket login is encrypted with the server key (vscpkey)
- The info page and the status log show the event source, and all VSCP events received as well as the meter's
- Shows when data was last received: *Updated* on the first page, the time of each reading on its page, and the last event (any, and from the meter) on the info page and in the status log
- Alarm levels for the active power out, and the power and current of each phase (`alarm_power_w`, `alarm_phase_power_w`, `alarm_phase_current_a`, off by default), with hysteresis (`alarm_hysteresis_pct`, 5 %). A value over its level is shown white on red and a red frame blinks round the screen
- Larger lwIP receive queues, so no UDP frames are lost when the meter's 26 readings arrive at once

## 1.0.0 - 2026-12-04

- First version: energy display for the LilyGO T-HMI with the readings of the electricity meter on the VSCP demo server (Raspberry Pi 6, energy-p1 driver)
- VSCP logo at startup for five seconds
- Wi-Fi, SNTP and MQTT (VSCP JSON events, `vscp/#` on mqtt.vscp.org by default)
- Touch screen: total, power, current and voltage of the three phases as gauges or graphs, all readings in a list, a page for each reading with a gauge and graphs of the last 10 minutes, hour, 24 hours or 7 days, and an info page with backlight and touch calibration
- The readings are logged to the SD card every minute, one CSV file per day; `tools/plot_history.py` shows them on a computer
- Settings in menuconfig, or in `config.json` on the SD card
- MQTT over TLS (`mqtts://`) checks the broker with the ESP-IDF certificate bundle
- The mode buttons on a reading's page always show the mode that is shown
- Documentation in `docs/` (docsify), published at https://grodansparadis.github.io/vscp-demo-esp32-t-hmi-energy/
- The BOOT button selects the next tab and starts the touch calibration; IO21 is a reed switch (a magnet), not a button, and selects the previous tab
- A 3D printable box in `enclosure/` (FreeCAD script, STL, STEP)
- Wi-Fi setup on the touch screen: scan, choose a network, password keyboard, hidden networks. The network is saved in NVS when the connection works (otherwise the earlier network is used again) and overrides `config.json` and menuconfig until it is forgotten. Shown at startup when no network is set (the default: the Wi-Fi network in menuconfig is empty)
