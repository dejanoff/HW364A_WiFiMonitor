# HW-364A Wi-Fi Traffic Monitor

ESP8266 firmware that shows activity on one 2.4 GHz Wi-Fi channel using a 128 × 64 SSD1306 OLED and a serial console. It counts SDK receive reports containing frame data and averages their RSSI. The rate measures SDK reports per second. The firmware does not connect to a network, store frame payloads or addresses, or inject packets.

## Hardware

- HW-364A with ESP8266 and 1 MB flash. The detected physical flash size is printed at boot.
- SSD1306 OLED over I²C. The firmware probes SDA/SCL GPIO14/GPIO12 and GPIO12/GPIO14 at addresses `0x3C` and `0x3D`. Serial output is available without the OLED.
- FLASH button on GPIO0. Release it before resetting the board.

## Build and upload

Run from the project directory with PlatformIO Core:

```sh
pio run
pio run -t upload
pio device monitor
```

The serial monitor runs at 115200 baud.

## Controls and display

- Short press FLASH to move to the next channel (1–13).
- Hold FLASH for 700 ms to cycle through 100, 250, 500, and 1000 ms sample intervals. The default is 250 ms.
- The display shows the channel, report rate, total, average RSSI, and sample interval. The graph autoscales over the last 128 samples.
- Changing the channel resets the graph and total. Changing the interval resets the graph and preserves the total.
