# Night safety and the clock

## Night can't look like dust

The dock only judges the panel when the clean reference cell sees at least **300 W/m²**. At
night it reads about 0, so every reading is "low light". This holds with or without a clock.

The clock decides **when to clean**. The dock starts a clean by itself only in the dawn/dusk
window (sun between 12° and −4°), when the glass is cool and the panel makes little.

## Where the time comes from

Best first:

| Source | Notes |
|---|---|
| **Internet (NTP)** | Whenever Wi-Fi is up. Re-checked every hour |
| **The ESP32's own clock** | Once set, it keeps counting (under a second a day of drift) while the board has power, through software restarts, crashes, watchdog resets and firmware updates. A power cut, a brownout or the EN button clears it |
| **DS3231 clock module** (optional, about ₹150) | Keeps time through power cuts on its coin cell. Set from the internet whenever Wi-Fi is up |
| **By hand** | `clock set 2026-12-10 18:45` (local time, 24-hour) for a site that never goes online. Then it holds like the ESP32 clock, and is saved in the DS3231 if one is fitted |

### Wiring a DS3231

It shares the I²C bus with the INA226 and ADS1115. No new pins and no code library:

| DS3231 | ESP32 (dock) |
|---|---|
| VCC | 3.3 V |
| GND | GND |
| SDA | GPIO 21 |
| SCL | GPIO 22 |

`scan` then shows **0x68** (the clock) and, on most boards, **0x57** (its memory chip).

**Coin cell:** most boards sold in India are the "ZS-042", which tries to charge its cell. Fit a
rechargeable **LIR2032**, or remove the 200 Ω resistor (or the diode) next to the cell holder
before using a plain CR2032.

## The clock is checked against the daylight

If the clock says the sun is below the horizon while the clean cell sees at least 200 W/m²
for 5 readings in a row, the clock is wrong. Either the time is wrong, or `SITE_LAT`,
`SITE_LON` or `TZ_INFO` in `config.h` are. The dock then:

- stops using the clock for cleaning, and judges sunlight on the cells alone;
- sends a `clock` event and shows **NOT TRUSTED** in `status`;
- trusts the clock again once the time is set, or the clock and the daylight agree for 5 readings.

## With no clock at all: dusk seen by the cells

No internet, no module, not set by hand (or a power cut cleared it): the dock still works.

**Judging.** Sunlight is judged on the clean cell alone. Dust is called only when the twin cell
**and** the dust sensor both see it.

**Cleaning.** It happens at dusk as the clean cell sees it:

1. **Night:** 4 hours of dark (under 5 W/m²). Car lights or a torch for a minute or two
   don't break it.
2. **Morning:** the light stays above 20 W/m² for 5 minutes.
3. **Day:** there must be real sun (200 W/m² or more) at some point.
4. **Dusk:** at least 8 hours after the morning, the light falls under 30 W/m² and stays
   there for 20 minutes while it keeps getting darker. A flat, dim spell (a storm) doesn't count.

It needs to see a whole night first, so a dock started in daylight cleans at the **next** day's
dusk at the earliest. In tests with the sun model for Mumbai (December and June, clear and
overcast), dusk is seen with the sun between about 10° and −1°. That's inside the same
window the clock uses.

`status` shows the light phase: `waiting for a full night`, `night`, `day, morning … ago`,
or `evening, dusk … ago`.

## Demo mode switches itself off

`demo on` (fast timings, cells only, cleans any time) is for the bench and filming. It switches
itself off after **6 hours**, so a dock left in demo mode by mistake goes back to the
real-site rules. `status` shows the time left.

## Console commands

| Command | What it does |
|---|---|
| `clock` | Time, where it came from, the DS3231's state and the daylight check |
| `clock set YYYY-MM-DD HH:MM` | Set the time by hand, local 24-hour |
| `status` | The `time`, `light` and `sun` lines show all of the above |
| `scan` | 0x68 and 0x57 if a DS3231 is fitted |

Code: [rtc.cpp](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/dock/src/rtc.cpp),
[clock_check.cpp](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/dock/lib/nexify_core/clock_check.cpp),
[dusk.cpp](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/dock/lib/nexify_core/dusk.cpp).
