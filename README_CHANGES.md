# Changes in vscp-demo-esp32-t-hmi-energy

Every change that goes into a release is listed here, newest release first.
Add each change under **Unreleased** when it is made. When a release is
tagged, rename **Unreleased** to the version and date, and start a new
**Unreleased** section above it.

## Unreleased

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
