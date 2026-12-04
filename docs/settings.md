# Settings

The settings are built into the firmware (from `menuconfig`), and can be changed with a `config.json` file on the SD card: on a computer, or on the display with **Settings** on the info page, which writes the file. So all settings are in one file, which can be copied to another display. The info page shows where the settings came from.

| Where | Changed with | Wins over |
| --- | --- | --- |
| `config.json` on the SD card | The **Settings** screen and **Wi-Fi setup** on the display, or any text editor | built in |
| Built in | `menuconfig` or `sdkconfig.defaults.local`, then build and flash | |

Every setting can be in `config.json`, also the brightness and the touch calibration, which are set on the display. Without an SD card, the Wi-Fi network and the brightness set on the display are saved in the board (NVS) instead; the touch calibration is always saved in the board too. The Wi-Fi network saved in the board wins over `config.json`; the brightness and calibration in `config.json` win over the ones in the board.

## Wi-Fi network

There are three ways to set the Wi-Fi network. If more than one is used, the first in this list wins:

1. **On the touch screen**: Info page, **Wi-Fi setup**. Choose a network and type the password (see [Wi-Fi setup](using.md#wi-fi-setup)). When the connection works, the network is written to `config.json` (`wifi_ssid`, `wifi_password`) if there is an SD card. Without an SD card it is saved in the board (NVS), is kept when new firmware is flashed, and wins over 2 and 3 until **Forget the saved network** is touched in the list
2. **`config.json`** on the SD card: `wifi_ssid` and `wifi_password`
3. **Built in** with `menuconfig` or `sdkconfig.defaults.local` (below)

If no network is set at all, Wi-Fi setup is shown when the logo has been shown, so a board can be set up without building the firmware yourself. `idf.py erase-flash` also clears the saved network.

## All settings

| Setting | menuconfig (VSCP Energy Display) | config.json | Default |
| --- | --- | --- | --- |
| Wi-Fi network | `CONFIG_ENERGY_WIFI_SSID` | `wifi_ssid` | |
| Wi-Fi password | `CONFIG_ENERGY_WIFI_PASSWORD` | `wifi_password` | |
| Where the events come from | `CONFIG_ENERGY_SOURCE_...` (a choice) | `source` | `mqtt` (see [event source](#event-source)) |
| MQTT broker | `CONFIG_ENERGY_MQTT_URI` | `mqtt_uri` | `mqtt://mqtt.vscp.org:1883` |
| MQTT user | `CONFIG_ENERGY_MQTT_USER` | `mqtt_user` | `vscp` |
| MQTT password | `CONFIG_ENERGY_MQTT_PASSWORD` | `mqtt_password` | `secret` |
| MQTT topic | `CONFIG_ENERGY_MQTT_TOPIC` | `mqtt_topic` | `vscp/#` |
| Multicast group | `CONFIG_ENERGY_MULTICAST_GROUP` | `multicast_group` | `224.0.23.158` |
| Multicast port | `CONFIG_ENERGY_MULTICAST_PORT` | `multicast_port` | 9598 |
| UDP port | `CONFIG_ENERGY_UDP_PORT` | `udp_port` | 33333 |
| Multicast/UDP encryption key | `CONFIG_ENERGY_FRAME_KEY` | `frame_key` | none |
| Multicast/UDP HMAC key | `CONFIG_ENERGY_FRAME_HMAC_KEY` | `frame_hmac_key` | none |
| Websocket server | `CONFIG_ENERGY_WS_URI` | `ws_uri` | none |
| Websocket user | `CONFIG_ENERGY_WS_USER` | `ws_user` | `admin` |
| Websocket password | `CONFIG_ENERGY_WS_PASSWORD` | `ws_password` | `secret` |
| Websocket server key | `CONFIG_ENERGY_WS_KEY` | `ws_key` | `2DBB079A38985AF00EBEEFE22F9FFA0E` |
| GUID of the meter | `CONFIG_ENERGY_GUID` | `guid` | `25:00:00:00:00:00:00:00:00:00:00:00:08:0D` |
| SNTP server | `CONFIG_ENERGY_SNTP_SERVER` | `sntp_server` | `pool.ntp.org` |
| Time zone | `CONFIG_ENERGY_TZ` | `timezone` | `CET-1CEST,M3.5.0,M10.5.0/3` |
| Seconds between log rows | `CONFIG_ENERGY_LOG_INTERVAL` | `log_interval` | 60 (10-3600) |
| Alarm level, active power out (total), W | `CONFIG_ENERGY_ALARM_POWER` | `alarm_power_w` | 0 (off) |
| Alarm level, active power out of each phase, W | `CONFIG_ENERGY_ALARM_PHASE_POWER` | `alarm_phase_power_w` | 0 (off) |
| Alarm level, current of each phase, A | `CONFIG_ENERGY_ALARM_PHASE_CURRENT` | `alarm_phase_current_a` | 0 (off) |
| Alarm hysteresis, percent of the level | `CONFIG_ENERGY_ALARM_HYSTERESIS` | `alarm_hysteresis_pct` | 5 (0-50) |
| Seconds the logo is shown | `CONFIG_ENERGY_SPLASH_TIME` | `splash_time` | 5 (0-60) |
| Brightness of the backlight, % | | `brightness` | 80 (10-100), set with the slider on the info page |
| Touch calibration | | `touch_calibration` | from the LilyGO examples, set with **Calibrate touch** |

The default broker, user and password are those of the public [VSCP demo server](https://github.com/grodansparadis/vscp/wiki/VSCP-Demo-server).

## Event source

The display can get the VSCP events in five ways. The events are the same (see [the readings](events.md)); only the way they travel differs.

| `source` | | Settings used |
| --- | --- | --- |
| `mqtt` | VSCP JSON events from an MQTT broker. The default: the public VSCP demo server, so it works anywhere with internet | `mqtt_uri`, `mqtt_user`, `mqtt_password`, `mqtt_topic` |
| `multicast` | VSCP binary frames sent to a multicast group on the local network, for example by the [multicast driver](https://github.com/grodansparadis/vscpl2drv-multicast) | `multicast_group`, `multicast_port`, `frame_key`, `frame_hmac_key` |
| `udp` | VSCP binary frames sent to the display's address (or as broadcast), for example by the [UDP driver](https://github.com/grodansparadis/vscpl2drv-udp) | `udp_port`, `frame_key`, `frame_hmac_key` |
| `ws1` | A VSCP websocket server, text protocol, for example the [websocket driver](https://github.com/grodansparadis/vscpl2drv-websocksrv) | `ws_uri`, `ws_user`, `ws_password`, `ws_key` |
| `ws2` | The same, JSON protocol | as `ws1` |

In menuconfig it is **VSCP Energy Display > Where the VSCP events come from**. The info page shows the source, whether it is connected, how many VSCP events have arrived and how many of them were from the meter.

The demo server only has MQTT. Multicast, UDP and the websockets need a VSCP daemon (or another sender) on your own network, which gets the meter events, for example from the demo server with the [MQTT driver](https://github.com/grodansparadis/vscpl2drv-mqtt), or from your own meter with the [energy-p1 driver](https://github.com/grodansparadis/vscpl2drv-energy-p1).

### Multicast and UDP

The frames are those of the [VSCP general binary protocol](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_over_binary): plain, AES-128/192/256 encrypted, or encrypted and authenticated with HMAC-SHA256. Set the keys to the same values as the sender's key files, as hex:

```json
{
  "source": "udp",
  "frame_key": "<64 hex digits, the sender's AES-256 key>",
  "frame_hmac_key": "<64 hex digits, the sender's HMAC key>"
}
```

- Without `frame_key` only plain frames are used
- With `frame_key` only encrypted frames are used, with the key of that length (32 hex digits for AES-128, 48 for AES-192, 64 for AES-256)
- With `frame_hmac_key` too, only authenticated frames are used (the UDP driver sends them when its `hmac` key file is set)

Frames that can't be used are counted on the info page with the reason (for example *not encrypted* or *could not decrypt (wrong key?)*).

`224.0.23.158` port 9598 is the [VSCP multicast address](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_over_multicast). The multicast driver uses `239.192.0.1` port 33333 by default, so set the same group and port at both ends. The sender must send on the network the display is on (the driver's `interface-address`), with a TTL that reaches it.

### Websocket ws1 and ws2

`ws_uri` is the server, for example `ws://192.168.1.7:8884` (the default port of the websocket driver), or `wss://` for TLS. `/ws1` or `/ws2` is added if the URI has no path. The user and password are those of a user in the server's user file. They are sent encrypted with AES-128, with `ws_key` as the key: the first 32 hex digits of the server's key file (`vscp.key`). The default is the key that comes with VSCP, so change it on the server and here for anything but a test.

```json
{
  "source": "ws2",
  "ws_uri": "ws://192.168.1.7:8884",
  "ws_user": "admin",
  "ws_password": "secret"
}
```

The user must be allowed to connect from the display's address (`remotes` in the server's user file). If the login is refused, the info page shows the server's reply, for example *server: AUTH;5;Not authorised.*

## Built in

Run `idf.py menuconfig` and open **VSCP Energy Display**, or put the settings in `sdkconfig.defaults.local` (not committed to git):

```
CONFIG_ENERGY_WIFI_SSID="my-network"
CONFIG_ENERGY_WIFI_PASSWORD="my-password"
CONFIG_ENERGY_MQTT_URI="mqtt://192.168.1.7:1883"
CONFIG_ENERGY_TZ="GMT0BST,M3.5.0/1,M10.5.0"
```

`sdkconfig.defaults.local` is only read when `sdkconfig` is made, so delete `sdkconfig` (or run `idf.py reconfigure`) after changing it, then build and flash.

## On the display

![Settings](images/settings_list.png) ![A number](images/settings_number.png) ![Event source](images/settings_source.png)

Info page, **Settings**. The list shows the settings with their values now: the alarm levels, the event source and its settings, the meter's GUID, the time zone, the SNTP server, the log interval, the brightness and how long the logo is shown. Touch one to change it:

- Numbers and text are typed with the keyboard and saved with ✓. A value that is not valid is not saved, and the reason is shown (for example *Must be 0 to 1000*)
- The event source is chosen in a list
- Passwords are hidden; the eye button shows them

The change is written to `config.json` on the SD card at once (the file is made if there is none; the other keys in it are kept). The alarm levels and the brightness are used at once. The other settings are used after a restart: **Restart to use all changes** and a **Restart** button are shown. Without an SD card the settings can't be changed here.

The encryption keys (`frame_key`, `frame_hmac_key`, `ws_key`) are not on the screen; set them in `config.json` on a computer. The Wi-Fi network is set with **Wi-Fi setup**.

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

The file is read at startup. It is written by the **Settings** screen and **Wi-Fi setup** on the display, which rewrite the whole file with all its keys (in another layout: tabs, and the keys in another order). If it is not valid JSON it is not used, and the monitor shows `/sdcard/config.json is not valid JSON, it is not used`.

## Notes

**MQTT broker.** `mqtt://` is plain TCP (port 1883), `mqtts://` is TLS. For TLS the broker's certificate must be signed by a CA in the ESP-IDF certificate bundle.

**Alarm levels.** When a value is over its level the screen is highlighted (see [alarms](using.md#alarms)). 0 turns the alarm off, which is the default. The phase levels are used for L1, L2 and L3. In `config.json` the levels may have decimals, for example `"alarm_phase_current_a": 15.5`. For a main fuse of 16 A, an alarm at about 14 A gives a warning before it blows.

**Hysteresis.** An alarm starts when the value goes over its level, and ends only when it has fallen the hysteresis below it, so a value close to the level does not turn the alarm on and off all the time. With a level of 14 A and 5 %, the alarm starts above 14 A and ends below 13.3 A.

**Keys.** Keys are never written to the log or shown on the screen. A `config.json` with keys is readable by anyone who has the SD card.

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

**Backlight and touch calibration** are set on the display: the slider and **Calibrate touch** on the info page. With an SD card they are written to `config.json`; without one they are saved in the board (NVS). The calibration is always saved in the board as well, so it is kept without the card. `touch_calibration` is six numbers, `[a, b, c, d, e, f]`: the screen position is x = a·rx + b·ry + c and y = d·rx + e·ry + f, from the raw touch values rx and ry (0-4095). A calibration is for one board: when the SD card is moved to another display, calibrate that one again (or remove `touch_calibration` from the file).
