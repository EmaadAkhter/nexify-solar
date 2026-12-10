// config.h — settings for the dock. Values marked CAL are measured once on
// the rig and can also be set at run time from the serial console (they are
// then kept in flash and override what is written here).
#pragma once

// ---------- Site -------------------------------------------------------------
#define SITE_LAT          19.07f    // Mumbai (Rizvi College). Change for the demo site.
#define SITE_LON          72.88f
#define PANEL_TILT_DEG    18.0f
#define PANEL_AZIMUTH_DEG 180.0f    // compass bearing the panel faces (180 = south)
#define TZ_INFO           "IST-5:30"

// ---------- Panel (Resun, 12 V class) ---------------------------------------
#define PANEL_ISC_STC     1.30f     // A   measured 1.13–1.30 A at 3 PM
#define PANEL_VOC_STC     22.5f     // V   measured
#define PANEL_IMP_STC     1.17f     // A   CAL from a clean-panel sweep
#define PANEL_VMP_STC     18.0f     // V   CAL from a clean-panel sweep
#define LOAD_OHMS         20.0f     // R1 + R2 in series

// ---------- INA226 shunt (R100 on board + 2 × 0.1 Ω in parallel) ------------
#define SHUNT_OHMS        0.0333f   // CAL against the multimeter (10 A range)

// ---------- Reference cells (6 V 1.1 W with 2.2 Ω across) -------------------
// ≈0.44 V at 1000 W/m². CAL each cell against a clear-sky noon or a pyranometer.
#define REFCELL_WM2_PER_V 2272.0f

// ---------- Relay K1 -----------------------------------------------------------
// Many 5 V relay boards switch ON when IN is LOW. Check with the console
// command "relay on" and listen for the click, then set this.
#define RELAY_ACTIVE_LOW  1

// ---------- Timing ------------------------------------------------------------
#define READ_INTERVAL_MS      10000UL     // sensors + decision engine
#define SWEEP_INTERVAL_MS     (15UL * 60UL * 1000UL)
#define UPLOAD_INTERVAL_MS    30000UL     // batch of readings to the cloud
#define LINK_INTERVAL_MS      2000UL      // status to the control box
#define SKY_INTERVAL_MS       (30UL * 60UL * 1000UL)
#define SWEEP_MIN_G           150.0f      // don't sweep in the dark

// ---------- Cleaning rules -----------------------------------------------------
#define CLEAN_LOSS_PCT        5.0f        // clean when dust costs at least this much
#define CLEAN_MIN_GAP_H       12          // never auto-clean twice within this
#define CLEAN_WINDOW_MAX_ELEV 12.0f       // dawn/dusk: sun below this elevation…
#define CLEAN_WINDOW_MIN_ELEV -4.0f       // …and above this (some light to see by)
#define MIST_DUST_INDEX       10.0f       // after the dry pass, mist if dust index still above this

// ---------- Robot motion ---------------------------------------------------------
#define DRIVE_OUT_IS_IA       1           // 1: IA=PWM moves away from the dock. Flip if it runs backwards.
#define DRIVE_DUTY            200         // 0–255, carriage speed
#define DRIVE_DUTY_WET        150         // slower while the pump sprays, so the water has time to work
#define DRIVE_RAMP_MS         400
#define ROLLER_DUTY           230
#define TRAVEL_TIMEOUT_MS     45000UL     // a pass longer than this = stuck → fault
#define HOMING_TIMEOUT_MS     60000UL
#define PUMP_MAX_ON_MS        30000UL     // never run the pump longer than this in one go
#define LIMIT_DEBOUNCE_MS     30

// ---------- Demo mode (console: demo on) ----------------------------------------------
// For the bench and the video: readings every 2 s, low output acted on after
// 6 s instead of 10 minutes, auto-clean any time (2 min apart) instead of only
// at dawn/dusk, and sunlight judged on the clean cell alone, so a lamp works
// with no internet and no clock. Uploads still go out every 10 s.
// It switches itself off after DEMO_MAX_MS, so it can't be left on by mistake.
#define DEMO_READ_INTERVAL_MS 2000UL
#define DEMO_PERSIST_S        6
#define DEMO_WIRING_CLEAR_S   20
#define DEMO_G_JUDGE_MIN      100.0f      // W/m²: a desk lamp is enough
#define DEMO_CLEAN_GAP_MS     (2UL * 60UL * 1000UL)
#define DEMO_MAX_MS           (6UL * 3600UL * 1000UL)

// ---------- I–V tracer -------------------------------------------------------------
#define TRACER_MAX_POINTS     420
#define TRACER_CHARGE_MAX_MS  2000        // give up waiting for C1 to reach Voc (≈1.5 s at 150 W/m²)
#define TRACER_DISCHARGE_MS   1200        // ≈13 time constants of 10 Ω × 9400 µF
#define TRACER_RELAY_SETTLE_MS 30
#define TRACER_UPLOAD_POINTS  120

// ---------- Offline queue ------------------------------------------------------------
#define QUEUE_FILE            "/queue.ndjson"
#define QUEUE_MAX_BYTES       (400UL * 1024UL)
