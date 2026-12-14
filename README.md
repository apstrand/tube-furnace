# Tube furnace controller

ESP32-C3 SuperMini board with on-board 0.42" OLED (SSD1306, 72x40), a MAX31856 (TC1)
and a MAX6675 (TC2) K-type thermocouple reader, a 3.5" ST7796 SPI LCD with FT6x36 capacitive touch,
and an N-channel MOSFET driving the heater.

## Wiring

All pins are set in `include/config.h`.

| GPIO | Connects to |
|------|-------------|
| 0    | MOSFET gate (add a 10k pull-down to GND so the heater is off during boot/reset) |
| 1    | SPI MISO: TC1 SDO + TC2 SO |
| 2    | Analog input 1 (0-2.5 V) |
| 3    | Analog input 2 (0-2.5 V) |
| 4    | SPI SCK: TC1 SCK, TC2 SCK, LCD SCK |
| 5    | I2C SDA: on-board OLED + touch CTP_SDA |
| 6    | I2C SCL: on-board OLED + touch CTP_SCL |
| 7    | SPI MOSI: LCD SDI, TC1 SDI |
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

- **AIN1 (GPIO2): target temperature**, 0-1200 °C in 5 °C steps.
- **AIN2 (GPIO3): maximum rate of change**, 1-20 °C/min in 0.5 °C/min steps.

The ADC reads up to about 2.5 V, so the last part of a knob's travel on 3V3
does nothing; `AIN_FULL_MV` in `config.h` sets the reading taken as full scale.
A resistor of about a third of the pot's value between 3V3 and the pot's top
end makes the whole travel usable.

Modes, chosen with the two buttons on the LCD or the web page:

- **MANUAL**: heater on at the power cap (from the API, any power up to it).
- **AUTO**: TC1 follows a setpoint that moves toward the target no faster than
  the max rate (in both directions; cooling is passive). If TC1 falls more
  than `CTRL_MAX_LEAD_C` behind, the setpoint waits for it. The setpoint eases into the target over the last few
  degrees (`CTRL_APPROACH_S`) so heat still on its way doesn't overshoot.
  The heater on-time fraction (shown as power, capped at `max_power`, default 10%) is
  mostly feed-forward: the power to hold the setpoint (`ff_loss` per °C above
  ambient, plus `ff_rad` × (K/1000)⁴ for radiation, which dominates when hot)
  plus the power to ramp it (rate / `ff_heat`). A PI loop trims
  the rest. This furnace is well insulated with a very strong heater: about
  0.18% holds 70 °C, full power would heat it ~29 °C/s, and TC1 lags the heat
  by about 70 s. Values in `config.h` were measured on it with
  `tools/tune.py open` and checked with `tools/tune.py step` (70 °C at 4 °C/min
  from 31 °C: overshoot 0.75 °C, then held within ±0.25 °C).
- Pressing the active button again switches the heater off.

The heater is switched with slow time-proportioning: once every
`HEATER_WINDOW_MS` (10 s) it is on for power × 10 s, so 1% is a single
100 ms pulse. Pulses shorter than `HEATER_MIN_ON_MS` (10 ms) are saved up and
delivered together, so the MOSFET (or an SSR or relay behind it) always gets a
pulse long enough to switch fully. Switching off takes effect at once.

Either mode is refused, or stopped, if either thermocouple reads open or
exceeds `HEATER_MAX_C` (1250 °C). TC1's MAX31856 reads type K up to 1372 °C;
TC2's MAX6675 reads at most 1023.75 °C, so TC2 at full scale also switches the
heater off: place TC2 where it stays cooler than that. The heater is also forced off during firmware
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

### REST API

All endpoints use the web login (HTTP basic auth). POST bodies are form
encoded (`curl -d key=value`). Errors come back as `{"ok":false,"error":"..."}`
with status 400.

| Endpoint | |
|---|---|
| `GET /api/status` | Temperatures (`tc1`, `tc2`, `tc1_raw`, `tc2_raw`), `mode`, `power` (%), `target`, `rate`, `remote`, `sp`, controller terms `ff` `p` `i` `d`, gains, `max_c`, `max_power`, `trip`, knob mV, `ms` (device clock) |
| `GET /api/history` | Last 2 h at 2 s: `[tc1, tc2, setpoint, power %]` per sample |
| `POST /api/mode` | `mode=off\|manual\|auto`; for manual optionally `power=<%>` |
| `GET/POST /api/control` | Any subset of: `target` (°C) and `rate` (°C/min), which take over from the knobs until one is turned; `knobs=1` to hand back; `kp`, `ki`, `kd`, `ff_loss`, `ff_rad`, `ff_heat` (`ff_heat=0` disables ramp feed-forward); `max_power` (%); `save=1` keeps gains, feed-forward and max power across restarts; `max_c` (trip temperature, back to 1250 °C on restart); `manual_power` (%) |
| `GET/POST /api/config` | Network settings (see Settings on the page) |
| `POST /update` | Firmware upload (`curl -F firmware=@firmware.bin`) |

Example: hold 70 °C with a 100 °C trip:

```sh
F="-u admin:furnace http://tube-furnace.local"
curl -d max_c=100 $F/api/control
curl -d target=70 -d rate=4 $F/api/control
curl -d mode=auto $F/api/mode
```

`tools/tune.py` uses the API to run tuning experiments (`open`: fixed
power then off, to measure the furnace; `step`: closed-loop run to a target;
`relay`: relay oscillation), logs them to CSV, and always switches the heater off when it
stops.

## Firmware updates over the air

```sh
pio run -e ota -t upload
```

This builds the firmware, sends it to `<hostname>.local` and restarts the board,
in about 40 seconds. **The heater switches off and the board comes back in Off
mode**, so don't update during a run or a controlled cool-down: a hot furnace
then cools as fast as it can.

If the name isn't found, give the board's address (shown on the LCD):

```sh
pio run -e ota -t upload --upload-port 192.168.x.x
```

The upload uses `hostname` and `web_pass` from `[furnace]`. During the upload the
board connects back to your computer on TCP port 3233 (`ota_host_port`), so a
firewall must let that in, e.g. `sudo ufw allow proto tcp from 192.168.0.0/16 to any port 3233`.
If the upload stops at "No response from device", that port is blocked. If you changed the
password on the web page, set `ota_pass` in `furnace_local.ini`.

Or build with `pio run -e esp32c3` and upload `.pio/build/esp32c3/firmware.bin`
under **Firmware update** on the web page, which doesn't need the firewall port. The partition table (`min_spiffs.csv`, two 1.9 MB app slots) can only
be changed over USB.

## Build / flash

```sh
pio run -e esp32c3 -t upload   # build + flash over USB
pio device monitor    # serial: tc1_c, tc2_c, mode, sp_c, power, target_c, rate every 0.5 s; knob changes
```

If upload fails, hold BOOT (GPIO9) while plugging in USB.
