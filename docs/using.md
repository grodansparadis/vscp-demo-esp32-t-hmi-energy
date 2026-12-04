# Using the display

![Splash](images/splash.png)

At startup the VSCP logo is shown for five seconds while the board connects to Wi-Fi and the MQTT broker (or another [event source](settings.md#event-source)). Then the main screen with six tabs is shown. Touch a tab, or swipe left and right, to change page.

A value that has not been received in the last 60 seconds is shown as `--`, and its gauge has no needle.

## Total

![Total](images/total.png)

| | |
| --- | --- |
| Gauge | Active power out (the power used), 0-18 kW. Green below 12 kW, yellow to 15 kW, red above. Touch it for its own page |
| Used today | Energy used since midnight: the meter reading now minus the first reading logged today. Needs the SD card for the whole day; without it, or on the first day, it counts from when the display was started |
| Meter reading | Active energy out, the total on the meter |
| Power in (export) | Active power in, the power sent to the grid (solar panels) |
| L1, L2, L3 | Active power out of each phase |
| Updated | When the last reading came from the meter, for example *13:45:12* or *13:40:02 (5 min ago)*; *never* if nothing has come since the display was started |

## Power, Current and Voltage

![Power](images/power.png) ![Current](images/current.png) ![Voltage](images/voltage.png)

The three phases L1, L2 and L3 as gauges, with the same ranges and colours as [power.html](https://demo.vscp.org/power.html):

| Page | Range | Green | Yellow | Red |
| --- | --- | --- | --- | --- |
| Power | 0-10 kW | below 6 kW | 6-8 kW | above 8 kW |
| Current | 0-25 A | below 18 A | 18-21 A | above 21 A |
| Voltage | 200-260 V | 220-240 V | 210-220 and 240-250 V | below 210 and above 250 V |

Touch **Graph** at the bottom to show the last 10 minutes of the three phases in one graph, and **Gauges** to go back. The graph shows the lowest and highest value, and the newest values under it.

![Power graph](images/power_graph.png)

Touch a gauge for the page of that phase.

## All

![All readings](images/all.png)

All 26 readings of the meter (see [the readings](events.md#the-readings)). Scroll the list with a finger and touch a reading for its page.

## A reading

![Gauge](images/detail_gauge.png) ![Voltage](images/detail_voltage.png)

The name and [OBIS code](https://en.wikipedia.org/wiki/IEC_62056) of the reading are at the top, with the time the reading last came, and the value is at the top right. Touch the arrow (or press BOOT) to go back. The buttons at the bottom choose what is shown:

| Button | |
| --- | --- |
| Gauge | The gauge. The meter readings (energy totals) have no gauge; the value is shown large, with the energy used today |
| 10 min, 1 h | Graph from memory, a point every 5 seconds. Starts empty when the display is started |
| 24 h, 7 d | Graph from the log on the SD card, 240 points: each is the mean of 6 minutes (24 h) or 42 minutes (7 d). "Reading SD card..." is shown while it is read |

![10 minutes](images/detail_10min.png) ![Meter reading](images/detail_counter.png)

The graphs scale themselves to the values; the lowest and highest value are shown in the corners. Gaps are times without values (the display was off, or no events arrived).

## Alarms

![Alarm](images/alarm.png)

Alarm levels can be set for the active power out (total), the power of each phase and the current of each phase, on the display (Info page, **Settings**) or in `config.json` ([settings](settings.md#all-settings)). They are off unless set. While a value is over its level:

- a red frame blinks round the screen (on the main screen and a reading's page)
- the value is white on red wherever it is shown (gauges, the phase list on the first page, the graph legend, the All list and the reading's page), and the gauge's needle is red
- the info page lists the values over their level, for example *Current L2 6.6 A (over 5.0)*
- the log says `ui: Alarm: ...` when it starts and `ui: Alarm over` when it ends

The alarm ends when the value has fallen the hysteresis (5 % by default) below the level, so a value close to the level does not make it blink on and off. A value that has not come for 60 seconds is never in alarm.

## Info

![Info](images/info.png)

The time (set from the internet with SNTP), the Wi-Fi network, IP address and signal, the event source (by default the MQTT broker and topic) and whether it is connected, the number of VSCP events received and how many of them were from the meter, with the time of the last of each, and the SD card: free space, rows logged since the display was started and the file written to. Scroll down for:

- **Brightness**: the backlight. It is saved (in `config.json` on the SD card, or in the board) and used at the next start
- **Wi-Fi setup**: choose the Wi-Fi network, see below
- **Settings**: alarm levels, event source, meter GUID, time zone, log interval, saved in `config.json` on the SD card (see [settings](settings.md#on-the-display))
- **Calibrate touch**: see below
- The firmware version and where the settings came from (built in, or `config.json` on the SD card, and if the Wi-Fi network was set on the screen)

## Wi-Fi setup

![Networks](images/wifi_list.png) ![Password](images/wifi_password.png)

Touch **Wi-Fi setup** on the info page. It is also shown at startup if no Wi-Fi network has been set.

The networks found are listed, strongest first, with the signal in dBm; a network without a password says *open*. The network in use has a check mark. Touch ⟳ to look again, and the arrow to go back.

Touch a network, type the password with the keyboard and touch ✓ (or ↵). The eye button shows the password. **1#** gives digits and symbols, **ABC** capital letters. For a network that is not in the list (a hidden network), touch **Hidden network...** and type its name first.

![Connected](images/wifi_ok.png) ![Not connected](images/wifi_failed.png)

If the board connects, the network is saved and used from now on, also after a restart: in `config.json` on the SD card, or in the board if there is no SD card. If it does not connect within about 10 seconds (25 if there is no answer at all), the reason is shown (for example *wrong password?*) and the network used before is connected again. **Try again** goes back to the password.

**Forget the saved network**, at the end of the list, is shown when the network was saved in the board (no SD card). It removes it, and the network from `config.json` or the firmware is used again (see [settings](settings.md#wi-fi-network)).

The ESP32 only uses 2.4 GHz networks. WPA2 and WPA3 are supported; a password must have at least 8 characters.

## Buttons

| Button | |
| --- | --- |
| BOOT (IO0) | Next tab. On a reading's page: back |
| Reed switch (IO21), a magnet held at it | Previous tab. On a reading's page: back |
| BOOT held while the logo is shown | Touch calibration |

The reed switch is on the back of the board, at the bottom edge near the USB-C connector (as seen from the front). A small magnet held against the case there works it. Press BOOT only after the logo has appeared: held while the board is reset or powered on, it starts the ESP32 bootloader instead of the display.

## Touch calibration

![Calibration](images/calibration.png)

The touch screen is resistive and works best with a stylus or a finger nail. Until it has been calibrated a default from the LilyGO examples is used, which may be a few pixels off.

To calibrate, touch **Calibrate touch** on the info page, or hold BOOT while the VSCP logo is shown. Touch the centre of the red cross, hold until the text says *Release*, and do the same for the next two crosses. The calibration is saved in the board, and in `config.json` if there is an SD card (`touch_calibration`), and the main screen is shown. If the screen is not touched for 30 seconds the calibration is not changed.
