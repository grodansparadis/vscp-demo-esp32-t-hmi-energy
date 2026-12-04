# Troubleshooting

The log on the USB serial port tells most. Open it with `idf.py -p /dev/ttyACM0 monitor`. Every 30 seconds a status line is written:

```
I (66382) main: 1665 meter events (3320 in all), power out 5.46 kW, today 0.54 kWh, Wi-Fi up, MQTT up, SD: 454.2 of 534.8 MB free,Rows logged since start: 1, last to 20261204.csv, ...
```

The info page on the display shows the same.

## The display is dark

- Check that the board starts: the monitor shows `display: LCD 320x240`. The backlight is turned on 0.1 s later.
- The backlight can't be turned below 10% on the info page, so a dark screen is not the brightness setting.

## Touches land beside the buttons

[Calibrate the touch screen](using.md#touch-calibration). If it is too far off to reach the info page, hold BOOT while the logo is shown (press it after the logo appears). Use a stylus or a finger nail; a resistive screen needs some pressure.

## No values (`--` everywhere)

A value is shown as `--` when it has not come for 60 seconds. *Updated* on the first page and the info page tell when the meter was last heard from, and when any VSCP event last came: events but nothing from the meter means the source works but the meter (or its GUID) does not.

| Status line / info page | Check |
| --- | --- |
| `Wi-Fi down`, `connecting...` | SSID and password ([settings](settings.md)), or choose the network again in [Wi-Fi setup](using.md#wi-fi-setup). The ESP32 only uses 2.4 GHz networks |
| `MQTT down` (with `source` `mqtt`) | Broker URI, user and password. Can the network reach the broker (port 1883)? Try `mosquitto_sub -h mqtt.vscp.org -u vscp -P secret -t 'vscp/#' -C 5` from a computer on the same network |
| Multicast: no events | The group and port must be the sender's (the multicast driver's default is `239.192.0.1` port 33333). Does the sender send on this network (its `interface-address`), with a TTL that reaches the display? Some Wi-Fi access points drop multicast |
| UDP: no events | The sender must send to the display's IP address (info page) or broadcast, on the UDP port. A firewall on the sender? |
| `frames not used` | The reason is on the info page: *not encrypted* (a key is set, the sender sends plain frames), *encrypted, no matching key* (no key, or one of another length), *could not decrypt* (wrong key), *HMAC missing or wrong* (HMAC key differs, or the sender has no HMAC key) |
| Websocket: `not connected` | `ws_uri`, and is the server reachable (port 8884)? *server: AUTH;5;Not authorised*: user, password, or `ws_key` differ from the server's, or the user may not connect from this address (`remotes`) |
| `MQTT up`, `0 meter events` | The topic and GUID. Check that events with the GUID arrive: `mosquitto_sub ... -t 'vscp/#' -v \| grep 08:0D` |

A message like `mqtt_client: Network timeout while reading MQTT message` now and then is fine; the client connects again by itself.

## No SD card

- The card is only looked for at startup. Put it in and press reset.
- It must be FAT32 (or FAT16). exFAT cards (often 64 GB and larger) must be formatted as FAT32 first.
- The monitor shows `datalog: No SD card (...)` with the reason.

## Nothing is logged

Rows are written once the clock is set. If the info page says *Clock not set yet*, the board can't reach the SNTP server (`pool.ntp.org` by default); set another with `sntp_server`.

## The time is wrong

The time zone is set with `timezone` as a POSIX TZ string; see [settings](settings.md#notes).

## The 24 h graph is empty

It is drawn from the log, so it only has values from when the display has been running with an SD card in. The 10 min and 1 h graphs start empty after each restart.

## Wrong colours or a mirrored picture

The panel is set up as in LilyGO's examples: RGB order, no colour inversion, x/y swapped and y mirrored (`display.c`). If a different panel batch shows wrong colours, try `LCD_RGB_ELEMENT_ORDER_BGR` or add `esp_lcd_panel_invert_color(panel, true)` in `display_init()`; if the picture is upside down, change the `esp_lcd_panel_mirror()` call and calibrate the touch screen again.
