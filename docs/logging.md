# The log on the SD card

With an SD card in the T-HMI, all readings are logged once a minute. The log is used for the 24 hour and 7 day graphs and for "used today", and it can be read on a computer.

## The SD card

Use a micro SD card formatted with FAT32 (most cards up to 32 GB are, when bought). The card is only read at startup: put it in before the display is started. Without a card the display works as usual, but nothing is logged and the 24 h and 7 d graphs show *No SD card*.

A month of logs is about 13 MB.

## The files

The log is in the folder `energy`, one file per day, named after the local date:

```
energy/20261204.csv
energy/20261205.csv
```

Each file starts with a header row, then one row per minute:

```
epoch,time,Active energy out (total) (kWh),Active energy in (total) (kWh),...,Current L3 (A)
1796377140,2026-12-04 10:39:00,122442.703,0.001,1788.059,13400.208,6015.556,0.000,0.321,0.505,2128.000,...,8.989
```

| Column | |
| --- | --- |
| `epoch` | End of the minute, Unix time (seconds since 1970-01-01 UTC) |
| `time` | The same in local time |
| 3-28 | The readings 0-25 ([table](events.md#the-readings)) in the unit of the events: kWh, kvarh, W, kvar, var, V, A |

A reading is the mean of the minute (sampled every 5 seconds), except the meter readings 0-3 which are the last value of the minute. A reading without a value in the minute is empty.

Rows are only written when the clock has been set from the internet (SNTP), so the times are always right. The interval is set with `log_interval` ([settings](settings.md)). The file is opened and closed for each row, so the card can be taken out when the display is off, or between two rows, without losing more than the current minute.

## Reading the log on a computer

The files can be opened in any spreadsheet. The repository has a Python tool that shows them as graphs:

```bash
pip install matplotlib
python3 tools/plot_history.py /media/$USER/SDCARD/energy --list                  # list the readings
python3 tools/plot_history.py /media/$USER/SDCARD/energy -r 4                     # active power out, last day
python3 tools/plot_history.py /media/$USER/SDCARD/energy -r 4 --days 7            # last week
python3 tools/plot_history.py /media/$USER/SDCARD/energy -r 20 -r 21 -r 22 --out voltage.png
```

`-r` is the reading (0-25) and can be given more than once. Without matplotlib the tool prints the min, mean and max of each reading.

## Energy used today

"Used today" is reading 0 (active energy out) now, minus reading 0 in the first row of today's file. When the display is started it reads that row, so the value is right after a restart. If there is no row from today yet, it counts from the first value received.
