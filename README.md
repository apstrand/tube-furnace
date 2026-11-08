# Tube furnace controller

ESP32-C3 board with on-board 0.42" OLED (SSD1306, 72x40) + MAX6675 K-type thermocouple reader.

## Wiring

| MAX6675 | ESP32-C3 |
|---------|----------|
| VCC     | 3V3      |
| GND     | GND      |
| SCK     | GPIO4    |
| CS      | GPIO3    |
| SO      | GPIO1    |

The OLED is on-board (I2C, SDA=GPIO5, SCL=GPIO6, addr 0x3C). Pins are set in `include/config.h`.

## Build / flash

```sh
pio run -t upload     # build + flash
pio device monitor    # serial output: temp_c=<value>
```

If upload fails, hold BOOT (GPIO9) while plugging in USB.
