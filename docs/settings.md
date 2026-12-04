# Settings

The settings are built into the firmware (from `menuconfig`), and can be changed on the device with a `config.json` file on the SD card. The Wi-Fi network can also be chosen on the touch screen. The info page on the display shows which was used.

## Wi-Fi network

There are three ways to set the Wi-Fi network. If more than one is used, the first in this list wins:

1. **On the touch screen**: Info page, **Wi-Fi setup**. Choose a network and type the password (see [Wi-Fi setup](using.md#wi-fi-setup)). The network is saved in the board (NVS) when the connection works, and is kept when new firmware is flashed. **Forget the saved network** in the list goes back to the network from 2 or 3
2. **`config.json`** on the SD card: `wifi_ssid` and `wifi_password`
3. **Built in** with `menuconfig` or `sdkconfig.defaults.local` (below)

If no network is set at all, Wi-Fi setup is shown when the logo has been shown, so a board can be set up without building the firmware yourself. `idf.py erase-flash` also clears the saved network.

## All settings

| Setting | menuconfig (VSCP Energy Display) | config.json | Default |
| --- | --- | --- | --- |
| Wi-Fi network | `CONFIG_ENERGY_WIFI_SSID` | `wifi_ssid` | |
| Wi-Fi password | `CONFIG_ENERGY_WIFI_PASSWORD` | `wifi_password` | |
| MQTT broker | `CONFIG_ENERGY_MQTT_URI` | `mqtt_uri` | `mqtt://mqtt.vscp.org:1883` |
| MQTT user | `CONFIG_ENERGY_MQTT_USER` | `mqtt_user` | `vscp` |
| MQTT password | `CONFIG_ENERGY_MQTT_PASSWORD` | `mqtt_password` | `secret` |
| MQTT topic | `CONFIG_ENERGY_MQTT_TOPIC` | `mqtt_topic` | `vscp/#` |
| GUID of the meter | `CONFIG_ENERGY_GUID` | `guid` | `25:00:00:00:00:00:00:00:00:00:00:00:08:0D` |
| SNTP server | `CONFIG_ENERGY_SNTP_SERVER` | `sntp_server` | `pool.ntp.org` |
| Time zone | `CONFIG_ENERGY_TZ` | `timezone` | `CET-1CEST,M3.5.0,M10.5.0/3` |
| Seconds between log rows | `CONFIG_ENERGY_LOG_INTERVAL` | `log_interval` | 60 (10-3600) |
| Seconds the logo is shown | `CONFIG_ENERGY_SPLASH_TIME` | | 5 |

The default broker, user and password are those of the public [VSCP demo server](https://github.com/grodansparadis/vscp/wiki/VSCP-Demo-server).

## Built in

Run `idf.py menuconfig` and open **VSCP Energy Display**, or put the settings in `sdkconfig.defaults.local` (not committed to git):

```
CONFIG_ENERGY_WIFI_SSID="my-network"
CONFIG_ENERGY_WIFI_PASSWORD="my-password"
CONFIG_ENERGY_MQTT_URI="mqtt://192.168.1.7:1883"
CONFIG_ENERGY_TZ="GMT0BST,M3.5.0/1,M10.5.0"
```

`sdkconfig.defaults.local` is only read when `sdkconfig` is made, so delete `sdkconfig` (or run `idf.py reconfigure`) after changing it, then build and flash.

## On the SD card

Put a file named `config.json` in the root of the SD card. Only the keys in the file are changed; the others keep their built-in value. A complete example is [config.json.example](https://github.com/grodansparadis/vscp-demo-esp32-t-hmi-energy/blob/main/config.json.example):

```json
{
  "wifi_ssid": "my-network",
  "wifi_password": "my-password",
  "mqtt_uri": "mqtt://192.168.1.7:1883",
  "mqtt_user": "vscp",
  "mqtt_password": "secret",
  "mqtt_topic": "vscp/#",
  "guid": "25:00:00:00:00:00:00:00:00:00:00:00:08:0D",
  "timezone": "CET-1CEST,M3.5.0,M10.5.0/3",
  "sntp_server": "pool.ntp.org",
  "log_interval": 60
}
```

The file is read at startup. If it is not valid JSON it is not used, and the monitor shows `/sdcard/config.json is not valid JSON, it is not used`.

## Notes

**MQTT broker.** `mqtt://` is plain TCP (port 1883), `mqtts://` is TLS. For TLS the broker's certificate must be signed by a CA in the ESP-IDF certificate bundle.

**MQTT topic.** Events from other nodes are ignored, so `vscp/#` works. On a busy broker a narrower topic saves work, for example `vscp/+/1040/#` (only CLASS2.MEASUREMENT_STR events, when the topics are `vscp/{guid}/{class}/...` as on the demo server). A GUID can't be matched in part with `+`, which must be a whole topic level.

**GUID.** The first 14 bytes of the GUID of the events from the meter driver. Byte 15 must be 0 and byte 16 is the reading (0-25). Set it to the GUID of your own [energy-p1 driver](https://github.com/grodansparadis/vscpl2drv-energy-p1) to show your own meter.

**Time zone.** A [POSIX TZ string](https://www.gnu.org/software/libc/manual/html_node/TZ-Variable.html). It sets the time on the info page, the local date of the log files and when "today" starts. Some examples:

| Where | TZ |
| --- | --- |
| Central Europe (Stockholm, Berlin, Paris) | `CET-1CEST,M3.5.0,M10.5.0/3` |
| Finland, Baltics | `EET-2EEST,M3.5.0/3,M10.5.0/4` |
| UK, Ireland | `GMT0BST,M3.5.0/1,M10.5.0` |
| US Eastern | `EST5EDT,M3.2.0,M11.1.0` |
| UTC | `UTC0` |

**Backlight and touch calibration** are set on the display and saved in the flash (NVS). They are kept when new firmware is flashed, unless the flash is erased.
