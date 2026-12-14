# Nexify Solar

**Find out why a rooftop solar panel is making less, and clean it only when it's dust.**

[![CI](https://github.com/EmaadAkhter/nexify-solar/actions/workflows/ci.yml/badge.svg)](https://github.com/EmaadAkhter/nexify-solar/actions/workflows/ci.yml)

Team Nexify · Rizvi College of Engineering · Vishwakarma Awards 2026–27, IIT Hyderabad,
Sustainable Energy track (Solar & Regenerative Charging Infrastructure) · Application
VK26-IITH-SE-0109

**Website:** https://nexify-solar.vercel.app

![The Nexify rig: panel, rails, cleaning robot, reference cells, dock and wall unit](hardware/renders/SolarRobot_components.png)

---

## The problem

When a rooftop system's output drops, the owner just sees a smaller number. Dust, a new
shadow, a loose connector and a cloudy week all look the same, so faults sit unfixed for
weeks and panels get cleaned on a calendar or not at all.

- Dust costs about **0.37% of output per day** when panels aren't cleaned (Valerino et al.,
  *Solar Energy*, 2020, IIT Gandhinagar). That's about 11% after a month.
- India has **41.9 lakh** rooftop systems under PM Surya Ghar (MNRE, August 2026), most with
  nobody watching them.
- Inverter apps show generation but not the cause. Cleaning robots clean, but don't diagnose.

## What Nexify does

A retrofit kit with three parts:

1. **A dock and sensor head at the end of the panel row.** It measures the panel's voltage and
   current. It compares them with four independent references: a clean reference cell, an
   exposed "twin" cell that gets dusty like the panel, an optical dust sensor, and sky data
   (Open-Meteo, or a clear-sky model when offline). Every 15 minutes a capacitor I-V sweep
   traces the panel's full curve.
2. **A cleaning robot on rails.** A brush carriage that brushes the panel dry first and sprays
   only if dust sticks. It cleans at dawn or dusk and parks in the dock.
3. **An indoor control box.** A screen with two buttons that shows the verdict ("dust", "shade",
   "wiring fault", "cloud") and what to do about it, with Clean now and Stop buttons.

A **web console** shows a whole fleet of sites live. It also handles alerts (email, SMS,
WhatsApp) and firmware updates over the air.

### How it decides

Every 10 seconds the dock compares measured power with what the clean reference cell says the
panel should make (the performance ratio, PR).

| Rule | Why |
|---|---|
| **Persistence filter:** output must stay low for 10 minutes | Passing clouds don't trigger anything |
| **Two-source rule:** the panel is only blamed when two sunlight sources agree (offline with no clock: both dust layers must agree instead) | One faulty sensor can't start a clean |
| **Impossible reading:** PR above 1.05 means a reference is dirty or broken | The system checks itself |
| **Sudden step:** a big drop in steady sunlight skips the filter | Wiring faults are flagged in under 2 minutes |
| **Cause:** twin-cell ratio and dust sensor → dust; a stepped I-V curve → shade; rising series resistance → wiring | Names a cause, not just a loss |
| **Fail-safe:** when the evidence disagrees, the verdict is "uncertain" and nothing is cleaned | No wasted water |
| **Daylight only:** dust is judged only with 300 W/m² on the clean cell; automatic cleans run only at dawn or dusk, by a clock that agrees with the daylight (internet, the ESP32's own clock or an optional DS3231), or with no clock at dusk as the cells see it | It never "sees dust" at night or cleans in the dark |

After every clean the references re-baseline and the next readings check that the output came
back. If it didn't, the cause wasn't dust, and the case file says so.

<p>
  <img src="docs/screenshots/website/home.jpg" width="49%" alt="Website home page">
  <img src="docs/screenshots/console/fleet.jpg" width="49%" alt="Console: fleet view">
</p>

---

## Architecture

```
                 ┌──────────── rooftop ────────────┐
panel ─▶ INA226 ─┤ ESP32 #1  dock                  │                 ┌──────── cloud ────────┐
ref cells, dust ─┤  sense → diagnose → decide → act├─ signed HTTPS ─▶│ Rust API (axum)       │
DS18B20, I-V     │  robot (rails, brush, pump)     │  or MQTT/mTLS   │   │                   │
                 └───────────────┬─────────────────┘                 │   ▼ NATS JetStream    │
                     ESP-NOW, paired and encrypted                    │ writer ▶ CockroachDB  │
                 ┌───────────────┴─────────────────┐                 │ rollup ▶ live state ─┼─▶ SSE ─▶ web console
                 │ ESP32 #2  control box (TFT)     │                 │ cases  ▶ case files   │        (Next.js, Vercel)
                 │ verdict · Clean now · claim QR  │                 │ alerts ▶ email/SMS/WA │
                 └─────────────────────────────────┘                 └───────────────────────┘
```

| Part | Built with |
|---|---|
| Dock firmware | ESP32-WROOM-32, PlatformIO (Arduino), FreeRTOS robot task, HMAC-signed uploads, offline queue on LittleFS, OTA with automatic rollback, MQTT over TLS with per-dock certificates |
| Control box firmware | ESP32 + 2.8" ILI9341 TFT and two buttons, ESP-NOW paired with X25519 and every command signed |
| Backend | Rust (axum, sqlx, async-nats), CockroachDB, NATS JetStream, Resend (email), Twilio (SMS, WhatsApp) |
| Web | Next.js 16, React 19, three.js (the 3D model from the team's Fusion 360 CAD), d3 |
| Hosting | Render (API), Vercel (website and console), CockroachDB Cloud |

---

## Repository layout

```
nexify-solar/
├── firmware/            ESP32 firmware (PlatformIO)
│   ├── dock/            ESP32 #1: sensors, I-V tracer, decision engine, robot, cloud, OTA
│   ├── controlbox/      ESP32 #2: indoor screen and buttons
│   ├── common/          radio messages and crypto shared by both boards
│   ├── arduino-sketches/  the team's original standalone Arduino IDE sketches
│   └── UPLOADING.md     how to flash the boards, step by step
├── backend/             Rust API and event workers (domain, store, workers, api crates)
├── web/                 B2B website and live console (Next.js)
├── hardware/            Fusion 360 CAD + STEP, parametric build script, electronics
│                        schematic, FEA and mass reports, renders, videos, bench photos
├── docs/                Stage 2 submission, wiring diagrams, purchase list, deployment guide,
│                        and the wiki's pages (docs/wiki, published by a workflow)
├── .github/workflows/   CI: checks every pull request
└── render.yaml          Render blueprint for the backend
```

---

## Getting started

| I want to… | Go to |
|---|---|
| Flash the ESP32 boards | [firmware/UPLOADING.md](firmware/UPLOADING.md) |
| Understand and calibrate the firmware | [firmware/README.md](firmware/README.md) |
| Run the backend locally (`docker compose up`) | [backend/README.md](backend/README.md) |
| Run the website and console locally (simulated data, no setup) | [web/README.md](web/README.md) |
| Deploy everything on free tiers | [docs/deployment.md](docs/deployment.md) |
| Open the CAD, schematic and analysis | [hardware/README.md](hardware/README.md) |
| Read the competition documents | [docs/README.md](docs/README.md) |
| Read the overview, page by page | [the wiki](https://github.com/EmaadAkhter/nexify-solar/wiki) (source in [docs/wiki](docs/wiki)) |

Quick look at the website, no backend needed:

```
cd web && npm install && npm run dev     # http://localhost:3000, runs on a simulated fleet
```

---

## CI/CD

- **Every pull request** runs [`.github/workflows/ci.yml`](.github/workflows/ci.yml), which
  only checks the parts the change touches:
  - Backend: `cargo fmt`, `clippy` with warnings as errors, and all tests, including the
    database tests against a real CockroachDB.
  - Web: type check and a production build.
  - Firmware: host tests of the decision engine, a simulation of the robot on its rail, the
    crypto test vectors, and PlatformIO builds of both boards. The `.bin` files are kept as
    build artifacts.
  - Python scripts: compile check.

  A final **CI passed** check sums them up. To make GitHub refuse a merge until it's green,
  add a branch rule (Settings → Rules → Rulesets → target `main` → *Require status checks to
  pass* → **CI passed**). On a private repo this needs GitHub Pro, which is free with the
  GitHub Student Developer Pack.
- **Deploys:** merging to `main` redeploys the website on Vercel (every PR also gets a preview
  link) and the API on Render.
- **Dock firmware** reaches docks over the air: bump `FW_VERSION`, run `release_fw.py`, then
  press Update in the console. See [firmware/UPLOADING.md](firmware/UPLOADING.md#8-later-updates).

---

## Status

| | |
|---|---|
| Stage 2 submission | Done ([docs/competition](docs/competition)) |
| Firmware, backend, web console | Built, tested on the PC and in CI, deployed |
| Bench prototype | Being assembled: the firmware hasn't run on the real boards yet |
| Next | Calibrate on the rig, measure the targets (5% alert, under 2 minutes to flag wiring), then the CAD design's battery carriage, servo lid and refill system |

## Team

Team Nexify, Rizvi College of Engineering, Mumbai.

- Touheed Shaikh: team leader, hardware development
- Emaad Ansari: software and embedded systems
- Abdul Ghani: research and brainstorming

Faculty mentors: Prof. Ramkumar Maurya and Prof. Vijay Shanker.

## Licence

No open-source licence has been chosen yet. All rights reserved by Team Nexify.
