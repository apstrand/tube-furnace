# Tube furnace controller

ESP32-C3 SuperMini board with on-board 0.42" OLED (SSD1306, 72x40), two MAX6675
K-type thermocouple readers, a 3.5" ST7796 SPI LCD with FT6x36 capacitive touch,
and an N-channel MOSFET driving the heater.

## Wiring

All pins are set in `include/config.h`.

| GPIO | Connects to |
|------|-------------|
| 0    | MOSFET gate (add a 10k pull-down to GND so the heater is off during boot/reset) |
| 1    | SPI MISO: TC1 SO + TC2 SO |
| 3    | TC1 CS |
| 4    | SPI SCK: TC1 SCK, TC2 SCK, LCD SCK |
| 5    | I2C SDA: on-board OLED + touch CTP_SDA |
| 6    | I2C SCL: on-board OLED + touch CTP_SCL |
| 7    | SPI MOSI: LCD SDI |
| 10   | LCD CS |
| 20   | TC2 CS |
| 21   | LCD DC |
| 3V3  | VCC of TC1, TC2, LCD; LCD RESET; LCD LED (backlight); touch CTP_RST |
| GND  | all grounds |

Leave the LCD's SDO/MISO **unconnected**: many ST7796 modules don't release it
while deselected, which would corrupt the thermocouple reads. Touch CTP_INT is
unused (touch is polled). Spare pins: GPIO2, 8 (blue LED), 9 (BOOT button);
these are strapping pins, so don't pull them low at reset.

## Display / touch tuning

If colours look inverted or red/blue are swapped, flip `LCD_INVERT` / `LCD_BGR`.
If taps land in the wrong place, watch the `touch raw=... screen=...` serial
lines and adjust `TOUCH_SWAP_XY` / `TOUCH_INVERT_X` / `TOUCH_INVERT_Y`.

## Heater

The on-screen button toggles the heater manually. It is forced off (and can't
be switched on) if either thermocouple reads open, or if either exceeds
`HEATER_MAX_C`.

## Build / flash

```sh
pio run -t upload     # build + flash
pio device monitor    # serial output: tc1_c=<v> tc2_c=<v> heater=<0|1>
```

If upload fails, hold BOOT (GPIO9) while plugging in USB.
