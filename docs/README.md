# VSCP T-HMI Energy Display

This demo turns a [LilyGO T-HMI](https://lilygo.cc/en-us/products/t-hmi) (an ESP32-S3 with a 2.8" touch screen) into a display for the electricity meter in the [VSCP](https://www.vscp.org) demo house. It is the same data as on the web page [demo.vscp.org/power.html](https://demo.vscp.org/power.html), shown on a device on the desk.

![Total](images/total.png) ![Power of the three phases](images/power.png)

The meter is read from its P1/HAN port by the [energy-p1 driver](https://github.com/grodansparadis/vscpl2drv-energy-p1) of the VSCP daemon on a Raspberry Pi, which publishes every reading as a VSCP event on the [VSCP demo MQTT server](https://github.com/grodansparadis/vscp/wiki/VSCP-Demo-server). The display subscribes to these events and:

- shows the VSCP logo for five seconds at startup
- shows the total power, energy used today and the meter reading
- shows power, current and voltage of the three phases as gauges or graphs
- lists all 26 readings of the meter; touch one for its own page with a gauge and graphs of the last 10 minutes, hour, 24 hours or 7 days
- logs every reading to the SD card once a minute, so the history can be shown on the display and read on a computer

Nothing has to be connected to the board, and no VSCP software is needed on the network: Wi-Fi and the public demo server are enough. With your own broker and [energy-p1 driver](https://github.com/grodansparadis/vscpl2drv-energy-p1) it shows your own meter.

Start with [getting started](getting-started.md). The [settings](settings.md) page tells how to use another Wi-Fi network or broker, [using the display](using.md) shows all screens, and [the readings and VSCP events](events.md) describes the data.

The [source repository](https://github.com/grodansparadis/vscp-demo-esp32-t-hmi-energy) has the firmware (ESP-IDF, LVGL) and tools.

[Document version](./bottom-copyright.md ':include')
