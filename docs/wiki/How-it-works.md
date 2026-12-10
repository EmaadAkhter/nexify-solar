# How it works

Every 10 seconds the dock reads its sensors, judges the panel and decides what to do.

## The sensors

| Sensor | What it tells the dock |
|---|---|
| **INA226** on the panel's 20 Ω load | Panel voltage, current and power |
| **Clean reference cell** (ADS1115 A0) | True sunlight. Kept clean, so it says what the panel *should* make |
| **Twin cell** (ADS1115 A1) | Exposed like the panel, so it gets dusty like the panel. Twin ÷ clean = soiling ratio |
| **Dust sensor** (IR LED + photodiode through a glass coupon, ADS1115 A2) | Dust on glass. It has its own light, so it works in any weather |
| **Sky data** | Open-Meteo forecast irradiance when online, or a clear-sky model from the clock |
| **I-V tracer** (capacitor sweep every 15 min in daylight) | The panel's full curve: steps mean shade, a rising series resistance means wiring |
| **2 × DS18B20** | Panel and air temperature, for the panel model |

## The decision rules

The dock compares measured power with what the clean cell says the panel should make. That
ratio is the **performance ratio (PR)**.

| Rule | Why |
|---|---|
| **Daylight only.** Judged only with at least 300 W/m² on the clean cell (and the sun 5° up, when there is a clock) | Night, dawn, dusk and heavy cloud are "low light", never dust |
| **Persistence filter.** Output must stay low (PR under 0.94) for 10 minutes | Passing clouds don't trigger anything |
| **Two-source rule.** The panel is only blamed when two sunlight sources agree: the clean cell plus Open-Meteo, or the clear-sky model on a clear day | One faulty sensor can't start a clean |
| **No clock, no internet.** There is no second source, so dust is called only when the twin cell **and** the dust sensor both see it | Still no single point of failure: the dust sensor doesn't depend on the clean cell |
| **Impossible reading.** PR above 1.05 three times means a reference is dirty or broken | The system checks itself |
| **Sudden step.** A big drop in steady sunlight skips the filter | Wiring faults are flagged in under 2 minutes |
| **Cause.** Twin ratio and dust sensor → dust; a stepped I-V curve → shade; rising series resistance → wiring | It names a cause, not just a loss |
| **Fail-safe.** When the evidence disagrees, the verdict is "uncertain" | Nothing is cleaned on one sensor's word |

Verdicts: healthy, watching, dust, shade, wiring, cloud, reference fault, low light, uncertain.

## When it cleans

- Dust confirmed with at least **5% loss** → a clean is planned.
- It starts by itself only at **dawn or dusk** (sun between 12° and −4°), when the glass is
  cool and the panel makes little. With no clock, it cleans at dusk as the cells see it. See
  [[Night safety and the clock]].
- Never twice within **12 hours**.
- **Clean now** on the control box, the console or the serial console starts a run at any time.

## How it cleans

- **Dry first (default):** brush out and back, then spray out and back only if the dust sensor
  still sees dust.
- **Spray first** (`order spray`): a wet pass out and back, then a dry pass out and back,
  every run. Wet passes drive slower.
- The pump never runs longer than 30 s in one go. Limit switches at both ends are checked every
  5 ms, every move has a time limit, and both switches pressed at once is a fault.

## After every clean

The references re-baseline, and the next 5 bright readings check that the output came back.
If it didn't, the cause wasn't dust, and a `recovery` event and the case file say so.

Code: [diagnosis.cpp](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/dock/lib/nexify_core/diagnosis.cpp),
[app.cpp](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/dock/src/app.cpp), [robot.cpp](https://github.com/EmaadAkhter/nexify-solar/blob/main/firmware/dock/src/robot.cpp).
