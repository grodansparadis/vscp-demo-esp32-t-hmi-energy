# Getting started

You need a LilyGO T-HMI, a USB-C cable, Wi-Fi with internet access and, if the readings are to be logged, a micro SD card formatted with FAT32.

## Flash a release without building

Each [release](https://github.com/grodansparadis/vscp-demo-esp32-t-hmi-energy/releases) has the firmware as one file, `vscp-t-hmi-energy-<version>.bin`, with no Wi-Fi network in it. Flash it with [esptool](https://docs.espressif.com/projects/esptool/) (`pip install esptool`):

```bash
esptool.py --chip esp32s3 -p /dev/ttyACM0 write_flash 0x0 vscp-t-hmi-energy-v1.1.0.bin
```

The file starts at address 0 and also overwrites the saved settings (Wi-Fi network chosen on the screen, touch calibration, brightness). Wi-Fi setup is shown after the logo: choose your network and type the password (see [Wi-Fi setup](using.md#wi-fi-setup)). Then go on with [first start](#first-start). To build the firmware yourself, read on.

## Install ESP-IDF

The firmware is built with [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/) 6.0 or later. Follow Espressif's guide for your system, then open a terminal where ESP-IDF is set up (`. $IDF_PATH/export.sh`). LVGL, the LVGL port, the MQTT and websocket clients and cJSON are downloaded from the ESP component registry the first time the project is built.

## Build

```bash
git clone https://github.com/grodansparadis/vscp-demo-esp32-t-hmi-energy.git
cd vscp-demo-esp32-t-hmi-energy
cp sdkconfig.defaults.local.example sdkconfig.defaults.local
```

Set your Wi-Fi network in `sdkconfig.defaults.local` (or leave it empty and choose the network on the touch screen after flashing, see [Wi-Fi setup](using.md#wi-fi-setup)):

```
CONFIG_ENERGY_WIFI_SSID="my-network"
CONFIG_ENERGY_WIFI_PASSWORD="my-password"
```

This file is not committed to git, so the password stays on your computer. Then build:

```bash
idf.py build
```

The target (ESP32-S3), 16 MB flash, 8 MB octal PSRAM and the partition table are set in `sdkconfig.defaults`. The application is about 1.6 MB.

## Flash

Connect the T-HMI with USB-C. It shows up as a USB serial port (`/dev/ttyACM0` on Linux, a COM port on Windows).

```bash
idf.py -p /dev/ttyACM0 flash monitor
```

If the port does not show up, or flashing fails, hold the **BOOT** button while pressing **reset**, then try again. On Linux your user must be allowed to use the port (usually the `dialout` or `plugdev` group).

## First start

The VSCP logo is shown for five seconds while the board connects. The monitor shows:

```
I (885) display: LCD 320x240
I (1071) datalog: SD card SD32G, 29819 MB
I (1083) config: Wi-Fi 'my-network', events from mqtt, log every 60 s
I (2610) net: Got IP address 192.168.1.130
I (2926) source: MQTT connected, subscribing to vscp/#
I (36565) main: 911 meter events (1811 in all), power out 6.01 kW, today 0.49 kWh, Wi-Fi up, MQTT up, SD: ...
```

A status line like the last one is written every 30 seconds. The meter on the demo server sends all 26 readings every second, so the number of events grows by about 26 a second.

Then the main screen is shown, and the gauges move as soon as the first events arrive. See [using the display](using.md).

The touch screen uses a default calibration. If touches land beside the buttons, [calibrate it](using.md#touch-calibration).

## Change the settings later

The Wi-Fi network can be changed on the touch screen: Info page, **Wi-Fi setup**. All settings, including Wi-Fi, can also be changed without building: put a `config.json` file on the SD card. See [settings](settings.md).
