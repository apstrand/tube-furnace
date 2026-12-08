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
| 2    | Analog input 1 (0-2.5 V) |
| 3    | Analog input 2 (0-2.5 V) |
| 4    | SPI SCK: TC1 SCK, TC2 SCK, LCD SCK |
| 5    | I2C SDA: on-board OLED + touch CTP_SDA |
| 6    | I2C SCL: on-board OLED + touch CTP_SCL |
| 7    | SPI MOSI: LCD SDI |
| 9    | TC1 CS (also the BOOT button; CS idles high, which BOOT needs) |
| 10   | LCD CS |
| 20   | TC2 CS |
| 21   | LCD DC |
| 3V3  | VCC of TC1, TC2, LCD; LCD RESET; LCD LED (backlight); touch CTP_RST |
| GND  | all grounds |

Leave the LCD's SDO/MISO **unconnected**: many ST7796 modules don't release it
while deselected, which would corrupt the thermocouple reads. Touch CTP_INT is
unused (touch is polled). GPIO2, 8 (blue LED) and 9 (BOOT) are strapping
pins: don't pull them low at reset. Pressing BOOT while running will glitch a
TC1 read. Only GPIO0-4 have an ADC on the C3, so the analog inputs must be there.

## Display / touch tuning

If colours look inverted or red/blue are swapped, flip `LCD_INVERT` / `LCD_BGR`.
If taps land in the wrong place, watch the `touch raw=... screen=...` serial
lines and adjust `TOUCH_SWAP_XY` / `TOUCH_INVERT_X` / `TOUCH_INVERT_Y`.

## Heater control

Two knobs (potentiometers between GND and 3V3, wiper to the analog input):

- **AIN1 (GPIO2): target temperature**, 0-850 °C in 5 °C steps.
- **AIN2 (GPIO3): maximum rate of change**, 1-20 °C/min in 0.5 °C/min steps.

The ADC reads up to about 2.5 V, so the last part of a knob's travel on 3V3
does nothing; `AIN_FULL_MV` in `config.h` sets the reading taken as full scale.
A resistor of about a third of the pot's value between 3V3 and the pot's top
end makes the whole travel usable.

Modes, chosen with the two buttons on the LCD or the web page:

- **MANUAL**: heater fully on.
- **AUTO**: TC1 follows a setpoint that moves toward the target no faster than
  the max rate (in both directions; cooling is passive). If TC1 falls more
  than `CTRL_MAX_LEAD_C` behind, the setpoint waits for it. A PI controller
  switches the heater on for a share of every 2 s (shown as power). The
  starting gains in `config.h` (`CTRL_KP`, `CTRL_KI`) are gentle guesses: tune
  them on the real furnace.
- Pressing the active button again switches the heater off.

Either mode is refused, or stopped, if either thermocouple reads open or
exceeds `HEATER_MAX_C` (900 °C). The heater is also forced off during firmware
updates and restarts.

### Slow probes

A sheathed thermocouple lags the real temperature: during a ramp it reads low
by about rate x tau (10 °C/min with tau = 20 s is 3.3 °C behind), and it keeps
rising after the heat source levels off. Setting `TC1_TAU_S` / `TC2_TAU_S` in
`config.h` makes the firmware estimate the true temperature as
reading + tau x slope, with the slope fitted over the last 8 s
(`TC_SLOPE_SAMPLES`). The LCD, web page and AUTO mode then use that estimate.
The safety trips check both the estimate and the raw reading, and the log
prints both.

To measure tau: let the probe settle at room temperature, then plunge it into
boiling water and watch the log (`tc1_c=` every 0.5 s). tau is the time it
takes to cover 63% of the step (from 20 °C, until it reads about 70 °C). If the
probe sits in a protection tube in the furnace, measure it in that tube, since
the tube adds lag too.

A tau that is too large overshoots and adds noise; when unsure, use a bit
less than measured. This corrects the probe's lag only. The furnace's own lag
remains, and AUTO's gains still need tuning on the real furnace.

## Network and web UI

### Build-time settings

The network settings can be baked into the firmware from the `[furnace]`
section of `platformio.ini`. Put your own values (WiFi network, passwords) in
`furnace_local.ini`, which git ignores; see `furnace_local.ini.example`. Values
can also come from environment variables: `wifi_pass = ${sysenv.FURNACE_WIFI_PASS}`.

Build-time values apply on first boot and again whenever they change. Settings
saved on the web page take precedence until the build-time values next change.

### First boot

With no WiFi network set at build time, the board opens a WiFi access point
**TubeFurnace** (password `furnace-setup`). Join it and open
http://192.168.4.1/ (user `admin`, password `furnace`). Under **Settings**, set
the WiFi network to join, the access point name and password, the hostname, and
the web/OTA login. Saving restarts the board. The LCD's bottom line shows where
to connect.

If the configured network can't be reached within 20 s, the setup access point
comes back while it keeps retrying. Once joined, the UI is at
http://tube-furnace.local/.

The web page shows both temperatures, the mode buttons (same safety checks as
the touch buttons), target, max rate, setpoint and power, and a chart of the
last 2 hours with the setpoint and heater power. The
history is kept in RAM and is lost on restart. Basic auth over plain HTTP
only protects against casual access, so keep the board on a trusted network.

The heater switches off during any firmware update and before any restart.

## Firmware updates over the air

```sh
pio run -e ota -t upload
```

This uses `hostname` and `web_pass` from `[furnace]`. During the upload the
board connects back to your computer on TCP port 3233 (`ota_host_port`), so a
firewall must let that in, e.g. `sudo ufw allow proto tcp from 192.168.0.0/16 to any port 3233`.
If the upload stops at "No response from device", that port is blocked. If you changed the
password on the web page, set `ota_pass` in `furnace_local.ini`.

Or upload `.pio/build/esp32c3/firmware.bin` under **Firmware update** on the
web page. The partition table (`min_spiffs.csv`, two 1.9 MB app slots) can only
be changed over USB.

## Build / flash

```sh
pio run -e esp32c3 -t upload   # build + flash over USB
pio device monitor    # serial: tc1_c, tc2_c, mode, sp_c, power, target_c, rate every 0.5 s; knob changes
```

If upload fails, hold BOOT (GPIO9) while plugging in USB.
