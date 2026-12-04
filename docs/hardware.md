# Hardware

The demo runs on the [LilyGO T-HMI](https://lilygo.cc/en-us/products/t-hmi) as it is. Nothing has to be connected except USB-C for power. LilyGO's schematic and examples are in [Xinyuan-LilyGO/T-HMI](https://github.com/Xinyuan-LilyGO/T-HMI).

| Part | |
| --- | --- |
| MCU | ESP32-S3R8: dual core 240 MHz, Wi-Fi, Bluetooth LE, 8 MB octal PSRAM |
| Flash | 16 MB |
| Display | 2.8", 240x320 ST7789, 8-bit Intel 8080 parallel bus. Used in landscape, 320x240 |
| Touch | Resistive, XPT2046 on SPI |
| SD card | Micro SD, SDMMC 1-bit |
| Buttons | BOOT (IO0), reset, power switch (ON/OFF) |
| Reed switch | IO21, closed by a magnet |
| USB | USB-C, ESP32-S3 USB Serial/JTAG (flashing and log) |
| Battery | Connector for a Li-Po cell |

## Pins

The pins are defined in [main/board.h](https://github.com/grodansparadis/vscp-demo-esp32-t-hmi-energy/blob/main/main/board.h).

| Function | GPIO |
| --- | --- |
| Peripheral power on (LCD, backlight, SD) | 10 (high = on) |
| Keep power on when on battery | 14 (high = on) |
| Battery voltage (ADC) | 5 (not used) |
| LCD data D0-D7 | 48, 47, 39, 40, 41, 42, 45, 46 |
| LCD WR (pixel clock), CS, DC | 8, 6, 7 |
| LCD backlight (PWM) | 38 |
| Touch SCLK, MOSI, MISO, CS, IRQ | 1, 3, 4, 2, 9 |
| SD card CLK, CMD, D0 | 12, 11, 13 |
| Button 1 (BOOT) | 0 |
| Reed switch | 21 |

The display has no reset line; it is reset by a software command.

## Memory

| | |
| --- | --- |
| Partition table | `partitions.csv`: NVS 24 kB, PHY 4 kB, application 4 MB |
| Application | about 1.6 MB |
| PSRAM | LVGL objects, the 1 hour history in memory, buffers for reading the log |
| Internal RAM | LVGL draw buffers (two of 320x40 pixels, DMA), Wi-Fi, tasks. About 90 kB is free when running |

There is no OTA partition; new firmware is flashed over USB.

## Power

From USB-C the board runs as long as it is connected. On battery, GPIO 14 is set high at startup to keep the power on. The backlight is the largest consumer; turn the brightness down on the info page to save power.
